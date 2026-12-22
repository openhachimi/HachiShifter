#pragma once
#include "ProjectModel.h"
#include <algorithm>
#include <map>
#include <set>

namespace hachi::manual_join
{
struct Endpoint
{
    const NoteData* note;
    const ClipData* parent;
    const ClipData* owner;
    double start() const { return parent->startSeconds + note->startSeconds; }
    double end() const { return start() + note->durationSeconds; }
};
using Endpoints = std::map<juce::String, Endpoint>;
inline Endpoints endpoints(const TrackData& track)
{
    Endpoints out;
    for (const auto& clip : track.clips) for (const auto& n : clip.notes)
    {
        const ClipData* owner = &clip;
        if (!clip.parts.empty())
        {
            const auto part = std::find_if(clip.parts.begin(), clip.parts.end(), [&](const auto& p){ return p.id == n.clipPartId; });
            if (part == clip.parts.end()) continue;
            owner = &*part;
        }
        out.emplace(n.id, Endpoint{&n, &clip, owner});
    }
    return out;
}

// Score endpoints stay in place. The donor's two sides overlap the real CVs
// and use the normal crossfade mixer. Never fill a rest or a nested voice.
inline std::optional<juce::Range<double>> window(const Endpoint& left, const Endpoint& right,
                                                  double recordedSpan, double centreFraction)
{
    if (left.end() < right.start() - .001 || left.start() >= right.start() || left.end() >= right.end()) return {};
    const auto seam = (left.end() + right.start()) * .5;
    const auto fraction = std::clamp(centreFraction, .05, .95);
    const auto length = std::min({recordedSpan, (seam-left.start()) * .48 / fraction,
                                  (right.end()-seam) * .48 / (1.-fraction)});
    if (length < .002) return {};
    juce::Range<double> range(seam - length*fraction, seam + length*(1.-fraction));
    if (range.getStart() >= left.end() || range.getEnd() <= right.start()) return {};
    return range;
}

inline bool bridge(const ClipData& c)
{ return c.notes.size()==1 && c.notes.front().materialBridgeLeft.isNotEmpty(); }

inline void removeOrphans(TrackData& track)
{
    const auto route=[](const NativeVirtualGroup& g){return std::any_of(g.orderedNoteIds.begin(),g.orderedNoteIds.end(),
        [](const auto& id){return id.startsWith("auto-vc-");});};
    if(std::none_of(track.clips.begin(),track.clips.end(),bridge)
        &&std::none_of(track.nativeVirtualGroups.begin(),track.nativeVirtualGroups.end(),route))return;
    std::set<juce::String> live;
    for(const auto& c:track.clips)for(const auto& n:c.notes)live.insert(n.id);
    std::erase_if(track.clips,[&](const ClipData& c){
        if(!bridge(c))return false;
        const auto& n=c.notes.front();
        if(live.contains(n.materialBridgeLeft)&&live.contains(n.materialBridgeRight))return false;
        live.erase(n.id);return true;
    });
    for(auto& g:track.nativeVirtualGroups)if(route(g))
        std::erase_if(g.orderedNoteIds,[&](const auto& id){return !live.contains(id);});
    std::erase_if(track.nativeVirtualGroups,[](const auto& g){return g.orderedNoteIds.size()<2;});
}

// Resolve the read-only donor against today's endpoint timing and authored
// pitch. Saved audio identity and the ordinary notes' editable curves stay independent.
inline void project(TrackData& track, const std::vector<NativeConnection>& connections)
{
    if (std::none_of(track.clips.begin(),track.clips.end(),bridge)) return;
    const auto index = endpoints(track);
    std::set<juce::String> inactive, dormant;
    for (auto& clip : track.clips) if (bridge(clip))
    {
        auto& n=clip.notes.front();
        if(n.materialBridgeVirtualOnly && std::none_of(track.nativeVirtualGroups.begin(),track.nativeVirtualGroups.end(),
            [&](const auto& group){return group.enabled && std::find(group.orderedNoteIds.begin(),group.orderedNoteIds.end(),n.id)!=group.orderedNoteIds.end();}))
        { dormant.insert(n.id);clip.muted=true;continue; }
        const auto a=index.find(n.materialBridgeLeft), b=index.find(n.materialBridgeRight);
        const auto seconds=clip.sourceDurationSeconds;
        const auto extent = a!=index.end() && b!=index.end() && seconds>0 ? window(a->second,b->second,
            seconds,n.utauPreutteranceSeconds/seconds) : std::nullopt;
        if(!extent) { inactive.insert(n.id); clip.muted=true; continue; }
        clip.startSeconds=extent->getStart();
        n.durationSeconds=clip.durationSeconds=extent->getLength();
        clip.sourceTimeMap={{0,0},{clip.durationSeconds,seconds}};
    }
    for (auto& g:track.nativeVirtualGroups)
        std::erase_if(g.orderedNoteIds,[&](const auto& id){return inactive.contains(id);});
    const auto lines=sharedPitchLines(track,connections);
    for(auto& clip:track.clips) if(bridge(clip))
    {
        auto& n=clip.notes.front();
        if(inactive.contains(n.id)||dormant.contains(n.id))continue;
        const auto& a=index.at(n.materialBridgeLeft);
        const auto& b=index.at(n.materialBridgeRight);
        const auto l=ownPitchPoints(*a.note), r=ownPitchPoints(*b.note);
        const auto sample=[&](const Endpoint& ep,const auto& points,double t)
        {
            const auto local=juce::jlimit(0.,ep.note->durationSeconds,t-ep.start());
            auto value=points.empty()?ep.note->midiNote:evaluatePitchCurve(points,local);
            const auto* member=lines.memberFor(ep.note->id);
            if(member&&member->line&&member->renderSharedCurve) value=member->line->midiAt(t);
            return value+float(vibratoCentsAt(*ep.note,local)/100.);
        };
        n.midiNote=a.note->midiNote;
        n.pitchControlPoints.clear();
        const int steps=std::max(1,int(std::ceil(n.durationSeconds/.005)));
        for(int i=0;i<=steps;++i)
        {
            const double u=double(i)/steps, t=clip.startSeconds+u*n.durationSeconds;
            const auto x=sample(a,l,t), y=sample(b,r,t);
            n.pitchControlPoints.push_back({t-clip.startSeconds,x+float((y-x)*u)});
        }
        n.materialTargetPitchLocked=true;
    }
}
}
