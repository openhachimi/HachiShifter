#pragma once
#include "ProjectModel.h"
#include <functional>
#include <set>

namespace hachi
{
// The original graph, never nearest-in-time audio, owns these boundaries.
struct NativeManualMaterialBridgeBoundary
{
    juce::String trackId, leftNoteId, rightNoteId;
};
std::vector<NativeManualMaterialBridgeBoundary> collectNativeManualMaterialBridgeBoundaries(
    const ProjectData&, const std::set<juce::String>& selected);
struct NativeManualMaterialBridgePlan
{
    std::vector<ProjectModel::MaterialSourceChoice> endpoints;
    std::vector<ProjectModel::MaterialBridgeChoice> bridges;
    juce::StringArray diagnostics;
};
// Read-only Catalog/Index adapter. Only bridges between the exact bound samples
// survive; a missing source/proof is disclosed and does not undo the artist swap.
// The existing automatic writer must apply this with preserveExistingSources.
bool prepareNativeManualMaterialBridges(const ProjectData& after,
    const std::vector<NativeManualMaterialBridgeBoundary>&,
    const std::vector<ProjectModel::MaterialSourceChoice>& selected,
    std::function<bool()> cancelled, NativeManualMaterialBridgePlan&, juce::String& error);
}
