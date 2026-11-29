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
    projected.clips={assembledLinkedAudio(chosen)};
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
