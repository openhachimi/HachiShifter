#pragma once
#include "NativeNoteTiming.h"
#include <map>
#include <set>

namespace hachi
{
// Load-only migration adapted from dev 207. Identity is recovered from saved
// bidirectional note/glide flags AND a unique seam in both clocks, never from
// file name or timeline proximity alone. No authored timing/control is edited.
inline int restoreLegacyNativeSourceUsages(ProjectData& project, const juce::ValueTree& saved)
{
    int restored = 0;
    for (auto& track : project.tracks)
    {
        if (!trackShowsAllNativeRegions(track)) continue;
        juce::ValueTree savedTrack;
        int trackMatches = 0;
        for (const auto node : saved)
            if (node.hasType("Track") && node.getProperty("id").toString() == track.id)
            { savedTrack = node; ++trackMatches; }
        if (trackMatches != 1) continue;

        std::set<juce::String> eligible, virtualNotes;
        std::map<juce::String, int> savedIds, clipIds;
        for (const auto node : savedTrack) if (node.hasType("Clip"))
        {
            const auto id = node.getProperty("id").toString();
            ++savedIds[id];
            if (!node.hasProperty("materialSourceUsageGroupId")) eligible.insert(id);
        }
        for (const auto& c : track.clips) ++clipIds[c.id];
        for (const auto& group : track.nativeVirtualGroups)
            for (const auto& id : group.orderedNoteIds) virtualNotes.insert(id);

        struct Span { std::size_t index; double from, to, sourceFrom, sourceTo; bool eligible; };
        std::vector<Span> spans;
        for (std::size_t i = 0; i < track.clips.size(); ++i)
        {
            const auto& c = track.clips[i];
            if (c.id.isEmpty() || savedIds[c.id] != 1 || clipIds[c.id] != 1
                || !c.parts.empty() || c.notes.size() != 1 || c.sourceFile == juce::File{}
                || !std::isfinite(c.startSeconds) || !std::isfinite(c.sourceOffsetSeconds)) continue;
            const auto clock = nativeClipClock(c);
            if (clock.size() < 2) continue;
            bool valid = true;
            for (std::size_t p = 0; p < clock.size(); ++p)
                if (!std::isfinite(clock[p].sourceSeconds) || !std::isfinite(clock[p].targetSeconds)
                    || (p && (clock[p].sourceSeconds <= clock[p-1].sourceSeconds
                              || clock[p].targetSeconds <= clock[p-1].targetSeconds))) valid = false;
            const auto& n = c.notes.front();
            const auto from = n.startSeconds, to = from + n.durationSeconds;
            if (!valid || n.id.isEmpty() || !std::isfinite(from) || !std::isfinite(to) || to <= from
                || from < clock.front().targetSeconds - 1.e-6 || to > clock.back().targetSeconds + 1.e-6) continue;
            spans.push_back({ i, c.startSeconds + from, c.startSeconds + to,
                c.sourceOffsetSeconds + nativeSourceTimeAt(clock, from),
                c.sourceOffsetSeconds + nativeSourceTimeAt(clock, to),
                eligible.count(c.id) != 0 && c.materialSourceUsageGroupId.isEmpty() && !virtualNotes.count(n.id) });
        }

        std::vector<std::pair<std::size_t, std::size_t>> edges;
        std::map<std::size_t, int> incoming, outgoing;
        // Include protected/modern spans in ambiguity counts, but never change
        // them. A competing explicit identity must not make an old seam unique.
        for (const auto& a : spans) for (const auto& b : spans)
        {
            if (a.index == b.index) continue;
            const auto& left = track.clips[a.index]; const auto& right = track.clips[b.index];
            if (left.sourceFile != right.sourceFile || !left.glideConnectedToNext || !right.glideConnectedFromPrevious
                || !left.notes[0].connectedToNext || !right.notes[0].connectedToPrevious) continue;
            if (std::abs(a.to - b.from) > 1.e-6 || std::abs(a.sourceTo - b.sourceFrom) > 1.e-6) continue;
            ++outgoing[a.index]; ++incoming[b.index];
            if (!a.eligible || !b.eligible) continue;
            // Distinct registered variants or known source contents are not one use.
            if (left.notes[0].materialAudioId != right.notes[0].materialAudioId
                || left.materialSourceFingerprint != right.materialSourceFingerprint) continue;
            edges.emplace_back(a.index, b.index);
        }
        std::map<std::size_t, std::size_t> roots;
        for (const auto& span : spans) if (span.eligible) roots.emplace(span.index, span.index);
        const auto root = [&](std::size_t at) { while (roots.at(at) != at) at = roots.at(at); return at; };
        for (const auto& [a,b] : edges) if (outgoing[a] == 1 && incoming[b] == 1)
        { const auto ar = root(a), br = root(b); if (ar != br) roots[br] = ar; }
        std::map<std::size_t, std::vector<std::size_t>> components;
        for (const auto& [index,parent] : roots)
        { juce::ignoreUnused(parent); components[root(index)].push_back(index); }
        for (const auto& [at,members] : components) if (members.size() > 1)
        {
            const auto id = "legacy-source-use/" + track.id + "/" + track.clips[at].notes[0].id;
            if (std::any_of(track.clips.begin(), track.clips.end(), [&](const auto& c) { return c.materialSourceUsageGroupId == id; })) continue;
            for (const auto member : members) track.clips[member].materialSourceUsageGroupId = id;
            ++restored;
        }
    }
    return restored;
}
}
