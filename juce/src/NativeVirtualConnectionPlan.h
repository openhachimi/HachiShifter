#pragma once
#include "NativeNoteTiming.h"
#include <array>
#include <memory>
#include <set>
#include <unordered_map>

namespace hachi
{
// Opt-in stage accounting for the piano-roll seam refresh. Static lifetime and a
// one-time environment read keep this out of the per-call cost; nothing is
// written unless HACHI_SEAM_TRACE names a file. Lives here because both the
// connection geometry and the shared-pitch projection are below the planner.
struct NativeVirtualPitchProfile
{
    bool enabled=false;
    int calls=0,decodedCalls=0,sharedCalls=0,automaticCalls=0,anchorSearches=0;
    double eligibilityMs=0,sharedLinesMs=0,anchorMs=0,hopMs=0,totalMs=0;
    double sharedProjectionMs=0,sharedBuildMs=0,sharedScanMs=0,sharedExpandMs=0;
};
inline NativeVirtualPitchProfile& nativeVirtualPitchProfile()
{
    static thread_local NativeVirtualPitchProfile profile=[]{
        NativeVirtualPitchProfile value;
        value.enabled=juce::SystemStats::getEnvironmentVariable("HACHI_SEAM_TRACE",{}).isNotEmpty();
        return value;
    }();
    return profile;
}
inline void resetNativeVirtualPitchProfile()
{
    auto& profile=nativeVirtualPitchProfile();
    profile.calls=profile.decodedCalls=profile.sharedCalls=profile.automaticCalls=profile.anchorSearches=0;
    profile.eligibilityMs=profile.sharedLinesMs=profile.anchorMs=profile.hopMs=profile.totalMs=0.;
    profile.sharedProjectionMs=profile.sharedBuildMs=profile.sharedScanMs=profile.sharedExpandMs=0.;
}
// Derived target geometry for an EXPLICIT ordered selection. This planner never
// rewrites source identity, C/P, source clocks, pitch voicing or clip envelopes.
// Automatic candidate discovery must supply the same exact identities and must
// not infer ordering from labels (a transition may have any alias).
struct NativeVirtualMember
{
    juce::String noteId,parentId,ownerId,audioId,regionId;
    juce::File source;
    double from=0,to=0,middle=0;
    bool transition=false;
    double sourceFromSeconds=0,sourceToSeconds=0; // exact physical source support, not target adjacency
    double spliceIn=0,spliceOut=0;
};
struct NativeVirtualHandover
{
    juce::String leftNoteId,rightNoteId;
    double from=0,to=0; // shared audible window, or a zero-width touching cut
    bool reverseTime=false; // spatial reversal does not reverse endpoint IDs
    // Derived only from the existing splice handles. No separate window is saved.
    double outgoingEnd=0,incomingStart=0,outDuration=0,inDuration=0;
    bool usesSplice()const{return outDuration>0&&inDuration>0;}
    double spliceProgress(double t)const{
        const auto a=std::clamp((outgoingEnd-t)/outDuration,0.,1.);
        const auto b=std::clamp((t-incomingStart)/inDuration,0.,1.);
        return a+b>0?b/(a+b):double(t>=outgoingEnd);
    }
};
struct NativeVirtualConnectionPlan
{
    std::vector<NativeVirtualMember> members;
    std::vector<NativeVirtualHandover> handovers;
    // Diagnostic only: per-handover extra hold (seconds) measured from the
    // incoming owner's rendered leading silence. Both sides of a handover read
    // the same shifted window, so the contribution law still sums to one.
    // Published as an immutable snapshot; null means "unshifted".
    mutable std::shared_ptr<const std::vector<double>> handoverHoldSeconds;
    // Diagnostic: extend the handover end so an outgoing owner's rendered
    // post-roll tail is faded out instead of being cut at its authored end.
    mutable std::shared_ptr<const std::vector<double>> handoverExtendSeconds;
    // Logical roles differ from physical slices when a bridge has two halves.
    // Ranges are inclusive physical indices, precomputed outside the callback.
    std::vector<NativeVirtualMember> contributionMembers;
    std::vector<std::pair<std::size_t,std::size_t>> contributionRanges;
    double splitMiddleTargetSeconds=0;
    // Two members may be direct or an explicitly selected ordinary/transition
    // half-route; three can span an identified bridge with an explicit source
    // middle. No alias/phoneme/midpoint inference is used.
    bool throughTransition=false;
    bool retainedTopology=false;
    juce::String geometryNotice;
};
enum class NativeVirtualResolveMode { newSelection, retainedConnection };
struct NativeVirtualEndpointIndex
{
    struct Endpoint { const ClipData* parent; const NoteData* note; };
    std::unordered_map<juce::String, Endpoint> endpoints;

