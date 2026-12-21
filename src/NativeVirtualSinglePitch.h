#pragma once
#include "NativeVirtualPitchPlan.h"
#include <set>
// Derived target data only: never a second stored source/curve or DSP backend.
namespace hachi
{
    // Sorted evaluation normally advances by zero or one knot. Preserve
    // upper_bound's last-equal rule; less common curves still use the codec.
    struct NativePitchCursor
    {
        const SharedPitchLine* source=nullptr;std::size_t piece=0,right=0;
        const PitchCurveEditPoint* data=nullptr;double last=-std::numeric_limits<double>::infinity();
        float value(const SharedPitchLine* line,const std::vector<PitchCurveEditPoint>& own,double t)
        {
            if(line&&line->pieces.empty())return 60.f;
            if(source!=line||t<last){piece=0;data=nullptr;source=line;}
            last=t;
            if(line)while(piece+1<line->pieces.size()&&line->pieces[piece+1].from<=t)++piece;
            const auto& points=line?static_cast<const std::vector<PitchCurveEditPoint>&>(line->pieces[piece].points):own;
            if(points.empty())return 60.f;
            if(data!=points.data())
            {
                data=points.data();right=std::upper_bound(points.begin(),points.end(),t,[](double time,const auto& p){return time<p.timeSeconds;})-points.begin();
            }
            else while(right<points.size()&&points[right].timeSeconds<=t)++right;
            if(right==0)return points.front().targetMidi;
            if(right==points.size())return points.back().targetMidi;
            const auto& a=points[right-1];const auto& b=points[right];
            if(t==a.timeSeconds)return a.targetMidi;
            const auto span=b.timeSeconds-a.timeSeconds;
            if(span<=1.e-9)return b.targetMidi;
            if(b.shape!=PitchCurveShape::linear)return evaluatePitchCurve(points,t);
            return a.targetMidi+(b.targetMidi-a.targetMidi)*static_cast<float>(juce::jlimit(0.,1.,(t-a.timeSeconds)/span));
        }
    };
inline std::vector<ResolvedConnectionPitchCurve> nativeVirtualContinuityCurves(const TrackData& track,
    const juce::String& groupId,const NativeVirtualConnectionPlan& plan,const SharedPitchLines& lines,
    const juce::String& replacedNoteId={},const std::vector<PitchCurveEditPoint>* replacedPoints=nullptr,
    const NativeVirtualEndpointIndex* endpoints=nullptr,const juce::Range<double>* paintRange=nullptr)
{
    struct Source {const NoteData* note=nullptr;const SharedPitchLineMember* shared=nullptr;double origin=0,from=0,to=0;std::vector<PitchCurveEditPoint> own;};
    const auto count=plan.members.size();if(count<2)return {};
    std::vector<Source> sources(count);double from=std::numeric_limits<double>::infinity(),to=-from;
    for(std::size_t i=0;i<count;++i)
    {
        auto& s=sources[i];const auto& member=plan.members[i];
        if(endpoints)
        {
            const auto found=endpoints->endpoints.find(member.noteId);
            if(found!=endpoints->endpoints.end()&&found->second.note)
            {s.note=found->second.note;s.origin=found->second.parent->startSeconds+s.note->startSeconds;}
        }
        else for(const auto& parent:track.clips)for(const auto& note:parent.notes)if(note.id==member.noteId)
        {s.note=&note;s.origin=parent.startSeconds+note.startSeconds;}
        if(!s.note)return {};
        // Immutable input for this calculation: resolve once, not in every
        // ownership/window query for every 1ms sample of a long connection.
        s.shared=lines.memberFor(s.note->id);
        s.from=std::min(member.from,s.origin);s.to=std::max(member.to,s.origin+s.note->durationSeconds);
        s.own=replacedPoints&&s.note->id==replacedNoteId&&!replacedPoints->empty()?*replacedPoints:ownPitchPoints(*s.note);for(auto& point:s.own)point.timeSeconds+=s.origin;
        from=std::min(from,s.from);to=std::max(to,s.to);
    }
    if(!std::isfinite(from)||!std::isfinite(to)||to<=from)return {};
    std::vector<bool> transition(count);for(std::size_t i=0;i<count;++i)transition[i]=plan.members[i].transition;
    for(std::size_t role=0;role<plan.contributionRanges.size()&&role<plan.contributionMembers.size();++role)
        if(plan.contributionMembers[role].transition)for(std::size_t i=plan.contributionRanges[role].first;i<=plan.contributionRanges[role].second&&i<count;++i)transition[i]=true;
    const auto eligible=[&](std::size_t i){return !sources[i].note->nativeUnpitched&&!sources[i].own.empty()&&!transition[i];};
    std::vector<NativePitchCursor> cursors(count);
    const auto baseAt=[&](std::size_t i,double t)
    {const auto& s=sources[i];return cursors[i].value(s.shared?s.shared->line.get():nullptr,s.own,t);};
    const auto vibrato=[&](std::size_t i,double t){return float(vibratoCentsAt(*sources[i].note,juce::jlimit(0.,sources[i].note->durationSeconds,t-sources[i].origin))/100.);};
    ResolvedConnectionPitchCurve curve;curve.connectionId=groupId+"/single-target";curve.active=true;curve.virtualSinglePitch=true;
    for(const auto& member:plan.members)curve.affectedNoteIds.push_back(member.noteId);
    curve.leftNoteId=curve.affectedNoteIds.front();curve.rightNoteId=curve.affectedNoteIds.back();
    curve.fromSeconds=from;curve.toSeconds=to;curve.anchorSeconds=to;
    // Samples are the final request target, including ONE owner's vibrato. The
    // authoritative group/hop curves take precedence; typed bridges never add
    // their unrelated source pitch as a third musical line.
    // Prepared-render work, never the audio callback. Preserve the existing
    // <=1ms sampling PLUS every actual target corner and ownership boundary.
    // A uniform grid alone may miss .8 in [.4,1.2000000000000002] (ceil=801),
    // interpolating a real score step or a source UV corner into a new ramp.
    constexpr std::size_t maximumPoints=200001;
    const auto rejected=[&](const juce::String& issue)
    {curve.active=false;curve.issue=issue;curve.points.clear();return std::vector<ResolvedConnectionPitchCurve>{std::move(curve)};};
    // Keep the exact sample times, including the neighbours of each corner.
    // Batch their deduplication to avoid one tree allocation per sample.
    std::vector<double> sampleTimes;
    const auto compactTimes = [&]
    {
        std::sort(sampleTimes.begin(), sampleTimes.end());
        sampleTimes.erase(std::unique(sampleTimes.begin(), sampleTimes.end()), sampleTimes.end());
        return sampleTimes.size() <= maximumPoints;
    };
    const auto addTime=[&](double t)
    {
        if(!std::isfinite(t))return false;
        if(t<from||t>to)return true;
        sampleTimes.push_back(t);
        return sampleTimes.size() < 2 * maximumPoints || compactTimes();
    };
    std::vector<double> corners;
    const auto addCorner=[&](double t)
    {
        if(!std::isfinite(t))return false;
        if(t<from||t>to)return true;
        corners.push_back(t);
        if(corners.size()>=maximumPoints*2)
        {
            std::sort(corners.begin(),corners.end());corners.erase(std::unique(corners.begin(),corners.end()),corners.end());
            if(corners.size()>maximumPoints)return false;
        }
        return true;
    };
    const auto steps=int(std::clamp(std::ceil((to-from)/.001-1.e-9),1.,200000.));
    for(int step=0;step<=steps;++step)if(!addTime(from+(to-from)*step/steps))
        return rejected("Virtual single-target sampling point budget exceeded");
    std::set<const SharedPitchLine*> visitedLines;std::size_t inspectedPoints=0;
    // Overlays on different members can reuse the same immutable base. Its
    // active ranges overlap; count each inspection for the original budget,
    // but emit the corner and its ULP neighbours just once per knot.
    std::unordered_map<const PitchCurveEditPoint*,std::vector<unsigned char>> emitted;
    constexpr std::size_t maximumInspectedPoints=maximumPoints*16;
    for(const auto& s:sources)
    {
        if(!addCorner(s.origin)||!addCorner(s.origin+s.note->durationSeconds)||!addCorner(s.from)||!addCorner(s.to))
            return rejected("Invalid or oversized virtual single-target boundaries");
        double previous=-std::numeric_limits<double>::infinity();
        for(const auto& point:s.own)
        {
            if(++inspectedPoints>maximumInspectedPoints||!std::isfinite(point.timeSeconds)||!std::isfinite(point.targetMidi)||point.timeSeconds<previous||!addCorner(point.timeSeconds))
                return rejected("Invalid or oversized virtual single-target source target corners");
            previous=point.timeSeconds;
        }
        if(const auto* member=s.shared;member&&member->line&&visitedLines.insert(member->line.get()).second)
        {
            // The same active-piece domains as SharedPitchLine::cornersBetween,
            // collected incrementally so an oversized line cannot allocate an
            // unbounded intermediate corner vector before the budget check.
            const auto& pieces=member->line->pieces;
            for(std::size_t pi=0;pi<pieces.size();++pi)
            {
                if(!std::isfinite(pieces[pi].from)&&!(pi==0&&pieces[pi].from==-std::numeric_limits<double>::infinity()))
                    return rejected("Nonfinite virtual single-target piece boundary");
                const auto start=pi==0?-std::numeric_limits<double>::infinity():pieces[pi].from;
                const auto end=pi+1<pieces.size()?pieces[pi+1].from:std::numeric_limits<double>::infinity();
                if(pi&&(!std::isfinite(start)||start>end||!addCorner(start)))
                    return rejected("Invalid or oversized virtual single-target piece boundaries");
                // A shared line may carry the whole track for each member.
                // In assembly mode only active pieces can supply group corners;
                // do not spend the bounded inspection count on other phrases.
                if(track.renderOrder==RenderOrder::stretchSpliceThenPitch&&(end<from||start>to))continue;
                previous=-std::numeric_limits<double>::infinity();
                const auto& knots=pieces[pi].points;
                auto begin=knots.begin(),finish=knots.end();
                if(track.renderOrder==RenderOrder::stretchSpliceThenPitch)
                {
                    if(std::max(from,start)>=std::min(to,end))continue;
                    // An overlay may restore the same dense base after each
                    // hop. Locate its active slice on the shared line's sorted
                    // time grid rather than rescanning every restored copy.
                    begin=std::upper_bound(begin,finish,std::max(from,start),[](double t,const auto& p){return t<p.timeSeconds;});
                    finish=std::lower_bound(begin,finish,std::min(to,end),[](const auto& p,double t){return p.timeSeconds<t;});
                }
                std::vector<unsigned char>* seen=nullptr;
                if(knots.size()>64&&begin!=finish)
                {
                    auto& flags=emitted[&knots.front()];
                    if(flags.empty())flags.resize(knots.size());
                    seen=&flags;
                }
                for(auto it=begin;it!=finish;++it)
                {
                    const auto& point=*it;
                    if(++inspectedPoints>maximumInspectedPoints)return rejected("Virtual target inspection budget exceeded");
                    if(!std::isfinite(point.timeSeconds)||!std::isfinite(point.targetMidi)||point.timeSeconds<previous)
                        return rejected("Invalid virtual single-target resolved corners: delta="+juce::String(point.timeSeconds-previous,17));
                    previous=point.timeSeconds;
                    if(point.timeSeconds>std::max(from,start)&&point.timeSeconds<std::min(to,end))
                    {
                        if(seen&&std::exchange((*seen)[std::size_t(it-knots.begin())],1))continue;
                        if(!addCorner(point.timeSeconds))return rejected("Virtual single-target resolved-corner budget exceeded");
                    }
                }
            }
            for(const auto& window:member->connectionPitchWindows)
                if(!addCorner(window.getStart())||!addCorner(window.getEnd()))return rejected("Virtual single-target window budget exceeded");
        }
    }
    for(const auto& handover:plan.handovers)if(!addCorner(handover.from)||!addCorner(handover.to))
        return rejected("Invalid or oversized virtual single-target handovers");
    // Only sort distinct corner centres, then merge their ordered ULP triples
    // with the uniform grid. Adjacent doubles may overlap; emit each once.
    std::sort(corners.begin(),corners.end());
    std::vector<double> merged;merged.reserve(std::min(maximumPoints,sampleTimes.size()+3*corners.size()));
    auto grid=sampleTimes.begin();
    const auto emit=[&](double time){if(merged.empty()||time>merged.back())merged.push_back(time);};
    double previousCorner=-std::numeric_limits<double>::infinity();
    for(const auto t:corners)
    {
        if(t==previousCorner)continue;previousCorner=t;
        while(grid!=sampleTimes.end()&&*grid<t)emit(*grid++);
        emit(std::max(from,std::nextafter(t,-std::numeric_limits<double>::infinity())));
        emit(t);emit(std::min(to,std::nextafter(t,std::numeric_limits<double>::infinity())));
        if(merged.size()>maximumPoints)return rejected("Virtual single-target sampling point budget exceeded");
    }
    while(grid!=sampleTimes.end())emit(*grid++);
    if(merged.size()>maximumPoints)return rejected("Virtual single-target sampling point budget exceeded");
    sampleTimes.swap(merged);
    // The complete sample grid and point budget are still authoritative. For
    // a paint-only read, evaluate just the full spans of members visible in
    // this strip. Include score bodies (the limiter samples the entire note),
    // source support, and both adjacent linear interpolation guards. The
    // ownership window stays [from,to], never the clipped sample extent.
    if(paintRange&&sampleTimes.size()>128)
    {
        auto lo=paintRange->getStart(),hi=paintRange->getEnd();
        for(const auto& s:sources)if(s.from<=paintRange->getEnd()&&s.to>=paintRange->getStart())
        {lo=std::min(lo,s.from);hi=std::max(hi,s.to);}
        auto begin=std::lower_bound(sampleTimes.begin(),sampleTimes.end(),lo);
        auto end=std::upper_bound(begin,sampleTimes.end(),hi);
        if(begin!=sampleTimes.begin())--begin;
        if(end!=sampleTimes.end())++end;
        if(end-begin>=2){sampleTimes.erase(end,sampleTimes.end());sampleTimes.erase(sampleTimes.begin(),begin);}
    }
    curve.points.reserve(sampleTimes.size());
    std::vector<std::size_t> nominal;
    bool orderedDisjoint=true;
    double previousEnd=-std::numeric_limits<double>::infinity();
    for(std::size_t i=0;i<count;++i)if(eligible(i))
    {
        const auto end=sources[i].origin+sources[i].note->durationSeconds;
        orderedDisjoint &= sources[i].origin>=previousEnd && end>=sources[i].origin;
        previousEnd=end;nominal.push_back(i);
    }
    // Keep source order: the first active explicit window has precedence.
    std::vector<const SharedPitchLineMember*> overrides;
    for(std::size_t i=0;i<count;++i)
        if(const auto* member=sources[i].shared;!transition[i]&&member&&member->line&&!member->connectionPitchWindows.empty())
            overrides.push_back(member);
    struct OverrideWindow { double from,to; const SharedPitchLineMember* member; };
    std::vector<OverrideWindow> windows;
    for(const auto* member:overrides)
        for(const auto& window:member->connectionPitchWindows)
            if(window.getStart()<window.getEnd())
                windows.push_back({window.getStart(),window.getEnd(),member});
    std::stable_sort(windows.begin(),windows.end(),[](const auto& a,const auto& b){return a.from<b.from;});
    // Identical intervals always go to the earliest source in the original
    // traversal. For partially overlapping intervals retain that traversal.
    windows.erase(std::unique(windows.begin(),windows.end(),[](const auto& a,const auto& b)
        {return a.from==b.from&&a.to==b.to;}),windows.end());
    const bool disjointWindows=std::adjacent_find(windows.begin(),windows.end(),[](const auto& a,const auto& b)
        {return a.to>b.from;})==windows.end();
    std::size_t nominalCursor=0,windowCursor=0;
    NativePitchCursor overrideCursor;
    std::vector<PitchCurveEditPoint> bridge;
    std::optional<std::pair<std::size_t,std::size_t>> bridgeOwners;
    for(const auto t:sampleTimes)
    {
        std::optional<std::size_t> owner;double best=-1.;
        // Physical contribution selects audio, not the musical target owner.
        // A next CV's preutterance can outweigh the current vowel well before
        // its score start. Keep the ordinary nominal body authoritative there;
        // otherwise that next member's held edge erases real Mod100 source
        // detail even when no optional glide was generated. Half-open score
        // ownership hands the exact seam to the right note. Explicit local
        // pitch windows still override this baseline below.
        // Most samples lie in exactly one ordinary score body. Contribution
        // weights only affect the winner when two eligible owners compete.
        const auto weigh = [&](std::size_t i)
        {
            if (!owner) { owner = i; return; }
            if (best < 0.) best = nativeVirtualMemberContribution(plan, *owner, t);
            const auto weight = nativeVirtualMemberContribution(plan, i, t);
            if (weight > best + 1.e-12) { best = weight; owner = i; }
        };
        if(orderedDisjoint)
        {
            while(nominalCursor<nominal.size())
            {
                const auto i=nominal[nominalCursor];
                if(t<sources[i].origin)break;
                if(t<sources[i].origin+sources[i].note->durationSeconds){owner=i;break;}
                ++nominalCursor;
            }
        }
        else for(const auto i:nominal)if(t>=sources[i].origin
            &&t<sources[i].origin+sources[i].note->durationSeconds) weigh(i);
        if(!owner)for(std::size_t i=0;i<count;++i)if(eligible(i)&&t>=sources[i].from-1.e-9&&t<=sources[i].to+1.e-9) weigh(i);
        float pitch=0,modulation=0;
        if(owner){pitch=baseAt(*owner,t);modulation=vibrato(*owner,t);}
        else
        {
            // Reference through a typed/UV bridge or an empty interval: source
            // UV stays UV in applyNativeSharedPitch; this cannot generate sound.
            std::optional<std::size_t> left,right;
            for(std::size_t i=0;i<count;++i)if(eligible(i))
            {
                if(sources[i].to<=t&&(!left||sources[i].to>sources[*left].to))left=i;
                if(sources[i].from>=t&&(!right||sources[i].from<sources[*right].from))right=i;
            }
            if(left&&right)
            {
                const auto a=sources[*left].to,b=sources[*right].from;
                // The transition is treated as ABSENT for pitch: the line here is
                // exactly what these two ordinary notes would produce if they were
                // connected directly. A natural (monotone cubic) segment is that
                // glide; a straight line was a different, harsher shape.
                const auto pair=std::pair{*left,*right};
                if(!bridgeOwners||*bridgeOwners!=pair)
                {
                    bridgeOwners=pair;
                    bridge={{a,baseAt(*left,a),PitchCurveShape::natural},{b,baseAt(*right,b),PitchCurveShape::natural}};
                }
                pitch=evaluatePitchCurve(bridge,t);
                modulation=std::lerp(vibrato(*left,a),vibrato(*right,b),float(b>a?std::clamp((t-a)/(b-a),0.,1.):0.));
            }
            else if(left){pitch=baseAt(*left,t);modulation=vibrato(*left,t);}
            else if(right){pitch=baseAt(*right,t);modulation=vibrato(*right,t);}
            else return {}; // all members unvoiced: no invented pitch evidence
        }
        // Match SharedPitchLine's piece ownership: at the exact right endpoint
        // it has already restored the base. The former inclusive +epsilon test
        // could borrow the LEFT restored line and inject an endpoint spike.
        // A typed transition never overrides the two ordinary notes' glide: it is
        // present as AUDIO only, so its own measured source curve must not become
        // a third musical line here.
        if(disjointWindows)
        {
            while(windowCursor<windows.size()&&t>=windows[windowCursor].to)++windowCursor;
            if(windowCursor<windows.size()&&t>=windows[windowCursor].from)
                pitch=overrideCursor.value(windows[windowCursor].member->line.get(),bridge,t);
        }
        else for(const auto* member:overrides)
        {
            if(std::any_of(member->connectionPitchWindows.begin(),member->connectionPitchWindows.end(),[&](const auto& w){return t>=w.getStart()&&t<w.getEnd();}))
            {pitch=overrideCursor.value(member->line.get(),bridge,t);break;}
        }
        if(!std::isfinite(pitch)||!std::isfinite(modulation))return rejected("Nonfinite virtual single-target evaluation");
        curve.points.push_back({t,juce::jlimit(0.f,127.f,pitch+modulation),PitchCurveShape::linear});
    }
    std::vector<ResolvedConnectionPitchCurve> result;
    result.push_back(std::move(curve));
    return result;
}
// Pointer identity and non-overlapping draw spans: each connected target is
// rendered once, not a stack of per-member paths at the same screen pixels.
inline void bindNativeVirtualSinglePitch(SharedPitchLines& lines,const TrackData& track,const juce::String& groupId,
    const NativeVirtualConnectionPlan& plan,const NativeVirtualEndpointIndex* endpoints=nullptr)
{
    juce::ignoreUnused(groupId);if(plan.members.empty())return;
    const SharedPitchLineMember* first=nullptr;
    for(const auto& member:plan.members)if(const auto* entry=lines.memberFor(member.noteId);entry&&entry->virtualSinglePitch){first=entry;break;}
    if(!first||!first->line)return;
    struct Draw {juce::String id;double from,to;};std::vector<Draw> temporal;
    std::map<juce::String, std::size_t> memberIndex;
    for (const auto& member : plan.members)
    {
        memberIndex.emplace(member.noteId, temporal.size());
        temporal.push_back({member.noteId, member.from, member.to});
    }
    const auto extend=[](Draw& span,const ClipData& clip,const NoteData& note)
    {
        const auto start=clip.startSeconds+note.startSeconds;
        span.from=std::min(span.from,start);
        span.to=std::max(span.to,start+note.durationSeconds);
    };
    if(endpoints)
    {
        for(auto& span:temporal)
            if(const auto found=endpoints->endpoints.find(span.id);found!=endpoints->endpoints.end()&&found->second.note)
                extend(span,*found->second.parent,*found->second.note);
    }
    else for(const auto& clip:track.clips)for(const auto& note:clip.notes)
        if(const auto index=memberIndex.find(note.id);index!=memberIndex.end())extend(temporal[index->second],clip,note);
    const auto end = std::max_element(temporal.begin(), temporal.end(),
        [](const auto& a, const auto& b) { return a.to < b.to; })->to;
    auto common = std::make_shared<SharedPitchLine>();
    for (const auto& piece : first->line->pieces)
        if (piece.from < end - 1.e-9) common->pieces.push_back(piece);
    std::stable_sort(temporal.begin(),temporal.end(),[](const auto& a,const auto& b){return a.from<b.from;});
    double drawnTo=-std::numeric_limits<double>::infinity();
    for(std::size_t i=0;i<temporal.size();++i)
    {
        auto& member=lines.byNote[temporal[i].id];member.line=common;member.virtualSinglePitch=true;
        member.splitPitchWindows.clear();
        if(!plan.contributionMembers.empty())for(const auto& role:plan.contributionMembers)
            if(role.transition&&role.from<=temporal[i].to&&role.to>=temporal[i].from)
                member.splitPitchWindows.emplace_back(role.from,role.to);
        member.nativeSharedCurve=true;member.renderSharedCurve=true;member.connectionPitchOnly=false;
        member.drawFrom=std::max(temporal[i].from,drawnTo);
        member.drawTo=i+1<temporal.size()?std::max(member.drawFrom,std::min(temporal[i].to,temporal[i+1].from)):std::max(member.drawFrom,temporal[i].to);
        drawnTo=member.drawTo;
    }
}
}
