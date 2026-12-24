#pragma once
#include "NativeVirtualPitchPlan.h"
#include "NativeVirtualGroupPlan.h"
#include "NativeVirtualSinglePitch.h"
#include <atomic>
#include <cstdio>
#include <map>
#include <thread>

namespace hachi
{
struct NativeVirtualRenderGroup
{
    juce::String id,trackId;
    NativeVirtualConnectionPlan plan;
    NativeVirtualPitchPlan pitch;
};
inline std::vector<ResolvedConnectionPitchCurve> nativeVirtualResolvedPitchCurves(
    const std::vector<NativeVirtualRenderGroup>& groups,const juce::String& trackId)
{
    std::vector<ResolvedConnectionPitchCurve> curves;
    for(const auto& group:groups)if(group.trackId==trackId&&group.pitch.active)
    {
        if(group.pitch.segments.empty()||group.pitch.includeBaseCurve)curves.push_back(resolvedNativeVirtualPitch(group.pitch));
        for(const auto& segment:group.pitch.segments)if(segment.active)curves.push_back(resolvedNativeVirtualPitch(segment));
    }
    return curves;
}
struct NativeVirtualOverlayTiming
{
    std::array<double,6> milliseconds{};
    std::size_t maximumGroupMembers=0,continuityPoints=0;
};
// Editor/display entry: the SAME overlays as rendering (all active group
// curves, then the continuity line), so the roll draws exactly one line.
inline SharedPitchLines overlayNativeVirtualSingleLine(const TrackData& track,SharedPitchLines lines,
    const std::vector<NativeVirtualGroup>& groups,const juce::String& replacedNoteId={},
    const std::vector<PitchCurveEditPoint>* replacedPoints=nullptr,NativeVirtualOverlayTiming* timing=nullptr,
    const juce::Range<double>* paintRange=nullptr)
{
    auto previous=timing?juce::Time::getMillisecondCounterHiRes():0.;
    const auto mark=[&](int stage){if(timing){const auto now=juce::Time::getMillisecondCounterHiRes();timing->milliseconds[std::size_t(stage)]+=now-previous;previous=now;}};
    if (std::none_of(groups.begin(), groups.end(), [&](const auto& group) { return group.enabled && group.trackId == track.id; }))
        return lines;
    const NativeVirtualEndpointIndex endpoints(track);
    overlayNativeVirtualSharedPitchLines(lines,track,groups,replacedNoteId,replacedPoints);mark(0);
    std::vector<std::pair<const NativeVirtualGroup*, NativeVirtualConnectionPlan>> resolvedGroups;
    resolvedGroups.reserve(groups.size());
    for (const auto& group : groups)
    {
        if (!group.enabled || group.trackId != track.id) continue;
        NativeVirtualConnectionPlan geometry;
        juce::String issue;
        if (resolveNativeVirtualGroup(track, group, geometry, issue, NativeVirtualResolveMode::retainedConnection, nullptr, &endpoints))
            resolvedGroups.emplace_back(&group, std::move(geometry));
    }
    std::vector<ResolvedConnectionPitchCurve> graphCurves;
    for (const auto& [group, geometry] : resolvedGroups)
    {
        if (group->sharedPitch && group->pitchCurve.empty() && group->hopPitchCurves.empty()) continue;
        const auto pitch = planNativeVirtualPitch(track,*group,geometry,-std::numeric_limits<double>::infinity(),std::numeric_limits<double>::infinity(),false,nullptr,1.,nullptr,&endpoints,true);
        if (!pitch.active) continue;
        // A shared base already incorporates the live replacement above.
        if ((pitch.segments.empty() || pitch.includeBaseCurve) && (!group->sharedPitch || !group->pitchCurve.empty()))
            graphCurves.push_back(resolvedNativeVirtualPitch(pitch));
        for (const auto& segment : pitch.segments)
            if (segment.active) graphCurves.push_back(resolvedNativeVirtualPitch(segment));
    }
    mark(1);
    lines=overlayResolvedConnectionPitchCurves(track,std::move(lines),std::move(graphCurves));mark(2);
    std::vector<ResolvedConnectionPitchCurve> continuity;
    for (const auto& [group, geometry] : resolvedGroups)
    {
        auto curves=nativeVirtualContinuityCurves(track,group->id,geometry,lines,replacedNoteId,replacedPoints,&endpoints,paintRange);
        if(timing){timing->maximumGroupMembers=std::max(timing->maximumGroupMembers,geometry.members.size());for(const auto& c:curves)timing->continuityPoints+=c.points.size();}
        continuity.insert(continuity.end(),std::make_move_iterator(curves.begin()),std::make_move_iterator(curves.end()));
    }
    mark(3);
    if(!continuity.empty())lines=overlayResolvedConnectionPitchCurves(track,std::move(lines),std::move(continuity));mark(4);
    for (const auto& [group, geometry] : resolvedGroups)
        bindNativeVirtualSinglePitch(lines, track, group->id, geometry, &endpoints);
    mark(5);
    return lines;
}
// Opt-in render-only projection. Original sources, explicit author fades,
// note gains/envelopes and graph data stay intact in the ProjectModel. Active
// group internal legacy joins are temporarily suppressed so the group route
// cannot also render the old direct path. Disabled/absent groups do nothing.
// HACHI_PLAN_TRACE=1 attributes this projection: geometry resolve, per-member
// media stat, pitch planning, the whole-project copy and the member rewrite.
inline bool nativeVirtualPlanTraceEnabled()
{
    static const bool enabled=juce::SystemStats::getEnvironmentVariable("HACHI_PLAN_TRACE",{}).trim()=="1";
    return enabled;
}
inline double nativeVirtualPlanTraceNow()
{
    return juce::Time::getMillisecondCounterHiRes();
}
// Per-group projection workers. HACHI_PLAN_PARALLEL=0 restores the historical
// one-thread loop exactly; HACHI_PLAN_PARALLEL_WORKERS overrides the count for
// measurement. The group jobs only read `input`, so the count never changes a
// result, only how long the projection takes.
inline bool nativeVirtualPlanParallelEnabled()
{
    static const bool enabled=juce::SystemStats::getEnvironmentVariable("HACHI_PLAN_PARALLEL",{}).trim()!="0";
    return enabled;
}
inline int nativeVirtualPlanWorkers()
{
    static const int workers=[]{
        const auto requested=juce::SystemStats::getEnvironmentVariable("HACHI_PLAN_PARALLEL_WORKERS",{}).trim();
        if(requested.isNotEmpty())
        {
            const auto value=requested.getIntValue();
            if(value>0)return juce::jlimit(1,32,value);
        }
        if(!nativeVirtualPlanParallelEnabled())return 1;
        return juce::jlimit(1,8,juce::SystemStats::getNumCpus()-1);
    }();
    return workers;
}
template <typename Fn>
inline void nativeVirtualPlanParallelFor(std::size_t count,int workers,Fn&& fn)
{
    if(workers<=1||count<2){for(std::size_t i=0;i<count;++i)fn(i);return;}
    std::atomic<std::size_t> next{0};
    const auto worker=[&]{for(;;){const auto i=next.fetch_add(1);if(i>=count)return;fn(i);}};
    const auto threads=std::min<std::size_t>(static_cast<std::size_t>(workers),count);
    std::vector<std::thread> pool;
    pool.reserve(threads>0?threads-1:0);
    for(std::size_t i=1;i<threads;++i)pool.emplace_back(worker);
    worker();
    for(auto& thread:pool)thread.join();
}
inline bool prepareNativeVirtualRender(const ProjectData& input,ProjectData& output,
    std::vector<NativeVirtualRenderGroup>& groups,juce::String& error,
    juce::StringArray* unavailableGroups=nullptr)
{
    const auto planTrace=nativeVirtualPlanTraceEnabled();
    const auto totalBegin=planTrace?nativeVirtualPlanTraceNow():0.;
    double geometryMs=0.,renderableMs=0.,pitchMs=0.,lookupMs=0.,connectionsMs=0.,copyMs=0.,projectMs=0.;
    long long mediaStats=0,members=0;
    const auto pitchProfileBegin=planTrace?nativeVirtualPitchProfile():NativeVirtualPitchProfile{};
    std::vector<std::pair<double,juce::String>> slowGroups;
    error.clear();std::vector<NativeVirtualRenderGroup> proposed;
    std::map<juce::String,std::size_t> memberGroup;
    // Per-group geometry + pitch planning is a pure read of `input`: the resolve
    // proof, the independent-renderability proof and the pitch plan of one group
    // never observe another group. It used to run on one thread, and the pitch
    // plan alone was 690-930 ms of a 1.0 s projection on a 77-group track. The
    // jobs are therefore planned on fixed workers and then admitted strictly in
    // author order below, so overlap/member/notice/error semantics stay identical
    // (the only difference is that a rejected group may finish planning a pitch
    // nobody uses; nothing is published for it).
    struct GroupJob
    {
        const NativeVirtualGroup* group=nullptr;
        NativeVirtualRenderGroup resolved;
        juce::String error;
        bool valid=false;
        double lookupMs=0.,geometryMs=0.,renderableMs=0.,pitchMs=0.;
        long long memberCount=0;
    };
    std::vector<GroupJob> jobs;
    for(const auto& group:input.nativeVirtualGroups)if(group.enabled)
    {
        GroupJob job;job.group=&group;
        job.resolved.id=group.id;job.resolved.trackId=group.trackId;
        jobs.push_back(std::move(job));
    }
    const auto runGroupJob=[&](std::size_t index)
    {
        auto& job=jobs[index];
        const auto& group=*job.group;
        const auto lookupBegin=planTrace?nativeVirtualPlanTraceNow():0.;
        const TrackData* track=nullptr;
        for(const auto& t:input.tracks)if(t.id==group.trackId){if(track){job.error="Ambiguous virtual track identity";return;}track=&t;}
        if(!track){job.error="Virtual group track disappeared: "+group.id;return;}
        if(planTrace)job.lookupMs=nativeVirtualPlanTraceNow()-lookupBegin;
        const auto geometryBegin=planTrace?nativeVirtualPlanTraceNow():0.;
        const auto geometryOk=resolveNativeVirtualGroup(*track,group,job.resolved.plan,job.error);
        if(planTrace)job.geometryMs=nativeVirtualPlanTraceNow()-geometryBegin;
        if(!geometryOk)return;
        const auto renderableBegin=planTrace?nativeVirtualPlanTraceNow():0.;
        const auto renderableOk=nativeVirtualOwnersIndependentlyRenderable(*track,job.resolved.plan,job.error);
        if(planTrace)job.renderableMs=nativeVirtualPlanTraceNow()-renderableBegin;
        if(!renderableOk)return;
        job.memberCount=static_cast<long long>(job.resolved.plan.members.size());
        const auto pitchBegin=planTrace?nativeVirtualPlanTraceNow():0.;
        job.resolved.pitch=planNativeVirtualPitch(*track,group,job.resolved.plan);
        if(planTrace)job.pitchMs=nativeVirtualPlanTraceNow()-pitchBegin;
        job.valid=true;
    };
    // The stage profile below is process-wide mutable state (HACHI_SEAM_TRACE),
    // so the measured build runs the group loop on one thread and its numbers
    // stay exact; production keeps the profile off and uses the workers.
    const auto planWorkers=nativeVirtualPitchProfile().enabled?1:nativeVirtualPlanWorkers();
    if(planWorkers>1) nativeVirtualPlanParallelFor(jobs.size(),planWorkers,runGroupJob);
    else for(std::size_t index=0;index<jobs.size();++index)runGroupJob(index);
    for(auto& job:jobs)
    {
        const auto& group=*job.group;
        if(!job.valid)
        {
            if(!unavailableGroups){error=job.error;return false;} // authoring/validation callers stay strict
            unavailableGroups->add("Virtual group ["+group.id+"] is unavailable: "+job.error);
            error.clear();continue;
        }
        // The historical validate() loop interleaved these two member checks in
        // member order; keep exactly that order and those messages.
        bool rejected=false;
        for(const auto& member:job.resolved.plan.members)
        {
            if(memberGroup.count(member.noteId)){job.error="Overlapping virtual group membership";rejected=true;break;}
            if(unavailableGroups)
            {
                ++mediaStats;
                if(!member.source.existsAsFile()){job.error="Virtual source recording is unavailable: "+member.source.getFullPathName();rejected=true;break;}
            }
        }
        if(rejected)
        {
            if(!unavailableGroups){error=job.error;return false;}
            unavailableGroups->add("Virtual group ["+group.id+"] is unavailable: "+job.error);
            error.clear();continue;
        }
        if(unavailableGroups&&job.resolved.plan.geometryNotice.contains("Stored handover window not applied"))
            unavailableGroups->add("Virtual handover ["+group.id+"]: "+job.resolved.plan.geometryNotice);
        if(unavailableGroups&&job.resolved.pitch.conflictingWindows)
            unavailableGroups->add("Virtual pitch ["+group.id+"]: "+job.resolved.pitch.issue);
        for(const auto& member:job.resolved.plan.members)memberGroup.emplace(member.noteId,proposed.size());
        if(planTrace)
        {
            lookupMs+=job.lookupMs;geometryMs+=job.geometryMs;renderableMs+=job.renderableMs;pitchMs+=job.pitchMs;
            members+=job.memberCount;
            slowGroups.emplace_back(job.pitchMs,group.id+" members="+juce::String(static_cast<int>(job.resolved.plan.members.size()))
                +" points="+juce::String(static_cast<int>(job.resolved.pitch.points.size()))
                +" segments="+juce::String(static_cast<int>(job.resolved.pitch.segments.size())));
        }
        proposed.push_back(std::move(job.resolved));
    }
    const auto connectionsBegin=planTrace?nativeVirtualPlanTraceNow():0.;
    for(const auto& edge:input.nativeConnections)
    {
        const auto a=memberGroup.find(edge.leftNoteId),b=memberGroup.find(edge.rightNoteId);
        if((a==memberGroup.end())!=(b==memberGroup.end())
            ||(a!=memberGroup.end()&&b!=memberGroup.end()&&a->second!=b->second))
        {error="External connection now branches from a virtual group";return false;}
    }
    if(planTrace)connectionsMs=nativeVirtualPlanTraceNow()-connectionsBegin;
    const auto copyBegin=planTrace?nativeVirtualPlanTraceNow():0.;
    auto render=input;
    if(planTrace)copyMs=nativeVirtualPlanTraceNow()-copyBegin;
    const auto projectBegin=planTrace?nativeVirtualPlanTraceNow():0.;
    std::erase_if(render.nativeConnections,[&](const auto& edge)
    {return memberGroup.count(edge.leftNoteId)&&memberGroup.count(edge.rightNoteId);});
    for(const auto& group:proposed)
        for(std::size_t i=0;i<group.plan.members.size();++i)
        {
            const auto& member=group.plan.members[i];
            for(auto& track:render.tracks)if(track.id==group.trackId)
            {
                // Only member owners are projected; unrelated track-wide
                // synthesis and overlap policies must remain unchanged.
                for(auto& parent:track.clips)if(parent.id==member.parentId)
                {
                    ClipData* owner=parent.parts.empty()?&parent:nullptr;
                    for(auto& part:parent.parts)if(part.id==member.ownerId)owner=&part;
                    if(!owner){error="Virtual owner changed during projection";return false;}
                    const auto origin=parent.startSeconds+(parent.parts.empty()?0.:owner->startSeconds);
                    const auto audibleFrom=origin+owner->audioStartSeconds;
                    const auto audibleTo=audibleFrom+owner->audioLength();
                    // A member inside da_re must not rewrite da's outer fade.
                    if(i>0&&member.from<=audibleFrom+1.e-7){owner->crossfadeInSeconds=0;owner->glideConnectedFromPrevious=false;}
                    if(i+1<group.plan.members.size()&&member.to>=audibleTo-1.e-7){owner->crossfadeOutSeconds=0;owner->glideConnectedToNext=false;}
                    for(auto& note:parent.notes)if(note.id==member.noteId)
                    {if(i>0)note.connectedToPrevious=false;if(i+1<group.plan.members.size())note.connectedToNext=false;}
                }
            }
        }
    if(planTrace)projectMs=nativeVirtualPlanTraceNow()-projectBegin;
    output=std::move(render);groups=std::move(proposed);
    if(planTrace)
    {
        std::fprintf(stderr,"HACHI_PLAN_TRACE plan groups=%d members=%lld media_checks=%lld workers=%d "
            "lookup_ms=%.3f geometry_ms=%.3f renderable_ms=%.3f pitch_ms=%.3f connections_ms=%.3f "
            "copy_ms=%.3f project_ms=%.3f total_ms=%.3f tracks=%d clips=%d connections=%d\n",
            static_cast<int>(groups.size()),members,mediaStats,planWorkers,lookupMs,geometryMs,renderableMs,pitchMs,
            connectionsMs,copyMs,projectMs,nativeVirtualPlanTraceNow()-totalBegin,
            static_cast<int>(output.tracks.size()),
            [](const ProjectData& data){int clips=0;for(const auto& track:data.tracks)clips+=static_cast<int>(track.clips.size());return clips;}(output),
            static_cast<int>(input.nativeConnections.size()));
        std::stable_sort(slowGroups.begin(),slowGroups.end(),
            [](const auto& a,const auto& b){return a.first>b.first;});
        for(std::size_t i=0;i<slowGroups.size()&&i<4;++i)
            std::fprintf(stderr,"HACHI_PLAN_TRACE slow_group ms=%.3f %s\n",
                slowGroups[i].first,slowGroups[i].second.toRawUTF8());
        if(pitchProfileBegin.enabled)
        {
            const auto& after=nativeVirtualPitchProfile();
            std::fprintf(stderr,"HACHI_PLAN_TRACE pitch_stages calls=%d(shared=%d auto=%d decoded=%d) "
                "eligibility_ms=%.3f shared_lines_ms=%.3f anchor_ms=%.3f hop_ms=%.3f\n",
                after.calls-pitchProfileBegin.calls,after.sharedCalls-pitchProfileBegin.sharedCalls,
                after.automaticCalls-pitchProfileBegin.automaticCalls,
                after.decodedCalls-pitchProfileBegin.decodedCalls,
                after.eligibilityMs-pitchProfileBegin.eligibilityMs,
                after.sharedLinesMs-pitchProfileBegin.sharedLinesMs,
                after.anchorMs-pitchProfileBegin.anchorMs,
                after.hopMs-pitchProfileBegin.hopMs);
        }
    }
    return true;
}
}