    explicit NativeVirtualEndpointIndex(const TrackData& track)
    {
        for (const auto& parent : track.clips)
            for (const auto& note : parent.notes)
            {
                const auto [entry, inserted] = endpoints.try_emplace(note.id, Endpoint{&parent, &note});
                if (!inserted) entry->second.note = nullptr;
            }
    }
};
inline bool resolveNativeVirtualMember(const TrackData& track,const juce::String& id,NativeVirtualMember& output,juce::String& error,
    bool requireTransitionShape=true,const NativeVirtualEndpointIndex* index=nullptr)
{
    constexpr double epsilon=1.e-7;
    const auto fail=[&](const juce::String& text){error=text;return false;};
        const NoteData* note=nullptr;const ClipData* parent=nullptr;
        if (index != nullptr)
        {
            const auto entry = index->endpoints.find(id);
            if (entry != index->endpoints.end())
            {
                note = entry->second.note;
                parent = entry->second.parent;
                if (!note) return fail("Ambiguous virtual endpoint identity");
            }
        }
        else for(const auto& p:track.clips)for(const auto& n:p.notes)if(n.id==id)
        {if(note)return fail("Ambiguous virtual endpoint identity");note=&n;parent=&p;}
        if(!note)return fail("Missing virtual endpoint: "+id);
        const ClipData* owner=parent->parts.empty()?parent:nullptr;
        for(const auto& part:parent->parts)if(part.id==note->clipPartId)
        {if(owner)return fail("Ambiguous virtual source owner");owner=&part;}
        if(!owner||owner->sourceFile==juce::File{}||owner->sourceFile.hasFileExtension("ust;ustx;mid;midi;mpd;hjpx;hspx"))
            return fail("Virtual connection requires exact physical audio owners");
        const auto offset=parent->parts.empty()?0.:owner->startSeconds;
        const auto origin=parent->startSeconds+offset;
        const auto clock=nativeClipClock(*owner);
        if(clock.size()<2)return fail("Missing source clock for virtual endpoint");
        for(std::size_t i=0;i<clock.size();++i)
            if(!std::isfinite(clock[i].sourceSeconds)||!std::isfinite(clock[i].targetSeconds)
                ||(i&&(clock[i].sourceSeconds<=clock[i-1].sourceSeconds||clock[i].targetSeconds<=clock[i-1].targetSeconds)))
                return fail("Non-monotonic virtual endpoint source clock");
        const auto localStart = note->startSeconds - offset;
        double from=localStart,to=from+note->durationSeconds;
        if(note->nativeScoreMaterialAligned)
        {NativeScoreMaterialSupport support;if(!nativeScoreMaterialAudioSupportAt(*note,localStart,*owner,clock,support,error))return false;from=support.targetBegin;to=support.targetEnd;}
        if(!std::isfinite(from)||!std::isfinite(to)||to-from<.001
            ||from<clock.front().targetSeconds-epsilon||to>clock.back().targetSeconds+epsilon)
            return fail("Virtual endpoint lies outside its actual source support");
        NativeVirtualMember member{id,parent->id,owner->id,note->materialAudioId,note->materialRegionId,owner->sourceFile,
            origin+from,origin+to,0,note->pronunciationKind==PronunciationKind::transition};
        member.sourceFromSeconds=owner->sourceOffsetSeconds+nativeSourceTimeAt(clock,from);
        member.spliceIn=note->spliceFadeIn;member.spliceOut=note->spliceFadeOut;
        member.sourceToSeconds=owner->sourceOffsetSeconds+nativeSourceTimeAt(clock,to);
        if(member.transition&&requireTransitionShape)
        {
            if(!note->nativeTransition)return fail("Transition identity needs an explicit middle boundary; no midpoint guess");
            const auto first=owner->sourceOffsetSeconds+nativeSourceTimeAt(clock,from);
            const auto last=owner->sourceOffsetSeconds+nativeSourceTimeAt(clock,to);
            if(nativeAutomaticCOnlyMarker(note->nativeProvenance))
            {
                // Explicit new automatic playback receipt only. The registered
                // raw/material transition remains strictly interior; ONLY its
                // V prefix was cropped. No IO or midpoint guess on render paths.
                const auto middle=note->nativeTransition->boundarySourceSeconds;
                if(note->materialAudioId.isEmpty()||note->materialRegionId.isEmpty()
                    ||owner->materialSourceFingerprint.length()!=64||!owner->materialSourceFingerprint.containsOnly("0123456789abcdef")
                    ||!validateNativeTransitionShape(*note->nativeTransition,note->materialSourceStartSeconds,note->materialSourceEndSeconds,error)
                    ||std::abs(first-middle)>epsilon||std::abs(last-note->materialSourceEndSeconds)>epsilon
                    ||std::abs(note->nativeSourceStartSeconds-first)>epsilon||std::abs(note->nativeSourceEndSeconds-last)>epsilon||last-first<.001)
                    return fail("Invalid explicit automatic C-only playback/raw material witness");
            }
            else if(!validateNativeTransitionShape(*note->nativeTransition,first,last,error))return false;
            member.middle=origin+nativeTargetTimeAt(clock,note->nativeTransition->boundarySourceSeconds-owner->sourceOffsetSeconds);
        }
        output=std::move(member);return true;
    
}
inline bool nativeVirtualMembersSourceContinuous(const NativeVirtualMember& left,const NativeVirtualMember& right)
{
    return left.source==right.source&&left.sourceToSeconds>left.sourceFromSeconds&&right.sourceToSeconds>right.sourceFromSeconds
        &&std::abs(left.sourceToSeconds-right.sourceFromSeconds)<=1.e-6;
}
inline bool planNativeVirtualHandovers(const TrackData& track,const std::vector<juce::String>& orderedIds,NativeVirtualConnectionPlan& result,juce::String& error,const std::set<juce::String>* knownRouteMembers=nullptr)
{
    constexpr double epsilon=1.e-7;
    const auto fail=[&](const juce::String& text){error=text;return false;};
    if(std::none_of(result.members.begin(),result.members.end(),[](const auto& member){return !member.transition;}))
        return fail("Select at least one ordinary note together with the transition material");
    // A user may connect a->bridge first and extend bridge->c afterwards.
    // The partial route holds the ordinary endpoint's target through the
    // bridge; transition source pitch never becomes another musical target.
    result.throughTransition=std::any_of(result.members.begin(),result.members.end(),
        [](const auto& member){return member.transition;});
    // Source identity is not source continuity: a/c slices from the same WAV
    // may skip b, repeat a range, or reverse source order. Those are virtual
    // assembly too. Only a REAL adjoining source cut uses the partial authority.
    for(std::size_t i=1;i<result.members.size();++i)
        if(!result.retainedTopology&&nativeVirtualMembersSourceContinuous(result.members[i-1],result.members[i]))
            return fail("Physically continuous source slices use their existing source-continuity authority");
    const auto& left=result.members.front();const auto& right=result.members.back();
    if(right.from<=left.from+epsilon||right.to<=left.to+epsilon)
    {
        if(!result.retainedTopology)return fail("Reversed or nested endpoint order is ambiguous");
        result.geometryNotice="Moved endpoints retain their original virtual direction";
    }
    for(std::size_t i=1;i<result.members.size();++i)
    {
        const auto& a=result.members[i-1];const auto& b=result.members[i];
        const bool reversed=(b.from+b.to)<(a.from+a.to);
        double from=std::max(a.from,b.from),to=std::min(a.to,b.to);
        if(from>to+epsilon)
        {
            if(!result.retainedTopology)return fail("Virtual connection does not invent support across a gap");
            // No fabricated samples: both real source spans stay audible on
            // their own support and the reference connection crosses the gap.
            from=to=reversed?(b.to+a.from)*.5:(a.to+b.from)*.5;
            result.geometryNotice="Virtual connection retained across separated source support";
        }
        else if(result.throughTransition)
        {
            const auto cutFrom=a.transition?std::max(from,a.middle):from;
            const auto cutTo=b.transition?std::min(to,b.middle):to;
            if(cutFrom>cutTo+epsilon)
            {
                if(!result.retainedTopology)return fail("Transition side has no real overlap with its designated endpoint");
                result.geometryNotice="Moved transition keeps its designated neighbours; using their real overlap";
            }
            else{from=cutFrom;to=cutTo;}
        }
        result.handovers.push_back({a.noteId,b.noteId,from,std::max(from,to),result.retainedTopology&&reversed});
        // NOTE: no synthetic overlap is created here. A window wider than the
        // window BOTH members actually support would make the contribution law
        // output silence, which is audible as a sudden dropout. UTAU-like
        // overlap must be produced by extending real source support instead.
    }
    // An explicit group must not swallow another unselected voice. Only reject
    // when it crosses a handover, not when it is elsewhere on the same track.
    if(!result.retainedTopology)for(const auto& p:track.clips)for(const auto& n:p.notes)
    {
        if(std::find(orderedIds.begin(),orderedIds.end(),n.id)!=orderedIds.end()||(knownRouteMembers&&knownRouteMembers->count(n.id)))continue;
        const auto first=p.startSeconds+n.startSeconds,last=first+n.durationSeconds;
        for(const auto& h:result.handovers)
            if(first<h.to-epsilon&&last>h.from+epsilon)
                return fail("Another voice crosses the virtual handover; choose the intended voice explicitly");
    }
    return true;
}
inline bool planNativeVirtualConnection(const TrackData& track,
    const std::vector<juce::String>& orderedIds,NativeVirtualConnectionPlan& output,juce::String& error,
    NativeVirtualResolveMode mode=NativeVirtualResolveMode::newSelection,
    const std::set<juce::String>* knownRouteMembers=nullptr,
    const NativeVirtualEndpointIndex* endpointIndex=nullptr)
{
    error.clear();constexpr double epsilon=1.e-7;
    const auto fail=[&](const juce::String& text){error=text;return false;};
    if(!trackShowsAllNativeRegions(track)||!track.compose||track.accompaniment)
        return fail("Virtual connection requires one native note track");
    // A chain of any length: each consecutive pair is one cross-source hop.
    // An end may be an identified transition while the user builds a route
    // in two pairwise steps; at least one ordinary pitch reference is required.
    if(orderedIds.size()<2)
        return fail("Choose at least two endpoints, optionally with identified transitions between them");
    if(std::set<juce::String>(orderedIds.begin(),orderedIds.end()).size()!=orderedIds.size())return fail("Duplicate virtual endpoint identity");
    NativeVirtualConnectionPlan result;result.retainedTopology=mode==NativeVirtualResolveMode::retainedConnection;
    for(const auto& id:orderedIds)
    {NativeVirtualMember member;if(!resolveNativeVirtualMember(track,id,member,error,true,endpointIndex))return false;result.members.push_back(std::move(member));}
    if(!planNativeVirtualHandovers(track,orderedIds,result,error,knownRouteMembers))return false;
    output=std::move(result);return true;
}
// Gain ownership preflight shared by commits and playback. An owner may hold
// multiple consecutive syllables: group weights apply ONLY within the member's
// actual support. Simultaneous notes in that same rendered owner cannot be
// independently weighted, so ambiguous overlapping support is still refused.
inline bool nativeVirtualOwnersIndependentlyRenderable(const TrackData& track,
    const NativeVirtualConnectionPlan& plan,juce::String& error)
{
    for(const auto& member:plan.members)
    {
        const ClipData* parent=nullptr;
        for(const auto& clip:track.clips)if(clip.id==member.parentId)
        {if(parent){error="Ambiguous virtual parent identity";return false;}parent=&clip;}
        if(!parent){error="Missing virtual source parent";return false;}
        const ClipData* owner=parent->parts.empty()?parent:nullptr;
        for(const auto& part:parent->parts)if(part.id==member.ownerId)owner=&part;
        if(!owner){error="Missing virtual source owner";return false;}
        const auto offset=parent->parts.empty()?0.:owner->startSeconds;
        const auto clock=nativeClipClock(*owner);
        for(const auto& note:parent->notes)
        {
            if(note.id==member.noteId||(!parent->parts.empty()&&note.clipPartId!=member.ownerId))continue;
            const auto localStart = note.startSeconds - offset;
            double from=localStart,to=from+note.durationSeconds;
            if(note.nativeScoreMaterialAligned)
            {NativeScoreMaterialSupport support;if(!nativeScoreMaterialAudioSupportAt(note,localStart,*owner,clock,support,error))return false;from=support.targetBegin;to=support.targetEnd;}
            from+=parent->startSeconds+offset;to+=parent->startSeconds+offset;
            if(from<member.to-1.e-7&&to>member.from+1.e-7)
            {error="Virtual connection needs independent source support; another note overlaps inside the same rendered owner";return false;}
        }
    }
    return true;
}

// Planning/verification utility: a partition of contribution weights, separate
// from author envelopes. At most one route is active. Never emit a contributor
// outside its real source support, and never turn a silent gap into sound.
inline std::array<double,4> nativeVirtualContributions(const NativeVirtualConnectionPlan&,double);
// Scalar realtime authority: no allocation, no truncation, arbitrary chain
// length. The product partition extends the exact existing two/three-role law.
inline double nativeVirtualMemberContribution(const NativeVirtualConnectionPlan& plan,std::size_t member,double time)
{
    if(member>=plan.members.size()||!std::isfinite(time))return 0;
    const bool mapped=!plan.contributionRanges.empty();
    if(!mapped&&(!plan.contributionMembers.empty()||plan.members.size()<=3))
        return member<4?nativeVirtualContributions(plan,time)[member]:0.;
    const auto roleCount=mapped?plan.contributionMembers.size():plan.members.size();
    if(plan.handovers.size()+1!=roleCount||(mapped&&plan.contributionRanges.size()!=roleCount))return 0;
    double remainder=1,selected=0,sum=0;int active=0;bool present=false;
    // Diagnostic equal-power law (see below). Two independently decoded
    // recordings are uncorrelated, so an amplitude-linear crossfade loses about
    // 3 dB in the middle; sqrt weights keep the summed power constant.
    static const bool eqPower=[]{
        const auto text=juce::SystemStats::getEnvironmentVariable("HACHI_MLD5_TEST_EQPOWER",{});
        return text.trim()=="1";
    }();
    for(std::size_t i=0;i<roleCount;++i)
    {
        double value=remainder;
        if(i<plan.handovers.size())
        {
            const auto& h=plan.handovers[i];double u=0.;
            double hold=0.,extend=0.;
            if(plan.handoverHoldSeconds&&plan.handoverHoldSeconds->size()==plan.handovers.size())
                hold=(*plan.handoverHoldSeconds)[i];
            if(plan.handoverExtendSeconds&&plan.handoverExtendSeconds->size()==plan.handovers.size())
                extend=(*plan.handoverExtendSeconds)[i];
            if(h.to<=h.from&&extend<=0.)u=time<h.from+hold?0.:1.;
            else
            {
                auto from=h.from+hold;
                auto to=h.to+extend;
                // Optional cap on the crossfade length. Two independently decoded
                // owners summed over a long window fight over the period; a short
                // handover matches how UTAU splices phones, but on mottai it also
                // multiplies hard steps (measured: >=0.1 FS 16,397 -> 29,917 at
                // 2.5 ms) while period slips fall (3,793 -> 3,313). Keep it opt-in
                // until a listening comparison decides which trade the song wants.
                static const double capSeconds=[]{
                    const auto text=juce::SystemStats::getEnvironmentVariable(
                        "HACHI_MLD5_TEST_MAX_HANDOVER_MS",{});
                    const auto ms=text.getDoubleValue();
                    return std::isfinite(ms)&&ms>0.0?std::clamp(ms/1000.0,0.002,0.2):0.0;
                }();
                if(capSeconds>0.0&&to-from>capSeconds)from=to-capSeconds;
                const auto span=to-from;
                u=span<=1.e-9?(time<from?0.:1.):std::clamp((time-from)/span,0.,1.);
            }
            if(h.usesSplice())u=h.spliceProgress(time);
            else{if(h.reverseTime)u=1-u;u=u*u*(3-2*u);}
            if(eqPower){value*=std::sqrt(std::max(0.,1.-u));remainder*=std::sqrt(std::max(0.,u));}
            else{value*=1-u;remainder*=u;}
        }
        const auto range=mapped?plan.contributionRanges[i]:std::pair<std::size_t,std::size_t>{i,i};
        if(range.first>range.second||range.second>=plan.members.size())return 0;
        bool available=false;std::size_t chosen=range.first;
        // Incoming physical half wins in an overlap, at its actual source-cut
        // projection. A logical role never counts as two independent voices.
        // When the incoming owner starts with a silent stretch, its handover is
        // extended and the outgoing owner must stay available to cover it, so its
        // support end moves out by the same amount.
        for(std::size_t p=range.first;p<=range.second;++p)
        {
            auto supportEnd=plan.members[p].to;
            if(plan.handoverExtendSeconds&&plan.handoverExtendSeconds->size()==plan.handovers.size())
                for(std::size_t hi=0;hi<plan.handovers.size();++hi)
                    if(plan.handovers[hi].leftNoteId==plan.members[p].noteId)
                        supportEnd+=std::max(0.,(*plan.handoverExtendSeconds)[hi]);
            if(time>=plan.members[p].from&&time<supportEnd){available=true;chosen=p;}
        }
        if(available){++active;sum+=value;if(chosen==member){selected=value;present=true;}}
    }
    if(!present)return 0;
    if(eqPower)return selected;
    if(sum>1.e-12)return selected/sum;
    return plan.retainedTopology&&active>0?1./active:0.;
}
inline std::array<double,4> nativeVirtualContributions(const NativeVirtualConnectionPlan& plan,double time)
{
    std::array<double,4> weights{};
    if(!plan.contributionRanges.empty())
    {for(std::size_t i=0;i<weights.size()&&i<plan.members.size();++i)weights[i]=nativeVirtualMemberContribution(plan,i,time);return weights;}
    const bool split=!plan.contributionMembers.empty();
    const auto& members=split?plan.contributionMembers:plan.members;
    if(!std::isfinite(time)||members.size()<2||plan.handovers.size()+1!=members.size()
        ||(split&&plan.members.size()!=4))return weights;
    if(!split&&members.size()>3)
    {
        // Compatibility utility for old small-plan callers only; production
        // consumers use nativeVirtualMemberContribution and never truncate.
        for(std::size_t i=0;i<weights.size()&&i<members.size();++i)
            weights[i]=nativeVirtualMemberContribution(plan,i,time);
        return weights;
    }
    const auto progress=[&](const NativeVirtualHandover& h)
    {
        if(h.usesSplice())return h.spliceProgress(time);
        double u=h.to<=h.from?(time<h.from?0.:1.):std::clamp((time-h.from)/(h.to-h.from),0.,1.);
        if(h.reverseTime)u=1.-u;
        return u*u*(3.-2.*u);
    };
    const auto a=progress(plan.handovers[0]);
    static const bool eqPowerSmall=[]{
        const auto text=juce::SystemStats::getEnvironmentVariable("HACHI_MLD5_TEST_EQPOWER",{});
        return text.trim()=="1";
    }();
    if(eqPowerSmall&&members.size()==2){weights[0]=std::sqrt(std::max(0.,1.-a));weights[1]=std::sqrt(std::max(0.,a));}
    else weights[0]=1.-a;
    if(members.size()==2){if(!eqPowerSmall)weights[1]=a;}
    else{const auto b=progress(plan.handovers[1]);
        if(eqPowerSmall){const auto sa=std::sqrt(std::max(0.,a));weights[1]=sa*std::sqrt(std::max(0.,1.-b));weights[2]=sa*std::sqrt(std::max(0.,b));}
        else{weights[1]=a*(1.-b);weights[2]=a*b;}}
    for(std::size_t i=0;i<members.size();++i)if(time<members[i].from||time>=members[i].to)weights[i]=0;
    if(split)
    {
        const auto bridge=weights[1],right=weights[2];weights[1]=weights[2]=0;weights[3]=right;
        const bool front=time>=plan.members[1].from&&time<plan.members[1].to;
        const bool back=time>=plan.members[2].from&&time<plan.members[2].to;
        // Exact source cut: if moving produces an overlap, the incoming half's
        // actual source-cut projection wins, not a fabricated average seam.
        if(back)weights[2]=bridge;else if(front)weights[1]=bridge;
    }
    if(plan.retainedTopology)
    {
        // Partition only REAL available contributions, never normalize PCM.
        // A logical bridge's union may contain a gap after moving one half;
        // that absent half must not steal an ordinary endpoint's audible weight.
        const auto& physical=plan.members;double sum=0;int active=0;
        for(std::size_t i=0;i<physical.size();++i)
        {sum+=weights[i];if(time>=physical[i].from&&time<physical[i].to)++active;}
        if(sum>1.e-12)for(auto& value:weights)value/=sum;
        else if(active>0)
        {
            // Preserve one logical bridge role, not two independent voices,
            // even when both source-continuous halves were dragged to overlap.
            const bool both=split&&time>=physical[1].from&&time<physical[1].to&&time>=physical[2].from&&time<physical[2].to;
            if(both)--active;
            for(std::size_t i=0;i<physical.size();++i)
                if(!(both&&i==1)&&time>=physical[i].from&&time<physical[i].to)weights[i]=1./active;
        }
    }
    return weights;
}
// Read-only verification utility for tests/audits: a route must never fall
// silent inside its own audible span. This is exactly the failure mode of a
// contained transition that ends before the following ordinary note starts --
// the monotonic handover product cannot restore an ordinary weight, so the tail
// would drop out. Nothing here changes rendering.
inline bool nativeVirtualContributionsStayAudible(const NativeVirtualConnectionPlan& plan,
    double from,double to,int steps,juce::String& error,double minimumWeight=1.e-9)
{
    error.clear();
    if(!std::isfinite(from)||!std::isfinite(to)||to<=from||steps<1)
    {error="Invalid audibility verification range";return false;}
    // Member windows are half-open ([from,to)), so the route's own right edge is
    // legitimately silent by definition: sample [from,to) only.
    for(int i=0;i<steps;++i)
    {
        const auto time=from+(to-from)*double(i)/double(steps);
        double sum=0;
        for(std::size_t m=0;m<(plan.contributionMembers.empty()?plan.members.size():plan.contributionMembers.size());++m)
            sum+=nativeVirtualMemberContribution(plan,m,time);
        if(!std::isfinite(sum)||sum<minimumWeight)
        {error="Route falls silent at "+juce::String(time,9)+"s (weight="+juce::String(sum,12)+")";return false;}
    }
    return true;
}
}
