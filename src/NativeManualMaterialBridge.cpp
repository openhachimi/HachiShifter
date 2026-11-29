#include "NativeManualMaterialBridge.h"
#include "NativeAutoMaterialIndex.h"
#include <algorithm>
#include <map>
#include <optional>
#include <tuple>

namespace hachi
{
namespace
{
struct Bound
{
    const TrackData* track = nullptr;
    const ClipData* parent = nullptr;
    const ClipData* owner = nullptr;
    const NoteData* note = nullptr;
};
Bound bound(const ProjectData& data, const juce::String& id)
{
    Bound found;
    for (const auto& t : data.tracks) for (const auto& p : t.clips) for (const auto& n : p.notes) if (n.id == id)
    {
        if (found.note) return {};
        found = {&t, &p, p.parts.empty() ? &p : nullptr, &n};
        for (const auto& part : p.parts) if (part.id == n.clipPartId)
        { if (found.owner) return {}; found.owner = &part; }
    }
    return found;
}
bool ordinary(const Bound& b)
{ return b.note && b.owner && b.note->pronunciationKind == PronunciationKind::normal && !b.note->nativeTransition; }
bool sameEntry(const MaterialPronunciationCatalog::Entry& e, const Bound& b)
{
    return ordinary(b) && e.audio == b.owner->sourceFile && e.audioId == b.note->materialAudioId
        && e.regionId == b.note->materialRegionId
        && (b.note->materialBoundAlias.isEmpty() || e.alias == b.note->materialBoundAlias);
}
bool alreadyRouted(const ProjectData& data, const NativeManualMaterialBridgeBoundary& edge)
{
    for (const auto& g : data.nativeVirtualGroups)
    {
        const auto a = std::find(g.orderedNoteIds.begin(), g.orderedNoteIds.end(), edge.leftNoteId);
        if (a == g.orderedNoteIds.end()) continue;
        auto i = a + 1;
        bool transition = false;
        for (; i != g.orderedNoteIds.end(); ++i)
        {
            if (*i == edge.rightNoteId) { if (transition) return true; break; }
            const auto b = bound(data, *i);
            if (!b.note || b.note->pronunciationKind != PronunciationKind::transition) break;
            transition = true;
        }
    }
    return false;
}
}

std::vector<NativeManualMaterialBridgeBoundary> collectNativeManualMaterialBridgeBoundaries(
    const ProjectData& before, const std::set<juce::String>& selected)
{
    std::vector<NativeManualMaterialBridgeBoundary> result;
    std::set<std::pair<juce::String, juce::String>> seen;
    const auto add = [&](const juce::String& left, const juce::String& right)
    {
        if (!selected.count(left) && !selected.count(right)) return;
        const auto a = bound(before, left), b = bound(before, right);
        if (!ordinary(a) || !ordinary(b) || a.track != b.track || !seen.emplace(left, right).second) return;
        result.push_back({a.track->id, left, right});
    };
    for (const auto& c : before.nativeConnections) add(c.leftNoteId, c.rightNoteId);
    for (const auto& g : before.nativeVirtualGroups)
        for (std::size_t i = 1; i < g.orderedNoteIds.size(); ++i) add(g.orderedNoteIds[i-1], g.orderedNoteIds[i]);
    // Physical partial-cut chains may not have a separate NativeConnection.
    // Require the explicit next-row identity AND the same exact physical use;
    // score proximity or connected flags alone cannot invent a bridge request.
    for (const auto& t : before.tracks) for (const auto& p : t.clips) for (const auto& n : p.notes)
    {
        if (n.materialConnectedNextRegionId.isEmpty()) continue;
        const auto a = bound(before, n.id);
        for (const auto& r : p.notes)
            if (r.materialAudioId == n.materialAudioId && r.materialRegionId == n.materialConnectedNextRegionId)
            {
                const auto b = bound(before, r.id);
                if (a.owner && a.owner == b.owner) add(n.id, r.id);
            }
    }
    return result;
}

bool prepareNativeManualMaterialBridges(const ProjectData& after,
    const std::vector<NativeManualMaterialBridgeBoundary>& boundaries,
    const std::vector<ProjectModel::MaterialSourceChoice>& selected,
    std::function<bool()> cancelled, NativeManualMaterialBridgePlan& output, juce::String& error)
{
    error.clear(); NativeManualMaterialBridgePlan out;
    std::vector<MaterialPronunciationCatalog::Root> roots;
    std::set<juce::String> rootPaths;
    const auto root = [&](const juce::File& folder)
    { if (folder.isDirectory() && rootPaths.insert(folder.getFullPathName()).second) roots.push_back({folder}); };
    for (const auto& c : selected) if (c.manifest != juce::File{}) root(c.manifest.getParentDirectory());
    // Project-carried real material roots, not a GUI lookup or global registration.
    for (const auto& t : after.tracks) for (const auto& p : t.clips)
    {
        const auto take = [&](const ClipData& owner)
        {
            if (owner.sourceFile == juce::File{}) return;
            auto folder = owner.sourceFile.getParentDirectory();
            for (;;)
            {
                if (folder.getChildFile("otto.ini").existsAsFile()) { root(folder); break; }
                const auto parent = folder.getParentDirectory(); if (parent == folder) break; folder = parent;
            }
        };
        if (p.parts.empty()) take(p); else for (const auto& part : p.parts) take(part);
    }
    std::set<juce::String> endpoints;
    // One immutable full-root inventory per manual transaction. Only the exact
    // endpoint query changes for its second boundary; no global/cross-operation
    // cache and no shortened donor pool. Resolve still freshly checks each use.
    std::optional<NativeAutoMaterialIndex::Prepared> inventory;
    for (const auto& edge : boundaries)
    {
        if (cancelled && cancelled()) { error = "Independent manual bridge preparation cancelled"; return false; }
        if (alreadyRouted(after, edge)) continue;
        const auto left = bound(after, edge.leftNoteId), right = bound(after, edge.rightNoteId);
        const auto disclose = [&](const juce::String& why)
        { out.diagnostics.add("Manual material bridge unavailable [" + edge.leftNoteId + " -> " + edge.rightNoteId + "]: " + why); };
        if (!ordinary(left) || !ordinary(right)) { disclose("exact normal source endpoint missing"); continue; }
        if (roots.empty()) { disclose("no bound signed material root"); continue; }
        NativeAutoMaterialIndex::Options options;
        options.maximumChainNotes = 1;
        options.policy.topKPerPositionAndKind = 0;
        options.policy.qualityEpoch.clear(); // artist choice is not automatic quality re-selection
        options.policy.allOrNone = false;
        options.completeSyllableCvvc = true;
        options.useSourcePitchCompatibility = false;
        options.nonlinearSegmentStretch = false; // never retime an already bound sample
        // Pin before Index candidate/edge enumeration, not after its potentially
        // cubic full-library L x R x VC search. Catalog and ALL signed VC donors
        // remain unchanged; Index/resolve still prove exact source identities.
        for(const auto& endpoint:{left,right})
        {
            ProjectModel::MaterialSourceChoice fixed;fixed.noteId=endpoint.note->id;
            fixed.audio=endpoint.owner->sourceFile;fixed.audioId=endpoint.note->materialAudioId;
            fixed.regionId=endpoint.note->materialRegionId;fixed.alias=endpoint.note->materialBoundAlias;
            options.fixedSources.push_back(std::move(fixed));
        }
        NativeAutoMaterialIndex::Prepared prepared; juce::String why;
        if(inventory)
        {
            if(!NativeAutoMaterialIndex::retarget(*inventory,after,edge.trackId,{edge.leftNoteId,edge.rightNoteId},options,prepared,why,cancelled))
            {
                // Do not silently pay for a full reindex or mask an incompatible
                // source-proof profile. The artist swap remains nonfatal, with
                // the exact authoritative reuse rejection disclosed.
                disclose("same-operation Catalog inventory retarget rejected: "+why);continue;
            }
            out.diagnostics.add("Manual material bridge reused same-operation immutable Catalog inventory: "+edge.leftNoteId+" -> "+edge.rightNoteId);
        }
        else
        {
            if(!NativeAutoMaterialIndex::prepare(after,edge.trackId,{edge.leftNoteId,edge.rightNoteId},roots,options,prepared,why,cancelled))
            {disclose(why);continue;}
            inventory=prepared; // shared immutable inventory; working query below is independent
        }
        using Candidate = native_auto_material::Candidate;
        const auto matches = [&](const Candidate& c, const Bound& b, std::size_t position)
        { return c.firstNote == position && c.noteCount == 1 && c.entryIndices.size() == 1
            && c.entryIndices.front() < prepared.catalogue.entries.size()
            && sameEntry(prepared.catalogue.entries[c.entryIndices.front()], b); };
        const native_auto_material::BridgeCandidate* bridge = nullptr;
        const Candidate* a = nullptr; const Candidate* b = nullptr; std::size_t bridgeIndex = 0;
        // Index already selected/ranked each fixed endpoint-pair's real signed VC
        // using the shared bridgeSelectionRank and native full-CV clock authority.
        // Do NOT fall back to another CV when the artist's exact pair is absent.
        for (std::size_t i = 0; i < prepared.bridges.size() && !bridge; ++i)
        {
            const auto& vc = prepared.bridges[i];
            const auto ca = std::find_if(prepared.candidates.begin(), prepared.candidates.end(), [&](const auto& c)
                { return c.id == vc.previousCandidateId && matches(c, left, 0); });
            const auto cb = std::find_if(prepared.candidates.begin(), prepared.candidates.end(), [&](const auto& c)
                { return c.id == vc.currentCandidateId && matches(c, right, 1); });
            if (ca != prepared.candidates.end() && cb != prepared.candidates.end())
            { bridge = &vc; a = &*ca; b = &*cb; bridgeIndex = i; }
        }
        if (!bridge) { disclose("no signed full-C VC is reachable for the exact chosen/bound CV pair"); continue; }
        native_auto_material::Step first, second;
        first.start = 0; first.count = 1; first.candidateIndex = std::size_t(a - prepared.candidates.data());
        first.candidateId = a->id; first.entryIndices = a->entryIndices;
        second.start = 1; second.count = 1; second.candidateIndex = std::size_t(b - prepared.candidates.data());
        second.candidateId = b->id; second.entryIndices = b->entryIndices;
        second.incomingBridge = native_auto_material::BridgeUse{bridgeIndex, bridge->entryIndex, bridge->id, 0, true};
        prepared.plan = {}; prepared.plan.steps = {first, second}; prepared.plan.ready = true;
        if (!NativeAutoMaterialIndex::resolve(prepared, why, cancelled)) { disclose(why); continue; }
        if (prepared.bridgeChoices.size() != 1) { disclose("resolved Index bridge receipt is incomplete"); continue; }
        for (auto& c : prepared.choices) if (endpoints.insert(c.noteId).second) out.endpoints.push_back(std::move(c));
        out.bridges.push_back(std::move(prepared.bridgeChoices.front()));
    }
    output = std::move(out); return true;
}
}
