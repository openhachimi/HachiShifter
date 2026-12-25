#pragma once
#include "NativeVirtualConnectionPlan.h"
#include "NativeVirtualSharedPitch.h"
#include "NativeVirtualCurveCodec.h"
#include "NativeVirtualGroupPlan.h"
#include <span>
#include <map>
#include <string>
#include <vector>
#include <algorithm>
#include <cmath>

namespace hachi
{
inline bool validateNativeVirtualPitchEncoding(const NativeVirtualGroup& group,juce::String& error)
{
    error.clear();if(group.pitchCurveEncoding!=1&&group.pitchCurveEncoding!=2){error="Unsupported virtual pitch curve encoding";return false;}
    for(const auto& hop:group.hopPitchCurves)
    {
        NativeVirtualGroup payload;payload.pitchCurve=hop.pitchCurve;payload.pitchCurveEncoding=hop.pitchCurveEncoding;
        payload.pitchFromOffsetSeconds=hop.pitchFromOffsetSeconds;payload.pitchToOffsetSeconds=hop.pitchToOffsetSeconds;
        if(hop.leftNoteId.isEmpty()||hop.rightNoteId.isEmpty()||hop.pitchCurve.empty()||!validateNativeVirtualPitchEncoding(payload,error))return false;
    }
    if(group.pitchCurve.empty())return true;
    if(group.pitchCurve.size()<2||group.pitchCurve.size()>2048
        ||!std::isfinite(group.pitchFromOffsetSeconds)||!std::isfinite(group.pitchToOffsetSeconds)
        ||std::abs(group.pitchFromOffsetSeconds)>3600||std::abs(group.pitchToOffsetSeconds)>3600)
    {error="Invalid virtual pitch encoding bounds";return false;}
    double previous=-1.;
    for(const auto& p:group.pitchCurve)
    {
        if(!std::isfinite(p.timeSeconds)||p.timeSeconds<0||p.timeSeconds>1||p.timeSeconds<=previous
            ||!std::isfinite(p.targetMidi)||std::abs(p.targetMidi)>127
            ||!std::isfinite(p.bezierX1)||!std::isfinite(p.bezierY1)||!std::isfinite(p.bezierX2)||!std::isfinite(p.bezierY2)
            ||p.bezierX1<0||p.bezierX1>1||p.bezierX2<0||p.bezierX2>1
            ||int(p.shape)<int(PitchCurveShape::natural)||int(p.shape)>int(PitchCurveShape::customBezier))
        {error="Invalid normalized virtual pitch controls";return false;}
        previous=p.timeSeconds;
    }
    if(std::abs(group.pitchCurve.front().timeSeconds)>1.e-8||std::abs(group.pitchCurve.back().timeSeconds-1)>1.e-8
        ||std::abs(group.pitchCurve.front().targetMidi)>1.e-4||(group.pitchCurveEncoding==1&&std::abs(group.pitchCurve.back().targetMidi)>1.e-4))
    {error="Virtual pitch endpoints must follow the live source chord";return false;}
    return true;
}
// Conservative evidence for producer-owned Mod100 glides only. Use the
// duration-weighted majority body (median +/- 3 MAD) of the CURRENT target, not the bridge
// recording's MIDI or a guessed score clamp. Raw contours/UV remain untouched.
inline std::optional<std::pair<float,float>> nativeVirtualReliableTargetRange(const NoteData& note)
{
    if(note.nativeUnpitched||note.pronunciationKind==PronunciationKind::transition)return {};
    if(!std::isfinite(note.durationSeconds)||note.durationSeconds<=0||note.durationSeconds>3600)return {};
    const auto own=ownPitchPoints(note);std::vector<std::pair<float,double>> values;double total=0;
    // First resolve the SAME voiced time support independently of knot density.
    // A 5ms source contour and its 1ms target-reference shadow must not produce
    // different median/MAD solely because their interval midpoints differ.
    std::vector<std::pair<double,double>> runs;
    for(std::size_t i=1;i<note.contour.size();++i)
    {
        const auto& a=note.contour[i-1];const auto& b=note.contour[i];
        const auto from=std::max(0.,a.timeSeconds),to=std::min(note.durationSeconds,b.timeSeconds);
        if(!a.voiced||!b.voiced||!std::isfinite(from)||!std::isfinite(to)||!(to>from)
            ||b.timeSeconds-a.timeSeconds>.030)continue;
        if(!runs.empty()&&from<=runs.back().second)runs.back().second=std::max(runs.back().second,to);
        else runs.emplace_back(from,to);
    }
    // Fixed NOTE-local 5ms cells, weighted by their actual voiced intersections.
    // Run edges retain partial-cell duration, and a UV hole is never filled.
    // This is target-policy integration, not resampling/modifying source F0.
    constexpr double cellSeconds=.005;
    for(const auto& run:runs)
    {
        const auto first=static_cast<size_t>(std::floor(run.first/cellSeconds));
        const auto last=static_cast<size_t>(std::ceil(run.second/cellSeconds));
        for(auto cell=first;cell<last;++cell)
        {
            const auto from=std::max(run.first,cell*cellSeconds),to=std::min(run.second,(cell+1)*cellSeconds);
            if(!(to>from))continue;
            const auto midi=evaluatePitchCurve(own,(from+to)*.5);if(!std::isfinite(midi))continue;
            values.push_back({midi,to-from});total+=to-from;
        }
    }
    if(total<.030||values.empty())return {};
    std::sort(values.begin(),values.end(),[](const auto& a,const auto& b){return a.first<b.first;});
    const auto median=[&](const auto& sorted){double accumulated=0;for(const auto& v:sorted){accumulated+=v.second;if(accumulated>=total*.5)return v.first;}return sorted.back().first;};
    const auto centre=median(values);auto deviations=values;
    for(auto& value:deviations)value.first=std::abs(value.first-centre);
    std::sort(deviations.begin(),deviations.end(),[](const auto& a,const auto& b){return a.first<b.first;});
    const auto radius=3.f*median(deviations);
    return std::pair<float,float>{centre-radius,centre+radius};
}
// Musical-intent geometry defaults for NEW producer source-trend glides only,
// not acoustic truth, a score-pitch clamp, or a reinterpretation of saved curves.
// New producer shadows opt in explicitly; GUI empty derived source-trend auto
// opts in through the existing eligibility gate. Saved controls/host stay out.
struct NativeVirtualAutomaticBodyPolicy
{
    double ownBodyFraction=.25;
    double minimumOwnSeconds=.030;
    double maximumOwnSeconds=.060;
};
inline const NativeVirtualAutomaticBodyPolicy& nativeVirtualDefaultAutomaticBodyPolicy()
{static const NativeVirtualAutomaticBodyPolicy policy;return policy;}
// Analytic range of a cubic Bezier (not just its knots or midpoint).
inline std::pair<double,double> nativeVirtualCubicRange(double y0,double y1,double y2,double y3)
{
    double lo=std::min(y0,y3),hi=std::max(y0,y3);
    const auto inspect=[&](double t){if(t>0&&t<1){const auto v=1-t;const auto y=v*v*v*y0+3*v*v*t*y1+3*v*t*t*y2+t*t*t*y3;lo=std::min(lo,y);hi=std::max(hi,y);}};
    const auto a=-y0+3*y1-3*y2+y3,b=2*(y0-2*y1+y2),c=y1-y0;
    if(std::abs(a)<1.e-14){if(std::abs(b)>1.e-14)inspect(-c/b);}
    else {const auto d=b*b-4*a*c;if(d>=0){const auto r=std::sqrt(d);inspect((-b-r)/(2*a));inspect((-b+r)/(2*a));}}
    return {lo,hi};
}
inline std::pair<double,double> nativeVirtualPitchCurveRange(const std::vector<PitchCurveEditPoint>& points)
{
    if(points.empty())return {0,0};
    const auto invalid=std::numeric_limits<double>::quiet_NaN();
    for(const auto& p:points)if(!std::isfinite(p.timeSeconds)||!std::isfinite(p.targetMidi)
        ||!std::isfinite(p.bezierX1)||!std::isfinite(p.bezierX2)||!std::isfinite(p.bezierY1)||!std::isfinite(p.bezierY2))return {invalid,invalid};
    const auto tangent=[&](std::size_t i)->double
    {
        if(i==0||i+1==points.size())return 0;
        const auto before=std::max(1.e-9,points[i].timeSeconds-points[i-1].timeSeconds),after=std::max(1.e-9,points[i+1].timeSeconds-points[i].timeSeconds);
        const auto a=(points[i].targetMidi-points[i-1].targetMidi)/float(before),b=(points[i+1].targetMidi-points[i].targetMidi)/float(after);
        if(a==0||b==0||std::signbit(a)!=std::signbit(b))return 0;
        const auto w1=2*after+before,w2=after+2*before;return float((w1+w2)/(w1/a+w2/b));
    };
    double lo=points.front().targetMidi,hi=lo;
    for(std::size_t i=1;i<points.size();++i)
    {
        const auto& a=points[i-1];const auto& b=points[i];const auto span=b.timeSeconds-a.timeSeconds;
        if(span<0)return {invalid,invalid};
        lo=std::min(lo,double(b.targetMidi));hi=std::max(hi,double(b.targetMidi));
        if(span<=1.e-9)continue; // directed steps: only the stored one-sided values exist
        const auto delta=double(b.targetMidi)-a.targetMidi;
        double y1=a.targetMidi+delta/3,y2=a.targetMidi+2*delta/3;
        switch(b.shape)
        {
            case PitchCurveShape::customBezier:y1=a.targetMidi+delta*b.bezierY1;y2=a.targetMidi+delta*b.bezierY2;break;
            case PitchCurveShape::natural:y1=a.targetMidi+span*tangent(i-1)/3;y2=b.targetMidi-span*tangent(i)/3;break;
            case PitchCurveShape::smooth:y1=a.targetMidi;y2=b.targetMidi;break;
            case PitchCurveShape::easeIn:y1=a.targetMidi;y2=a.targetMidi+delta/3;break;
            case PitchCurveShape::easeOut:y1=a.targetMidi+2*delta/3;y2=b.targetMidi;break;
            case PitchCurveShape::linear:break;
        }
        const auto range=nativeVirtualCubicRange(a.targetMidi,y1,y2,b.targetMidi);lo=std::min(lo,range.first);hi=std::max(hi,range.second);
    }
    return {lo,hi};
}
// The persistent codec's 1ms bound applies to the WHOLE window, not to
// its exact pieces at source knots. Encode each piece on unit time first.
inline bool encodeNativeVirtualAutomaticCubic(PitchCurveEditPoint first,PitchCurveEditPoint last,
    double x1,double y1,double x2,double y2,std::vector<PitchCurveEditPoint>& output,juce::String& error)
{
    const auto from=first.timeSeconds,span=last.timeSeconds-from;
    if(!std::isfinite(span)||span<=1.e-9){error="Collapsed automatic cubic piece";return false;}
    first.timeSeconds=0;last.timeSeconds=1;
    if(!nativeVirtualCurveFromAbsoluteGrips(first,last,(x1-from)/span,y1,(x2-from)/span,y2,output,error))return false;
    for(auto& p:output)p.timeSeconds=from+span*p.timeSeconds;
    output.front().timeSeconds=from;output.back().timeSeconds=from+span;return true;
}
// Only NEW generated curves call this. Baseline is the existing linear source
// target with right-owned note boundaries, including directed step guards.
// Split at its real knots, then add an affine function to the exact cubic;
// no source contour sampling/flattening, voicing or source clock edits occur.
inline bool blendNativeVirtualAutomaticPitch(const std::vector<PitchCurveEditPoint>& bridge,
    const std::vector<PitchCurveEditPoint>& baseline,double amplitude,
    std::vector<PitchCurveEditPoint>& output,juce::String& error)
{
    output.clear();
    if(!std::isfinite(amplitude)||amplitude<0||amplitude>1){error="Invalid automatic glide amplitude (expected 0..1)";return false;}
    if(amplitude==0)return true;
    const auto bridgeRange=nativeVirtualPitchCurveRange(bridge);
    if(bridge.size()<2||!std::isfinite(bridgeRange.first)||!std::isfinite(bridgeRange.second)
        ||bridgeRange.first<0||bridgeRange.second>127||bridgeRange.second-bridgeRange.first>7.+1.e-5)
    {error="Automatic glide exceeds the 7 semitone musical limit or MIDI bounds; original targets retained";return false;}
    if(amplitude==1){output=bridge;return true;}
    if(bridge.size()<2||baseline.size()<2){error="Automatic glide lacks its original target baseline";return false;}
    for(std::size_t i=1;i<baseline.size();++i)if(baseline[i].shape!=PitchCurveShape::linear)
    {error="Automatic amplitude cannot replace authored nonlinear targets";return false;}
    std::vector<double> cuts{bridge.front().timeSeconds,bridge.back().timeSeconds};
    for(const auto& p:baseline)if(p.timeSeconds>cuts.front()&&p.timeSeconds<bridge.back().timeSeconds)cuts.push_back(p.timeSeconds);
    for(const auto& p:bridge)if(p.timeSeconds>bridge.front().timeSeconds&&p.timeSeconds<bridge.back().timeSeconds)cuts.push_back(p.timeSeconds);
    std::sort(cuts.begin(),cuts.end());cuts.erase(std::unique(cuts.begin(),cuts.end()),cuts.end());
    for(std::size_t i=1;i<cuts.size();++i)
    {
        const auto from=cuts[i-1],to=cuts[i];
        const auto base0=evaluatePitchCurve(baseline,from),base1=evaluatePitchCurve(baseline,to);
        if(to-from<=1.e-9)
        {
            if(output.empty())output.push_back({from,float((1-amplitude)*base0+amplitude*evaluatePitchCurve(bridge,from)),PitchCurveShape::linear});
            output.push_back({to,float((1-amplitude)*base1+amplitude*evaluatePitchCurve(bridge,to)),PitchCurveShape::linear});continue;
        }
        std::vector<PitchCurveEditPoint> slice;
        if(!sliceNativePitchCurve(bridge,from,to,slice)){error="Cannot crop generated glide for amplitude";return false;}
        for(std::size_t j=1;j<slice.size();++j)
        {
            auto a=slice[j-1],b=slice[j];a.timeSeconds+=from;b.timeSeconds+=from;
            const auto span=b.timeSeconds-a.timeSeconds;
            double x1=a.timeSeconds+span/3,x2=a.timeSeconds+2*span/3,y1=0,y2=0;
            if(b.shape==PitchCurveShape::customBezier)
            {x1=a.timeSeconds+span*b.bezierX1;x2=a.timeSeconds+span*b.bezierX2;y1=a.targetMidi+(b.targetMidi-a.targetMidi)*b.bezierY1;y2=a.targetMidi+(b.targetMidi-a.targetMidi)*b.bezierY2;}
            else
            {const auto p=evaluatePitchCurve(slice,a.timeSeconds-from+span/3),q=evaluatePitchCurve(slice,a.timeSeconds-from+2*span/3);y1=3*p-1.5*q-a.targetMidi*5./6+b.targetMidi/3.;y2=3*q-1.5*p+a.targetMidi/3.-b.targetMidi*5./6;}
            const auto mix=[&](double x,double y){return amplitude*y+(1-amplitude)*(base0+(base1-base0)*(x-from)/(to-from));};
            y1=mix(x1,y1);y2=mix(x2,y2);a.targetMidi=float(mix(a.timeSeconds,a.targetMidi));b.targetMidi=float(mix(b.timeSeconds,b.targetMidi));
            std::vector<PitchCurveEditPoint> piece;
            if(!encodeNativeVirtualAutomaticCubic(a,b,x1,y1,x2,y2,piece,error))return false;
            if(output.empty())output.push_back(piece.front());output.insert(output.end(),std::next(piece.begin()),piece.end());
        }
        if(output.size()>2048){error="Automatic amplitude exceeds virtual control budget; original targets retained";return false;}
    }
    const auto range=nativeVirtualPitchCurveRange(output);
    if(!std::isfinite(range.first)||!std::isfinite(range.second)||range.first<0||range.second>127||range.second-range.first>7.+1.e-5)
    {output.clear();error="Blended automatic glide exceeds the 7 semitone musical limit or MIDI bounds; original targets retained";return false;}
    return output.size()>=2;
}
struct NativeVirtualPitchPlan
{
    juce::String groupId,issue;
    std::vector<juce::String> noteIds;
    std::vector<PitchCurveEditPoint> points; // absolute project target time/MIDI
    bool active=false,manual=false,includeBaseCurve=false,conflictingWindows=false;
    std::vector<NativeVirtualPitchPlan> segments; // disjoint per-hop windows, never one whole-chain chord
    bool explicitGroupEdit=false; // frozen automatic hops also have stored points
};
inline void isolateNativeVirtualPitchWindowConflicts(NativeVirtualPitchPlan& plan)
{
    std::vector<bool> conflicts(plan.segments.size(),false);
    for(std::size_t i=0;i<plan.segments.size();++i)for(std::size_t j=0;j<i;++j)
    {
        const auto& a=plan.segments[i];const auto& b=plan.segments[j];
        if(!a.active||!b.active||a.points.empty()||b.points.empty())continue;
        const bool incident=std::any_of(a.noteIds.begin(),a.noteIds.end(),[&](const auto& id){return std::find(b.noteIds.begin(),b.noteIds.end(),id)!=b.noteIds.end();});
        if(incident&&std::min(a.points.back().timeSeconds,b.points.back().timeSeconds)>std::max(a.points.front().timeSeconds,b.points.front().timeSeconds)+1.e-7)
            conflicts[i]=conflicts[j]=true;
    }
    for(std::size_t i=0;i<conflicts.size();++i)if(conflicts[i])
    {
        plan.conflictingWindows=true;plan.segments[i].active=false;
        plan.segments[i].issue="Incident virtual hop curve windows overlap; shorten a window explicitly";
    }
    if(plan.conflictingWindows)plan.issue="Incident virtual hop curve windows overlap; bindings and authored controls retained, conflicting pitch windows suspended";
}
// One common target bridge for the selected route, not two competing pitch
// writers on a three-source overlap. No source voicing, music or clocks change.
// The eventual renderer must still retain the request's original unvoiced mask.
inline NativeVirtualPitchPlan planNativeVirtualPitch(const TrackData& track,
    const NativeVirtualGroup& group,const NativeVirtualConnectionPlan& geometry,
    double automaticFrom=-std::numeric_limits<double>::infinity(),double automaticTo=std::numeric_limits<double>::infinity(),
    bool reliableAutomaticAnchors=false,const NativeVirtualAutomaticBodyPolicy* automaticBodyPolicy=nullptr,
    double automaticGlideAmplitude=1.0,const NativeVirtualClipExpansionCache* expansion=nullptr,
    const NativeVirtualEndpointIndex* endpointIndex=nullptr,bool segmentsOnly=false)
{
    auto& profile=nativeVirtualPitchProfile();
    const auto profileStart=profile.enabled?juce::Time::getMillisecondCounterHiRes():0.;
    if(profile.enabled)++profile.calls;
    const auto anchorStart=[&]{return profile.enabled?juce::Time::getMillisecondCounterHiRes():0.;};
    const auto addStage=[&](double& sink,double start){if(profile.enabled)sink+=juce::Time::getMillisecondCounterHiRes()-start;};
    NativeVirtualPitchPlan out;out.groupId=group.id;out.manual=!group.pitchCurve.empty();
    out.explicitGroupEdit=out.manual&&!group.automaticallyCreated;
    if(!group.enabled||(!group.automaticPitch&&group.pitchCurve.empty()&&!group.sharedPitch&&group.hopPitchCurves.empty()))return out;
    if(!validateNativeVirtualPitchEncoding(group,out.issue))return out;
    // The ordinary application and the offline producer share the same policy.
    // Only a NEW automatic source-trend glide opts in; saved/manual curves and
    // imported/frozen targets remain the author's exact existing authority.
    if(!reliableAutomaticAnchors&&group.automaticPitch&&group.pitchCurve.empty())
    {
        const auto eligibilityStart=anchorStart();
        bool any=false,eligible=true,bodyEligible=group.hopPitchCurves.empty();
        for(const auto& id:group.orderedNoteIds)
        {
            const NoteData* found=nullptr;
            if(endpointIndex){const auto it=endpointIndex->endpoints.find(id);if(it!=endpointIndex->endpoints.end())found=it->second.note;}
            else for(const auto& parent:track.clips)for(const auto& n:parent.notes)if(n.id==id)found=&n;
            if(!found){eligible=false;break;}
            if(found->pronunciationKind==PronunciationKind::transition)continue;
            bodyEligible&=!found->nativePitchHandlesPlaced;
            any=true;eligible&=found->nativeSourceTrendTranspose&&found->materialTargetPitchLocked&&found->sourcePitchMeasured
                &&!found->pitchSupportAuthored&&found->pitchControlPoints.empty()
                &&std::none_of(found->contour.begin(),found->contour.end(),[](const auto& p){return p.hasManualTarget;});
        }
        reliableAutomaticAnchors=any&&eligible;
        // Empty automatic controls are derived, not a frozen author line. This
        // is also the GUI/render entry, using the same policy as the producer.
        if(reliableAutomaticAnchors&&bodyEligible&&!automaticBodyPolicy)
            automaticBodyPolicy=&nativeVirtualDefaultAutomaticBodyPolicy();
        if(profile.enabled){++profile.automaticCalls;if(reliableAutomaticAnchors)++profile.anchorSearches;}
        addStage(profile.eligibilityMs,eligibilityStart);
    }
    if(!std::isfinite(group.pitchDurationSeconds)||group.pitchDurationSeconds<.002||group.pitchDurationSeconds>30)
    {out.issue="Invalid virtual glide duration";return out;}
    if(geometry.members.size()!=group.orderedNoteIds.size()||geometry.handovers.empty())
    {out.issue="Missing validated virtual geometry";return out;}
    const bool mapped=!geometry.contributionRanges.empty();
    const auto& roles=mapped?geometry.contributionMembers:geometry.members;
    if((roles.front().transition||roles.back().transition)&&group.pitchCurve.empty()&&group.hopPitchCurves.empty())
    {out.noteIds=group.orderedNoteIds;return out;} // incomplete hop: canonical single line holds the ordinary reference
    const bool oneBridge=roles.size()==3&&roles[1].transition;
    if(!group.sharedPitch&&group.pitchCurve.empty()&&((roles.size()>2&&!oneBridge)||!group.hopPitchCurves.empty()))
    {
        out.noteIds=group.orderedNoteIds;
        const auto hops=nativeVirtualPitchHops(group,geometry);
        for(const auto& hop:hops)
        {
            auto segment=planNativeVirtualPitch(track,hop.group,hop.geometry,automaticFrom,automaticTo,reliableAutomaticAnchors,automaticBodyPolicy,automaticGlideAmplitude,expansion,endpointIndex);
            if(segment.active)out.segments.push_back(std::move(segment));
            else if(segment.issue.isNotEmpty()){if(out.issue.isNotEmpty())out.issue+="; ";out.issue+=(reliableAutomaticAnchors?hop.group.id+": ":juce::String())+segment.issue;}
        }
        // Adjacent automatic margins can overlap by less than one frame on
        // a short middle syllable. Partition ONLY auto/auto windows, then seek
        // real voiced anchors again through the SAME local Hermite planner.
        // Never clip sampled PCM, trim authored controls, or bypass conflicts.
        std::vector<std::pair<double,double>> bounds(out.segments.size(),{-std::numeric_limits<double>::infinity(),std::numeric_limits<double>::infinity()});
        for(std::size_t i=0;i<out.segments.size();++i)for(std::size_t j=0;j<i;++j)
        {
            const auto& a=out.segments[i];const auto& b=out.segments[j];if(a.manual||b.manual||a.points.empty()||b.points.empty())continue;
            const bool incident=std::any_of(a.noteIds.begin(),a.noteIds.end(),[&](const auto& id){return std::find(b.noteIds.begin(),b.noteIds.end(),id)!=b.noteIds.end();});
            const auto from=std::max(a.points.front().timeSeconds,b.points.front().timeSeconds),to=std::min(a.points.back().timeSeconds,b.points.back().timeSeconds);
            if(!incident||to<=from+1.e-7)continue;const auto seam=(from+to)*.5;
            const auto earlier=a.points.front().timeSeconds<b.points.front().timeSeconds?i:j,later=earlier==i?j:i;
            bounds[earlier].second=std::min(bounds[earlier].second,seam);bounds[later].first=std::max(bounds[later].first,seam);
        }
        for(std::size_t i=0;i<out.segments.size();++i)if(std::isfinite(bounds[i].first)||std::isfinite(bounds[i].second))
        {
            const auto hop=std::find_if(hops.begin(),hops.end(),[&](const auto& candidate){return candidate.group.id==out.segments[i].groupId;});
            if(hop==hops.end())continue;auto adjusted=planNativeVirtualPitch(track,hop->group,hop->geometry,bounds[i].first,bounds[i].second,reliableAutomaticAnchors,automaticBodyPolicy,automaticGlideAmplitude,expansion,endpointIndex);
            if(adjusted.active)out.segments[i]=std::move(adjusted); // unsupported anchors retain explicit conflict diagnostics
        }
        // Non-overlap alone is insufficient on short syllables: two legal
        // incident windows can leave only 0..4ms of the ordinary target body.
        // Allocate a supported own-only interval jointly, BEFORE the producer
        // freezes NEW auto controls. Saved/manual/runtime callers do not opt in.
        if(automaticBodyPolicy&&reliableAutomaticAnchors&&group.automaticPitch&&group.hopPitchCurves.empty())
        {
            const auto& policy=*automaticBodyPolicy;
            const bool validPolicy=std::isfinite(policy.ownBodyFraction)&&policy.ownBodyFraction>=0&&policy.ownBodyFraction<=1
                &&std::isfinite(policy.minimumOwnSeconds)&&policy.minimumOwnSeconds>=.030
                &&std::isfinite(policy.maximumOwnSeconds)&&policy.maximumOwnSeconds>=policy.minimumOwnSeconds;
            std::vector<bool> withdraw(out.segments.size(),false),rebudget(out.segments.size(),false);
            const auto ownBodyRuns=[&](const juce::String& id)
            {
                std::vector<std::pair<double,double>> runs;
                const NoteData* note=nullptr;const ClipData* parent=nullptr;const ClipData* owner=nullptr;
                for(const auto& p:track.clips)for(const auto& n:p.notes)if(n.id==id){if(note)return runs;note=&n;parent=&p;}
                if(!note||note->nativeUnpitched||note->pronunciationKind!=PronunciationKind::normal||!note->sourcePitchMeasured
                    ||note->sourceMidiCenter<0||note->nativeSegments.empty()||note->contour.size()<2)return runs;
                owner=parent->parts.empty()?parent:nullptr;
                for(const auto& part:parent->parts)if(part.id==note->clipPartId){if(owner)return runs;owner=&part;}
                if(!owner||!owner->nativeSourcePitchComplete||owner->nativeSourcePitchPending||owner->materialSourceAnalysisPending
                    ||!owner->nativeSourcePitch||owner->nativeSourcePitch->empty())return runs;
                NativeVirtualMember physical;juce::String issue;
                if(!resolveNativeVirtualMember(track,id,physical,issue,false))return runs;
                const auto offset=parent->parts.empty()?0.:owner->startSeconds;
                const auto ownerOrigin=parent->startSeconds+offset,noteOrigin=parent->startSeconds+note->startSeconds;
                auto local=*note;local.startSeconds-=offset;
                const auto clock=nativeClipClock(*owner);const auto row=nativeNoteSourceTiming(local,*owner,clock);
                const auto timing=pronunciationTimingFor(row);
                const auto protectedEnd=std::max(timing.alignmentSeconds,timing.consonantEndSeconds);
                std::vector<std::pair<double,double>> vowels;
                for(const auto& segment:row.segments)if(segment.role==NativeSegmentRole::vowel)
                {
                    const auto a=std::max({segment.sourceStartSeconds,protectedEnd,physical.sourceFromSeconds});
                    const auto b=std::min(segment.sourceEndSeconds,physical.sourceToSeconds);
                    if(!std::isfinite(a)||!std::isfinite(b)||b<=a)continue;
                    const auto from=std::max({ownerOrigin+nativeTargetTimeAt(clock,a-owner->sourceOffsetSeconds),physical.from,noteOrigin});
                    const auto to=std::min({ownerOrigin+nativeTargetTimeAt(clock,b-owner->sourceOffsetSeconds),physical.to,noteOrigin+note->durationSeconds});
                    if(to>from)vowels.emplace_back(from,to);
                }
                // Derived contour support is already projected by the original
                // source clock. Never bridge a UV hole, sparse gap or fixed C.
                std::vector<std::pair<double,double>> supported;
                for(std::size_t i=1;i<note->contour.size();++i)
                {
                    const auto& a=note->contour[i-1];const auto& b=note->contour[i];
                    if(!a.voiced||!b.voiced||!std::isfinite(a.timeSeconds)||!std::isfinite(b.timeSeconds)
                        ||!(b.timeSeconds>a.timeSeconds)||b.timeSeconds-a.timeSeconds>.030)continue;
                    for(const auto& vowel:vowels)
                    {
                        const auto from=std::max(vowel.first,noteOrigin+a.timeSeconds),to=std::min(vowel.second,noteOrigin+b.timeSeconds);
                        if(to>from)supported.emplace_back(from,to);
                    }
                }
                std::sort(supported.begin(),supported.end());
                for(const auto& span:supported)
                    if(!runs.empty()&&span.first<=runs.back().second+1.e-9)runs.back().second=std::max(runs.back().second,span.second);
                    else runs.push_back(span);
                return runs;
            };
            const auto decline=[&](std::size_t i,std::size_t j,const juce::String& id,const char* reason)
            {
                withdraw[i]=withdraw[j]=true;
                if(out.issue.isNotEmpty())out.issue+="; ";
                out.issue+="Mod100 automatic own-body dwell unavailable ["+id+"]: "+reason+"; affected new auto hops withdrawn";
            };
            for(std::size_t i=0;i<out.segments.size();++i)for(std::size_t j=0;j<out.segments.size();++j)
            {
                const auto& incoming=out.segments[i];const auto& outgoing=out.segments[j];
                if(i==j||!incoming.active||!outgoing.active||incoming.manual||outgoing.manual
                    ||incoming.points.empty()||outgoing.points.empty()||incoming.noteIds.empty()||outgoing.noteIds.empty()
                    ||incoming.noteIds.back()!=outgoing.noteIds.front())continue;
                const auto& id=incoming.noteIds.back();
                if(!validPolicy){decline(i,j,id,"invalid musical geometry policy");continue;}
                const auto runs=ownBodyRuns(id);double supportedSeconds=0;
                for(const auto& run:runs)supportedSeconds+=run.second-run.first;
                const auto requested=std::max(policy.minimumOwnSeconds,std::min(policy.maximumOwnSeconds,policy.ownBodyFraction*supportedSeconds));
                const auto oldEnd=incoming.points.back().timeSeconds,oldStart=outgoing.points.front().timeSeconds;
                bool already=false;std::optional<std::pair<double,double>> dwell;double best=std::numeric_limits<double>::infinity();
                for(const auto& run:runs)
                {
                    if(std::min(oldStart,run.second)-std::max(oldEnd,run.first)>=requested-1.e-8){already=true;break;}
                    if(run.second-run.first<requested-1.e-8)continue;
                    // Centre preference comes from the ACTUAL incident window
                    // gap, not a score midpoint; clamp only into proven V runs.
                    const auto from=std::clamp((oldEnd+oldStart-requested)*.5,run.first,std::max(run.first,run.second-requested));
                    const auto to=from+requested;
                    const auto cost=std::max(0.,oldEnd-from)+std::max(0.,to-oldStart);
                    if(cost<best){best=cost;dwell=std::pair<double,double>{from,to};}
                }
                if(already)continue;
                if(!dwell){decline(i,j,id,"no continuous measured post-P/C vowel interval fits the requested dwell");continue;}
                bounds[i].second=std::min(bounds[i].second,dwell->first);
                bounds[j].first=std::max(bounds[j].first,dwell->second);
                rebudget[i]=rebudget[j]=true;
            }
            for(std::size_t i=0;i<out.segments.size();++i)
            {
                auto& segment=out.segments[i];
                if(withdraw[i]){segment.active=false;segment.issue="New automatic hop withdrawn: unsupported ordinary own-body dwell";continue;}
                if(!rebudget[i])continue;
                const auto hop=std::find_if(hops.begin(),hops.end(),[&](const auto& h){return h.group.id==segment.groupId;});
                if(hop==hops.end())continue;
                auto adjusted=planNativeVirtualPitch(track,hop->group,hop->geometry,bounds[i].first,bounds[i].second,reliableAutomaticAnchors,automaticBodyPolicy,automaticGlideAmplitude,expansion,endpointIndex);
                if(adjusted.active)segment=std::move(adjusted);
                else
                {
                    segment.active=false;segment.issue="New automatic hop withdrawn after own-body dwell anchor re-seek: "+adjusted.issue;
                    if(out.issue.isNotEmpty())out.issue+="; ";out.issue+=segment.groupId+": "+segment.issue;
                }
            }
        }
        isolateNativeVirtualPitchWindowConflicts(out);
        for(const auto& segment:out.segments)if(segment.active)out.points.insert(out.points.end(),segment.points.begin(),segment.points.end());
        std::stable_sort(out.points.begin(),out.points.end(),[](const auto& a,const auto& b){return a.timeSeconds<b.timeSeconds;});
        out.active=!out.points.empty();return out;
    }
    struct Endpoint {const NoteData* note=nullptr;double origin=0;};
    std::vector<Endpoint> endpoints;
    for(std::size_t i=0;i<geometry.members.size();++i)
    {
        const auto& member=geometry.members[i];
        if(member.noteId!=group.orderedNoteIds[i]){out.issue="Pitch route and source route disagree";return out;}
        Endpoint endpoint;
        if(endpointIndex)
        {
            const auto it=endpointIndex->endpoints.find(member.noteId);
            if(it!=endpointIndex->endpoints.end())
            {
                if(!it->second.note){out.issue="Ambiguous virtual pitch endpoint";return out;}
                endpoint={it->second.note,it->second.parent->startSeconds+it->second.note->startSeconds};
            }
        }
        else for(const auto& parent:track.clips)for(const auto& note:parent.notes)if(note.id==member.noteId)
        {if(endpoint.note){out.issue="Ambiguous virtual pitch endpoint";return out;}endpoint={&note,parent.startSeconds+note.startSeconds};}
        if(!endpoint.note){out.issue="Missing virtual pitch endpoint";return out;}
        // A hand-edited note is never silently reshaped by import optimization.
        if(!member.transition&&group.pitchCurve.empty()&&!group.sharedPitch&&(endpoint.note->pitchSupportAuthored||!endpoint.note->pitchControlPoints.empty()
            ||std::any_of(endpoint.note->contour.begin(),endpoint.note->contour.end(),[](const auto& p){return p.hasManualTarget;})))
        {out.issue="Manual note pitch is protected; edit the virtual curve explicitly";return out;}
        endpoints.push_back(endpoint);out.noteIds.push_back(member.noteId);
    }
    if(group.sharedPitch&&group.pitchCurve.empty())
    {
        const auto sharedStart=anchorStart();
        if(profile.enabled)++profile.sharedCalls;
        // Single-line overlays already own the shared base. They only consume
        // explicit hop segments, never this duplicate millisecond projection.
        const auto lines=segmentsOnly?SharedPitchLines{}:nativeVirtualSharedPitchLines(track,group,{},nullptr,nullptr,expansion);
        const SharedPitchLineMember* shared=nullptr;
        for(const auto& id:group.orderedNoteIds)if(const auto* member=lines.memberFor(id)){shared=member;break;}
        if(shared&&shared->line)
        {
            // Sample EVERY member from its OWN line over its OWN extent. A shared
            // group can span different owners or an inserted bridge, and one
            // member's line is only defined inside that note: sampling it across
            // the whole window clamped its edge value over its neighbours
            // (measured a full semitone at the following note's start, which is
            // heard as an out-of-tune attack). Scanning the union of members keeps
            // every imported note on its own target.
            for(std::size_t i=0;i<geometry.members.size();++i)
            {
                const auto& member=geometry.members[i];
                const auto* lineMember=lines.memberFor(member.noteId);
                if(!lineMember||!lineMember->line)continue;
                const auto a=member.from,b=member.to;
                if(!(b-a>1.e-9))continue;
                const auto count=std::clamp(int(std::ceil((b-a)/.001)),1,20000);
                for(int k=0;k<=count;++k)
                {
                    const auto t=a+(b-a)*double(k)/count;
                    out.points.push_back({t,lineMember->line->midiAt(t),PitchCurveShape::linear});
                }
            }
            std::stable_sort(out.points.begin(),out.points.end(),[](const auto& a,const auto& b){return a.timeSeconds<b.timeSeconds;});
        }
        else if(!segmentsOnly)out.issue="Shared virtual source line is unavailable";
        for(auto hop:nativeVirtualPitchHops(group,geometry))if(!hop.group.pitchCurve.empty())
        {
            hop.group.automaticPitch=false;auto segment=planNativeVirtualPitch(track,hop.group,hop.geometry,automaticFrom,automaticTo,reliableAutomaticAnchors,automaticBodyPolicy,automaticGlideAmplitude,expansion,endpointIndex);
            if(segment.active)out.segments.push_back(std::move(segment));
        }
        isolateNativeVirtualPitchWindowConflicts(out);
        addStage(profile.sharedLinesMs,sharedStart);
        const bool hasLocal=std::any_of(out.segments.begin(),out.segments.end(),[](const auto& segment){return segment.active;});
        out.includeBaseCurve=!out.points.empty()&&!out.segments.empty();out.active=!out.points.empty()||hasLocal;return out;
    }
    struct Anchor {double time=0;float midi=0;double slope=0;};
    const auto findAnchor=[&](const Endpoint& endpoint,double desired,double low,double high)->std::optional<Anchor>
    {
        const auto anchorClock=anchorStart();
        const auto& note=*endpoint.note;
        const auto failAnchor=[&]{addStage(profile.anchorMs,anchorClock);return std::optional<Anchor>{};};
        if(note.nativeUnpitched||note.contour.size()<2)return failAnchor();
        auto own=ownPitchPoints(note);if(own.empty())return failAnchor();
        const bool guarded=reliableAutomaticAnchors&&group.pitchCurve.empty();
        const auto reliable=guarded?nativeVirtualReliableTargetRange(note):std::optional<std::pair<float,float>>{};
        if(guarded&&!reliable)return failAnchor();
        // Evaluate the current target in its actual absolute coordinate system.
        // At e.g. 142.83+.045, subtracting origin reads the opposite side of a
        // genuine corner. Preserve coincident points/order for LAST/right ties.
        for(auto& point:own)point.timeSeconds+=endpoint.origin;
        std::optional<Anchor> best;double distance=std::numeric_limits<double>::infinity();
        for(std::size_t i=0;i+1<note.contour.size();++i)
        {
            const auto& a=note.contour[i];const auto& b=note.contour[i+1];
            // Adjacent stable voiced evidence only, never an isolated spike,
            // an extrapolated empty contour or a long gap in detection.
            if(!a.voiced||!b.voiced||!std::isfinite(a.timeSeconds)||!std::isfinite(b.timeSeconds)
                ||!std::isfinite(a.relativeCents)||!std::isfinite(b.relativeCents)
                // A derivative needs meaningful separation, but 1ms is not an
                // acoustic minimum. Dense projected targets remain real support.
                ||b.timeSeconds-a.timeSeconds<=1.e-7||b.timeSeconds-a.timeSeconds>.030)continue;
            const auto local=std::clamp(desired-endpoint.origin,a.timeSeconds,b.timeSeconds);
            const auto time=endpoint.origin+local;
            if(local<0||local>note.durationSeconds||time<low-1.e-8||time>high+1.e-8)continue;
            const auto midi=evaluatePitchCurve(own,time);
            const auto first=evaluatePitchCurve(own,endpoint.origin+a.timeSeconds),last=evaluatePitchCurve(own,endpoint.origin+b.timeSeconds);
            if(!std::isfinite(midi)||midi<0||midi>127||!std::isfinite(first)||!std::isfinite(last))continue;
            if(guarded)
            {
                if(midi<reliable->first-1.e-4f||midi>reliable->second+1.e-4f)continue;
                // A voiced pair alone does not establish a stable body anchor:
                // require 30 ms of contiguous measured support near this time,
                // with at most one semitone of CURRENT target excursion. This
                // rejects the brief +7st onset in ka instead of spreading it.
                const auto from=std::max(0.,local-.015),to=std::min(note.durationSeconds,local+.015);
                double covered=0;float minimum=midi,maximum=midi;
                for(std::size_t j=1;j<note.contour.size();++j)
                {
                    const auto& x=note.contour[j-1];const auto& y=note.contour[j];
                    const auto lo=std::max(from,x.timeSeconds),hi=std::min(to,y.timeSeconds);
                    // Count every positive voiced span, including tiny corner
                    // guards; otherwise their omitted nanoseconds accumulate
                    // and falsely fail the unchanged 30ms coverage threshold.
                    if(hi<=lo||!x.voiced||!y.voiced||!(y.timeSeconds>x.timeSeconds)||y.timeSeconds-x.timeSeconds>.030)continue;
                    covered+=hi-lo;
                    for(const auto t:{lo,hi}){const auto value=evaluatePitchCurve(own,endpoint.origin+t);minimum=std::min(minimum,value);maximum=std::max(maximum,value);}
                }
                if(covered<.030-1.e-8||maximum-minimum>1.f)continue;
            }
            const auto d=std::abs(time-desired);if(d>=distance)continue;
            distance=d;best=Anchor{time,midi,(last-first)/(b.timeSeconds-a.timeSeconds)};
        }
        addStage(profile.anchorMs,anchorClock);
        return best;
    };
    if(!group.pitchCurve.empty())
    {
        if(profile.enabled)++profile.decodedCalls;
        const auto from=geometry.members.front().to+group.pitchFromOffsetSeconds;
        const auto to=geometry.members.back().from+group.pitchToOffsetSeconds;
        const auto left=findAnchor(endpoints.front(),from,from-1.e-7,from+1.e-7);
        const auto right=findAnchor(endpoints.back(),to,to-1.e-7,to+1.e-7);
        if(!left||!right||(group.pitchCurveEncoding==2?std::abs(to-from):to-from)<.001){out.issue="Saved virtual curve retains its binding but needs supported voiced anchors";return out;}
        if(group.pitchCurveEncoding==2)
        {out.active=decodeNativeVirtualCurveV2(group,from,to,left->midi,right->midi,out.points,out.issue);return out;}
        for(auto p:group.pitchCurve)
        {
            const auto u=p.timeSeconds;p.timeSeconds=from+u*(to-from);p.targetMidi+=float(left->midi+(right->midi-left->midi)*u);
            if(!std::isfinite(p.targetMidi)||p.targetMidi<0||p.targetMidi>127){out.points.clear();out.issue="Moved virtual curve exceeds pitch range";return out;}
            out.points.push_back(p);
        }
        out.active=true;return out;
    }
    if(!std::isfinite(automaticGlideAmplitude)||automaticGlideAmplitude<0||automaticGlideAmplitude>1)
    {out.issue="Invalid automatic glide amplitude (expected 0..1)";return out;}
    if(automaticGlideAmplitude==0)
    {out.issue="Automatic glide amplitude is zero; original own/source targets retained";return out;}
    // Keep endpoints near the actual handover. For a wholly unvoiced bridge,
    // reference pitch may cross the bridge, while only real voiced requests
    // can consume it. Never seek arbitrarily far into an adjacent syllable.
    const auto half=group.pitchDurationSeconds*.5;
    const auto leftBoundary=geometry.handovers.front().from;
    const auto rightBoundary=geometry.handovers.back().to;
    auto leftLow=std::max(leftBoundary-group.pitchDurationSeconds,automaticFrom),leftHigh=std::min(leftBoundary+half,automaticTo);
    auto rightLow=std::max(rightBoundary-half,automaticFrom),rightHigh=std::min(rightBoundary+group.pitchDurationSeconds,automaticTo);
    double desiredLeft=leftBoundary-half,desiredRight=rightBoundary+half;
    if(reliableAutomaticAnchors)
    {
        // Musical timing belongs to the ORDINARY notes, not the VC carrier.
        // The former first-handover - half / last-handover + half policy made
        // pitchDuration an EXTRA margin around the entire preutterance/VC span:
        // a 100 ms setting could bend most of the preceding vowel. Use the
        // ordinary score boundary for both direct CV->CV and CV->VC->CV routes.
        // Never search farther into the body when late voiced anchors are absent.
        const auto seam=endpoints.back().origin;
        const auto lead=std::min(half,endpoints.front().note->durationSeconds*.20);
        const auto lag=std::min(half,endpoints.back().note->durationSeconds*.20);
        leftLow=std::max(seam-lead,automaticFrom);
        const auto ordinaryOverlapFrom=std::max(geometry.members.front().from,geometry.members.back().from);
        const auto ordinaryOverlapTo=std::min(geometry.members.front().to,geometry.members.back().to);
        if(ordinaryOverlapTo>ordinaryOverlapFrom+1.e-7)
            leftLow=std::max(leftLow,ordinaryOverlapFrom);
        leftHigh=std::min(seam,automaticTo);
        rightLow=std::max(seam,automaticFrom);
        rightHigh=std::min(seam+lag,automaticTo);
        desiredLeft=leftLow;desiredRight=rightHigh;
    }
    if(leftLow>leftHigh||rightLow>rightHigh){out.issue="No supported automatic pitch margin between adjacent windows";return out;}
    const auto left=findAnchor(endpoints.front(),std::clamp(desiredLeft,leftLow,leftHigh),leftLow,leftHigh);
    const auto right=findAnchor(endpoints.back(),std::clamp(desiredRight,rightLow,rightHigh),rightLow,rightHigh);
    if(!left||!right){out.issue=reliableAutomaticAnchors
        ?"Mod100 automatic glide skipped: no ordinary current-target body anchor (duration-weighted median/MAD target, 30ms voiced support, <=1st local excursion) in the legal handover margins"
        :"No stable voiced evidence near both virtual endpoints";return out;}
    const auto span=right->time-left->time;
    if(span<.001){out.issue="Virtual voiced anchors have no positive target span";return out;}
    // An automatic glide must stay inside a musical interval. A real measured
    // project carried one three-note group whose curve spanned 11.7 semitones,
    // which is heard as an out-of-tune slide; the accepted reference generation
    // never exceeded 2.7. Clamp the ANCHOR interval, not each sample, so the glide
    // shape is preserved and only its total reach is bounded.
    // Cubic Hermite honours live target values and local trend. Bound only
    // pathological slopes; no global pitch-centre or vibrato rewrite occurs.
    const auto secant=(right->midi-left->midi)/span;
    const auto limit=std::max(12.,std::abs(secant)*3.);
    auto m0=std::clamp(left->slope,-limit,limit),m1=std::clamp(right->slope,-limit,limit);
    if(reliableAutomaticAnchors)
    {
        // New automatic musical bridges must not first bend AWAY from the next
        // note or overshoot it just because a source-tail tangent points there.
        // Ordered Bezier controls keep the entire cubic inside its ordinary
        // endpoint interval. Authored/saved Hermite controls are never rewritten.
        if(std::abs(secant)<1.e-9)m0=m1=0.;
        else
        {
            auto a=std::clamp(m0/secant,0.,3.),b=std::clamp(m1/secant,0.,3.);
            if(a+b>3.){const auto scale=3./(a+b);a*=scale;b*=scale;}
            m0=a*secant;m1=b*secant;
        }
    }
    const auto leftRange=reliableAutomaticAnchors?nativeVirtualReliableTargetRange(*endpoints.front().note):std::optional<std::pair<float,float>>{};
    const auto rightRange=reliableAutomaticAnchors?nativeVirtualReliableTargetRange(*endpoints.back().note):std::optional<std::pair<float,float>>{};
    const auto supportedLow=leftRange&&rightRange?std::min(leftRange->first,rightRange->first):0.f;
    const auto supportedHigh=leftRange&&rightRange?std::max(leftRange->second,rightRange->second):127.f;
    const auto y1=left->midi+span*m0/3.,y2=right->midi-span*m1/3.;
    const auto range=nativeVirtualCubicRange(left->midi,y1,y2,right->midi);
    // Runtime auto also needs the same 7st guard as explicit generation. Check
    // the FULL cubic: equal endpoints/midpoint can conceal opposite quarter lobes.
    if(range.second-range.first>7.+1.e-5)
    {out.issue="Automatic glide exceeds the 7 semitone musical limit; per-note targets retained";return out;}
    if(!std::isfinite(range.first)||!std::isfinite(range.second)||range.first<0||range.second>127
        ||(reliableAutomaticAnchors&&(range.first<supportedLow-1.e-4||range.second>supportedHigh+1.e-4)))
    {out.issue="Mod100 automatic glide skipped: Hermite exceeds the measured ordinary current-target body range or MIDI bounds; source residual and UV retained";return out;}
    // Preserve the endpoint-tangent cubic exactly. Three natural knots are a
    // DIFFERENT spline (horizontal outer tangents), even at a correct midpoint.
    const PitchCurveEditPoint first{left->time,left->midi,PitchCurveShape::linear},last{right->time,right->midi,PitchCurveShape::linear};
    std::vector<PitchCurveEditPoint> exact;
    if(!nativeVirtualCurveFromAbsoluteGrips(first,last,left->time+span/3,y1,left->time+2*span/3,y2,exact,out.issue))return out;
    // Retain the sparse three-anchor editing convention using exact subdivision.
    for(const auto bounds:{std::pair<double,double>{left->time,left->time+span*.5},{left->time+span*.5,right->time}})
    {
        std::vector<PitchCurveEditPoint> piece;if(!sliceNativePitchCurve(exact,bounds.first,bounds.second,piece))
        {out.points.clear();out.issue="Cannot encode the exact automatic glide cubic";return out;}
        for(auto& p:piece)p.timeSeconds+=bounds.first;
        if(out.points.empty())out.points.push_back(piece.front());out.points.insert(out.points.end(),std::next(piece.begin()),piece.end());
    }
    if(automaticGlideAmplitude<1)
    {
        // Ordinary targets only: typed VC carrier MIDI is never a third target.
        auto a=ownPitchPoints(*endpoints.front().note),b=ownPitchPoints(*endpoints.back().note);
        for(auto& p:a)p.timeSeconds+=endpoints.front().origin;for(auto& p:b)p.timeSeconds+=endpoints.back().origin;
        const auto seam=std::clamp(endpoints.back().origin,left->time,right->time);
        std::vector<PitchCurveEditPoint> baseline{{left->time,evaluatePitchCurve(a,left->time),PitchCurveShape::linear}};
        for(const auto& p:a)if(p.timeSeconds>left->time&&p.timeSeconds<seam)baseline.push_back(p);
        if(seam>left->time&&seam<right->time)
        {const auto before=std::nextafter(seam,-std::numeric_limits<double>::infinity());if(before>baseline.back().timeSeconds)baseline.push_back({before,evaluatePitchCurve(a,before),PitchCurveShape::linear});baseline.push_back({seam,evaluatePitchCurve(b,seam),PitchCurveShape::linear});}
        for(const auto& p:b)if(p.timeSeconds>seam&&p.timeSeconds<right->time)baseline.push_back(p);
        baseline.push_back({right->time,evaluatePitchCurve(b,right->time),PitchCurveShape::linear});
        std::vector<PitchCurveEditPoint> blended;
        if(!blendNativeVirtualAutomaticPitch(out.points,baseline,automaticGlideAmplitude,blended,out.issue)){out.points.clear();return out;}
        out.points=std::move(blended);
    }
    out.active=!out.points.empty();return out;
}
inline bool prepareNativeVirtualPitchCurve(const TrackData& track,const NativeVirtualGroup& group,const NativeVirtualConnectionPlan& geometry,
    const std::vector<PitchCurveEditPoint>& points,NativeVirtualGroup& candidate,juce::String& error)
{
    error.clear();if(points.size()<2||points.size()>2048){error="A virtual curve needs 2..2048 points";return false;}
    const auto from=points.front().timeSeconds,to=points.back().timeSeconds;const auto low=points.front().targetMidi,high=points.back().targetMidi;
    if(!std::isfinite(from)||!std::isfinite(to)||to-from<.001){error="A virtual curve needs supported target time";return false;}
    // A glide may not sweep an unmusical distance. One real project carried a
    // three-note group spanning 11.7 semitones, heard as an out-of-tune slide,
    // while the accepted generation never exceeded 2.7. Reject such a group here
    // so the caller keeps every note's own target instead of one long slide; the
    // endpoint round-trip contract below stays untouched.
    constexpr float maximumVirtualGlideSemitones = 7.f;
    {
        const auto range=nativeVirtualPitchCurveRange(points);
        if(!std::isfinite(range.first)||!std::isfinite(range.second)||range.first<0||range.second>127)
        {error="Virtual pitch cubic exceeds finite MIDI bounds between controls";return false;}
        if(range.second-range.first>maximumVirtualGlideSemitones+1.e-5)
        {error="Glide span "+juce::String(range.second-range.first,2)+" semitones exceeds the musical limit; per-note targets retained";return false;}
    }
    candidate=group;candidate.pitchCurve.clear();candidate.pitchCurveEncoding=2;
    candidate.pitchFromOffsetSeconds=from-geometry.members.front().to;candidate.pitchToOffsetSeconds=to-geometry.members.back().from;
    double previous=-std::numeric_limits<double>::infinity();
    for(auto point:points)
    {
        if(!std::isfinite(point.timeSeconds)||!std::isfinite(point.targetMidi)||point.timeSeconds<=previous||point.targetMidi<0||point.targetMidi>127){error="Invalid virtual pitch controls";return false;}
        previous=point.timeSeconds;point.timeSeconds=(point.timeSeconds-from)/(to-from);point.targetMidi-=low;candidate.pitchCurve.push_back(point);
    }
    candidate.pitchCurve.front().timeSeconds=0;candidate.pitchCurve.back().timeSeconds=1;candidate.pitchCurve.front().targetMidi=0;candidate.pitchCurve.back().targetMidi=high-low;
    if(!validateNativeVirtualPitchEncoding(candidate,error))return false;
    const auto reconstructed=planNativeVirtualPitch(track,candidate,geometry);
    if(!reconstructed.active){error=reconstructed.issue;return false;}
    if(std::abs(reconstructed.points.front().targetMidi-low)>1.e-4||std::abs(reconstructed.points.back().targetMidi-high)>1.e-4)
    {error="Keep the live endpoint anchors at supported times [group/hop="+group.id
        +" from="+juce::String(from,17)+" to="+juce::String(to,17)
        +" suppliedY="+juce::String(low,9)+","+juce::String(high,9)
        +" reconstructedY="+juce::String(reconstructed.points.front().targetMidi,9)+","+juce::String(reconstructed.points.back().targetMidi,9)+"]";return false;}
    return true;
}
template<class A,class B> inline bool sameNativeVirtualPitchControls(const A& a,const B& b)
{
    if(a.pitchCurveEncoding!=b.pitchCurveEncoding||a.pitchFromOffsetSeconds!=b.pitchFromOffsetSeconds||a.pitchToOffsetSeconds!=b.pitchToOffsetSeconds||a.pitchCurve.size()!=b.pitchCurve.size())return false;
    for(std::size_t i=0;i<a.pitchCurve.size();++i)
    {const auto& x=a.pitchCurve[i];const auto& y=b.pitchCurve[i];if(x.timeSeconds!=y.timeSeconds||x.targetMidi!=y.targetMidi||x.shape!=y.shape||x.bezierX1!=y.bezierX1||x.bezierY1!=y.bezierY1||x.bezierX2!=y.bezierX2||x.bezierY2!=y.bezierY2||x.highPrecisionBezier!=y.highPrecisionBezier)return false;}
    return true;
}
inline ResolvedConnectionPitchCurve resolvedNativeVirtualPitch(const NativeVirtualPitchPlan& plan)
{
    ResolvedConnectionPitchCurve curve;curve.connectionId=plan.groupId;curve.issue=plan.issue;
    if(!plan.active||plan.noteIds.size()<2||plan.points.size()<2)return curve;
    curve.active=true;curve.leftNoteId=plan.noteIds.front();curve.rightNoteId=plan.noteIds.back();
    curve.manualGroupPitch=plan.explicitGroupEdit;
    curve.affectedNoteIds=plan.noteIds;curve.points=plan.points;curve.fromSeconds=plan.points.front().timeSeconds;
    curve.toSeconds=plan.points.back().timeSeconds;curve.anchorSeconds=curve.toSeconds;return curve;
}
inline std::vector<ResolvedConnectionPitchCurve> nativeVirtualPitchCurvesForTrack(const TrackData& track,std::span<const NativeVirtualGroup> groups,bool manualOnly=false)
{
    std::vector<ResolvedConnectionPitchCurve> curves;
    for(const auto& group:groups)if(group.enabled&&group.trackId==track.id&&(!manualOnly||!group.pitchCurve.empty()||!group.hopPitchCurves.empty()))
    {
        NativeVirtualConnectionPlan geometry;juce::String issue;if(!resolveNativeVirtualGroup(track,group,geometry,issue))continue;
        const auto pitch=planNativeVirtualPitch(track,group,geometry);if(!pitch.active)continue;
        if((pitch.segments.empty()||pitch.includeBaseCurve)&&(!manualOnly||pitch.manual))curves.push_back(resolvedNativeVirtualPitch(pitch));
        for(const auto& segment:pitch.segments)if(segment.active&&(!manualOnly||segment.manual))curves.push_back(resolvedNativeVirtualPitch(segment));
    }
    return curves;
}
// A group curve is a request input even though original notes remain unchanged.
// Hash only curves affecting this clip, never add a suffix to legacy/off paths.
// The historic form serialised every affecting curve's full control list and ran
// FNV over the bytes, once per clip. On a real project a track carried 284
// curves / 557k controls, so a clip rewrote ~100 KB and FNV walked it again --
// 0.72 s of a 7.4 s preparation, for a 30-byte token. The index below holds each
// curve's own FNV (computed once per track) and the note-id -> curve map, so a
// clip only concatenates the 8-byte hashes of the curves that actually name one
// of its notes. The token is a pure function of the SELECTED curves in the
// original order, so "same selection <=> same token" keeps the historic 64-bit
// FNV collision strength. Pass a null index to keep the byte form exactly.
struct NativeVirtualPitchSuffixIndex
{
    std::map<std::string,std::vector<std::size_t>> byNoteId;
    std::vector<std::uint64_t> curveHashes;
};
// HACHI_VIRTUAL_PITCH_SUFFIX_TRANSLATION=0 restores the historic absolute
// control times in the suffix bytes exactly; unset (or any other value) writes
// the translation-invariant form.
inline bool nativeVirtualPitchSuffixTranslation()
{
    static const bool enabled=juce::SystemStats::getEnvironmentVariable(
        "HACHI_VIRTUAL_PITCH_SUFFIX_TRANSLATION",{}).trim()!="0";
    return enabled;
}
// `time` in the curve key's own frame: unchanged on the historic path, otherwise
// the quantised distance from the curve's own anchor. 1 us is 1/21 of one sample
// at 48 kHz, so no audible edit can hide inside one step, and two different
// absolute origins of the same window quantise to the same bits.
inline double nativeVirtualPitchSuffixRelativeSeconds(double time,double anchor)
{
    if(!nativeVirtualPitchSuffixTranslation())return time;
    return std::round((time-anchor)*1000000.0)/1000000.0;
}
// A resolved curve's control times are ABSOLUTE project times, so the historic
// suffix re-keyed a clip whenever the group slid horizontally, even though the
// same shape then drives the same relation to the notes it belongs to. Normalise
// against the curve's own left handover (points.front()), which moves with the
// group; the anchor itself is never written. The form still carries the full
// control list AND the window length, so changing any control time, the shape or
// the window still changes the token: only the shared absolute origin is dropped.
// The anchor must be a property of the curve alone (never of the clip), because
// the per-track index hashes each curve once and every clip reuses that hash.
inline std::uint64_t nativeVirtualPitchCurveBytesHash(
    const std::vector<ResolvedConnectionPitchCurve>& curves,std::size_t curveIndex)
{
    juce::MemoryOutputStream stream;
    const auto& curve=curves[curveIndex];
    const auto anchor=curve.points.empty()?0.0:curve.points.front().timeSeconds;
    stream.writeString(curve.connectionId);stream.writeInt(int(curve.points.size()));
    for(const auto& p:curve.points)
    {
        stream.writeDouble(nativeVirtualPitchSuffixRelativeSeconds(p.timeSeconds,anchor));
        stream.writeFloat(p.targetMidi);stream.writeInt(int(p.shape));stream.writeFloat(p.bezierX1);stream.writeFloat(p.bezierY1);stream.writeFloat(p.bezierX2);stream.writeFloat(p.bezierY2);stream.writeBool(p.highPrecisionBezier);
    }
    std::uint64_t hash=1469598103934665603ull;
    const auto* bytes=static_cast<const unsigned char*>(stream.getData());
    for(std::size_t i=0;i<stream.getDataSize();++i){hash^=bytes[i];hash*=1099511628211ull;}
    return hash;
}
inline NativeVirtualPitchSuffixIndex buildNativeVirtualPitchSuffixIndex(
    const std::vector<ResolvedConnectionPitchCurve>& curves)
{
    NativeVirtualPitchSuffixIndex index;
    index.curveHashes.reserve(curves.size());
    for(std::size_t curve=0;curve<curves.size();++curve)
    {
        index.curveHashes.push_back(nativeVirtualPitchCurveBytesHash(curves,curve));
        for(const auto& id:curves[curve].affectedNoteIds)
            index.byNoteId[id.toStdString()].push_back(curve);
    }
    return index;
}
inline std::string nativeVirtualPitchCacheSuffix(const std::vector<ResolvedConnectionPitchCurve>& curves,const ClipData& clip,
    const NativeVirtualPitchSuffixIndex* index=nullptr)
{
    const auto affectsClip=[&](const ResolvedConnectionPitchCurve& curve)
    {
        return curve.active&&std::any_of(clip.notes.begin(),clip.notes.end(),[&](const auto& note)
            {return std::find(curve.affectedNoteIds.begin(),curve.affectedNoteIds.end(),note.id)!=curve.affectedNoteIds.end();});
    };
    if(index!=nullptr)
    {
        std::vector<std::size_t> candidates;
        for(const auto& note:clip.notes)
            if(const auto found=index->byNoteId.find(note.id.toStdString());found!=index->byNoteId.end())
                candidates.insert(candidates.end(),found->second.begin(),found->second.end());
        std::sort(candidates.begin(),candidates.end());
        candidates.erase(std::unique(candidates.begin(),candidates.end()),candidates.end());
        juce::MemoryOutputStream selected;
        for(const auto curveIndex:candidates)
            if(curveIndex<curves.size()&&curveIndex<index->curveHashes.size()&&affectsClip(curves[curveIndex]))
                selected.writeInt64(static_cast<juce::int64>(index->curveHashes[curveIndex]));
        if(selected.getDataSize()==0)return {};
        std::uint64_t hash=1469598103934665603ull;
        const auto* bytes=static_cast<const unsigned char*>(selected.getData());
        for(std::size_t i=0;i<selected.getDataSize();++i){hash^=bytes[i];hash*=1099511628211ull;}
        return "|virtual-pitch="+juce::String::toHexString(static_cast<juce::int64>(hash)).toStdString();
    }
    juce::MemoryOutputStream stream;
    for(std::size_t curve=0;curve<curves.size();++curve)
        if(affectsClip(curves[curve]))
        {
            const auto& c=curves[curve];
            // Same anchor as nativeVirtualPitchCurveBytesHash: the curve's own
            // left handover, never the clip, so both paths agree byte for byte.
            const auto anchor=c.points.empty()?0.0:c.points.front().timeSeconds;
            stream.writeString(c.connectionId);stream.writeInt(int(c.points.size()));
            for(const auto& p:c.points)
            {
                stream.writeDouble(nativeVirtualPitchSuffixRelativeSeconds(p.timeSeconds,anchor));
                stream.writeFloat(p.targetMidi);stream.writeInt(int(p.shape));stream.writeFloat(p.bezierX1);stream.writeFloat(p.bezierY1);stream.writeFloat(p.bezierX2);stream.writeFloat(p.bezierY2);stream.writeBool(p.highPrecisionBezier);
            }
        }
    if(stream.getDataSize()==0)return {};
    std::uint64_t hash=1469598103934665603ull;
    const auto* bytes=static_cast<const unsigned char*>(stream.getData());
    for(std::size_t i=0;i<stream.getDataSize();++i){hash^=bytes[i];hash*=1099511628211ull;}
    return "|virtual-pitch="+juce::String::toHexString(static_cast<juce::int64>(hash)).toStdString();
}
}
