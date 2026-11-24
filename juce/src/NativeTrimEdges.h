#pragma once
#include "NativeAudioOverlap.h"
#include "NativeVirtualConnectionPlan.h"

namespace hachi
{
// Test the requested direction, including retained (disabled) virtual routes.
inline bool nativeNoteEdgeHasConnectedSeam(const TrackData& track,
    const std::vector<NativeConnection>& connections, const juce::String& id, bool left)
{
    for (const auto& group : track.nativeVirtualGroups)
    {
        const auto member = std::find(group.orderedNoteIds.begin(), group.orderedNoteIds.end(), id);
        if (member != group.orderedNoteIds.end()
            && (left ? member != group.orderedNoteIds.begin() : std::next(member) != group.orderedNoteIds.end())) return true;
    }
    for (const auto& edge : connections)
        if (left ? edge.rightNoteId == id : edge.leftNoteId == id) return true;
    const auto isOuter = [left](const auto& notes, const auto& note) {
        return std::none_of(notes.begin(), notes.end(), [&](const auto& other) {
            return other.id != note.id && (left ? other.startSeconds < note.startSeconds - 1.e-8
                : other.startSeconds + other.durationSeconds > note.startSeconds + note.durationSeconds + 1.e-8);
        });
    };
    for (const auto& parent : track.clips)
        for (const auto& note : parent.notes) if (note.id == id)
        {
            if (left ? note.connectedToPrevious : note.connectedToNext) return true;
            for (const auto& source : expandedClipParts(parent))
                for (const auto& member : source.notes) if (member.id == id && isOuter(source.notes, member))
                    if (left ? source.glideConnectedFromPrevious : source.glideConnectedToNext) return true;
            const bool outer = isOuter(parent.notes, note);
            if (outer && (left ? parent.glideConnectedFromPrevious : parent.glideConnectedToNext)) return true;
            return parent.nativeAudioLinked && !outer;
        }
    return false;
}

// Preview and commit share the same guarded crop and source-clock validation.
inline std::optional<NativeNoteMovePlan> planNativeOuterNoteTrim(const TrackData& track,
    const std::vector<NativeConnection>& connections, const ClipData& clip,
    const juce::String& id, double delta, bool left)
{
    if (std::none_of(clip.notes.begin(), clip.notes.end(), [&](const auto& note) { return note.id == id; })
        || nativeNoteEdgeHasConnectedSeam(track, connections, id, left)) return {};
    auto plan = planNativeNoteTrim(clip, id, delta, left, track.allowNativeAudioOverlap);
    if (!plan) return {};
    const auto constrained = constrainedNativeTrimDelta(track, id, plan->delta, left);
    if (std::abs(constrained - plan->delta) > 1.e-12)
        plan = planNativeNoteTrim(clip, id, constrained, left, track.allowNativeAudioOverlap);
    if (!plan) return {};
    for (const auto& source : expandedClipParts(plan->clip))
    {
        const auto clock = nativeClipClock(source);
        if (clock.size() < 2) return {};
        for (std::size_t i = 0; i < clock.size(); ++i)
            if (!std::isfinite(clock[i].targetSeconds) || !std::isfinite(clock[i].sourceSeconds)
                || (i && (clock[i].targetSeconds <= clock[i-1].targetSeconds
                    || clock[i].sourceSeconds <= clock[i-1].sourceSeconds))) return {};
    }
    for (const auto& group : track.nativeVirtualGroups)
        if (std::find(group.orderedNoteIds.begin(), group.orderedNoteIds.end(), id) != group.orderedNoteIds.end())
        {
            auto proposed = track;
            for (auto& owner : proposed.clips) if (owner.id == clip.id) { owner = plan->clip; break; }
            NativeVirtualConnectionPlan geometry;
            juce::String issue;
            if (!planNativeVirtualConnection(proposed, group.orderedNoteIds, geometry, issue,
                NativeVirtualResolveMode::retainedConnection)) return {};
        }
    return plan;
}
}