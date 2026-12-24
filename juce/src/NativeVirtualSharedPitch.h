#pragma once
#include "NativeAudioLink.h"
#include <unordered_map>
namespace hachi
{
using NativeVirtualParentIndex = std::unordered_map<juce::String, std::vector<std::size_t>>;
// Expanding a parent deep-copies every note it owns. A shared group usually has
// two or three members out of a clip that may hold hundreds, so doing that per
// group re-copied the same notes once per group. This cache keeps the expanded
// shells (clip fields with the notes taken out) plus those notes, so each group
// copies only its own members. Lifetime is one refresh; the caller owns it.
struct NativeVirtualClipExpansionCache
{
    struct Owner { ClipData shell; std::vector<NoteData> notes; };
    std::unordered_map<const ClipData*, std::vector<Owner>> expanded;
    [[nodiscard]] const std::vector<Owner>& owners(const ClipData& parent) const
    {
        if(const auto found=expanded.find(&parent);found!=expanded.end())return found->second;
        std::vector<Owner> built;
        for(auto& owner:expandedClipParts(parent))
        {
            Owner entry;
            entry.notes=std::move(owner.notes);owner.notes.clear();
            entry.shell=std::move(owner);
            built.push_back(std::move(entry));
        }
        return const_cast<NativeVirtualClipExpansionCache*>(this)->expanded.emplace(&parent,std::move(built)).first->second;
    }
};
// Reuse the established sharedPitchLines authority on a temporary editing
// projection. No persistent source owner, path, note or legacy edge is written.
inline SharedPitchLines nativeVirtualSharedPitchLines(const TrackData& track,const NativeVirtualGroup& group,
    const juce::String& replacedNoteId={}, const std::vector<PitchCurveEditPoint>* replacedPoints=nullptr,
    const NativeVirtualParentIndex* parentIndex=nullptr,
    const NativeVirtualClipExpansionCache* expansion=nullptr)
{
    if(!group.enabled||!group.sharedPitch||group.trackId!=track.id)return {};
    auto& profile=nativeVirtualPitchProfile();
    const auto sharedStart=profile.enabled?juce::Time::getMillisecondCounterHiRes():0.;
    std::vector<ClipData> chosen;chosen.reserve(group.orderedNoteIds.size());
    const auto scanStart=profile.enabled?juce::Time::getMillisecondCounterHiRes():0.;
    const auto contains = [&](const juce::String& id)
    {
        return std::find(group.orderedNoteIds.begin(), group.orderedNoteIds.end(), id) != group.orderedNoteIds.end();
    };
    const auto appendOwners = [&](const ClipData& parent)
    {
        if(expansion!=nullptr)
        {
            // Same expansion, same member filtering, same order: the cached
            // shell only spares copying the non-member notes again.
            for(const auto& owner:expansion->owners(parent))
            {
                ClipData copy=owner.shell;
                for(const auto& note:owner.notes)if(contains(note.id))copy.notes.push_back(note);
                if(!copy.notes.empty())chosen.push_back(std::move(copy));
            }
            return;
        }
        const auto expandStart=profile.enabled?juce::Time::getMillisecondCounterHiRes():0.;
        // Project only the requested physical owners when identity is exact.
        // Keep sibling notes of those owners until expansion: their earliest
        // and latest supports contribute to the very same clock adjustment.
        if(parent.parts.size()>group.orderedNoteIds.size()*2&&parent.parts.size()>16)
        {
            std::unordered_set<juce::String> wanted;
            for(const auto& id:group.orderedNoteIds)wanted.insert(id);
            std::unordered_map<juce::String,std::size_t> indices;
            bool exact=true;
            for(std::size_t i=0;i<parent.parts.size();++i)exact&=indices.emplace(parent.parts[i].id,i).second;
            std::set<std::size_t> keep;
            for(const auto& n:parent.notes)
            {
                const auto found=indices.find(n.clipPartId);
                if(found==indices.end()){exact=false;break;}
                if(wanted.contains(n.id))keep.insert(found->second);
            }
            if(exact&&!keep.empty())
            {
                ClipData subset;subset.id=parent.id;subset.startSeconds=parent.startSeconds;subset.durationSeconds=parent.durationSeconds;
                subset.showNoteHints=parent.showNoteHints;subset.showNormalDisplay=parent.showNormalDisplay;
                subset.gain=parent.gain;subset.muted=parent.muted;subset.fadeInSeconds=parent.fadeInSeconds;subset.fadeOutSeconds=parent.fadeOutSeconds;
                subset.gainEnvelope=parent.gainEnvelope;subset.inheritedGainEnvelopes=parent.inheritedGainEnvelopes;
                for(auto i:keep)subset.parts.push_back(parent.parts[i]);
                for(const auto& n:parent.notes)if(keep.contains(indices.at(n.clipPartId)))subset.notes.push_back(n);
                for(auto& owner:expandOwnedParts(subset,false))
                {
                    std::erase_if(owner.notes,[&](const auto& n){return !wanted.contains(n.id);});
                    if(!owner.notes.empty())chosen.push_back(std::move(owner));
                }
                if(profile.enabled)profile.sharedExpandMs+=juce::Time::getMillisecondCounterHiRes()-expandStart;
                return;
            }
        }
        auto owners=expandedClipParts(parent);
        if(profile.enabled)profile.sharedExpandMs+=juce::Time::getMillisecondCounterHiRes()-expandStart;
        for (auto& owner : owners)
        {
            std::erase_if(owner.notes, [&](const auto& note) { return !contains(note.id); });
            if (!owner.notes.empty()) chosen.push_back(std::move(owner));
        }
    };
    if (parentIndex != nullptr)
    {
        std::vector<std::size_t> parents;
        for (const auto& id : group.orderedNoteIds)
            if (const auto found = parentIndex->find(id); found != parentIndex->end())
                parents.insert(parents.end(), found->second.begin(), found->second.end());
        std::sort(parents.begin(), parents.end());
        parents.erase(std::unique(parents.begin(), parents.end()), parents.end());
        for (const auto parent : parents) appendOwners(track.clips[parent]);
    }
    else
    {
        for (const auto& parent : track.clips)
            if (std::any_of(parent.notes.begin(), parent.notes.end(), [&](const auto& note) { return contains(note.id); }))
                appendOwners(parent);
    }
    if(chosen.empty())return {};
    if(profile.enabled)profile.sharedScanMs+=juce::Time::getMillisecondCounterHiRes()-scanStart;
    if(profile.enabled)profile.sharedProjectionMs+=juce::Time::getMillisecondCounterHiRes()-sharedStart;
    const auto buildStart=profile.enabled?juce::Time::getMillisecondCounterHiRes():0.;
    TrackData projected;projected.id=track.id;projected.trackType=effectiveTrackType(track);
    projected.pitchAlgorithm=track.pitchAlgorithm;projected.compose=track.compose;projected.accompaniment=track.accompaniment;
    projected.clips.push_back(assembledLinkedAudio(chosen));
    auto lines=sharedPitchLines(projected,replacedNoteId,replacedPoints);
    if(profile.enabled)profile.sharedBuildMs+=juce::Time::getMillisecondCounterHiRes()-buildStart;
    std::shared_ptr<const SharedPitchLine> common;
    for(const auto& note:projected.clips[0].notes)if(!note.nativeUnpitched)
    {
        const auto* member=lines.memberFor(note.id);
        // A partial monophonic subchain must not lend its F0 to an independent
        // overlapping voice elsewhere in the group. UV members need no F0.
        if(!member||!member->line||(common&&member->line!=common))return {};
        common=member->line;
    }
    return lines;
}
inline void overlayNativeVirtualSharedPitchLines(SharedPitchLines& destination,const TrackData& track,
    const std::vector<NativeVirtualGroup>& groups,const juce::String& replacedNoteId={},
    const std::vector<PitchCurveEditPoint>* replacedPoints=nullptr)
{
    const auto applies = [&](const NativeVirtualGroup& group) { return group.enabled && group.sharedPitch && group.trackId == track.id; };
    if (std::none_of(groups.begin(), groups.end(), applies)) return;
    NativeVirtualParentIndex parents;
    for (std::size_t i = 0; i < track.clips.size(); ++i)
        for (const auto& note : track.clips[i].notes) parents[note.id].push_back(i);
    for (const auto& group : groups) if (applies(group))
    {
        const auto shared = nativeVirtualSharedPitchLines(track, group, replacedNoteId, replacedPoints, &parents);
        for(const auto& id:group.orderedNoteIds)
            if(const auto* member=shared.memberFor(id))destination.byNote[id]=*member;
    }
}
}
