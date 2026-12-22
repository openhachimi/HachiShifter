#pragma once
#include "MaterialPronunciationCatalog.h"
#include <optional>
#include <set>

namespace hachi
{
class NativeAutomaticMaterial
{
public:
    using Catalog = MaterialPronunciationCatalog;
    struct Options
    {
        bool continuous = true;
        bool followSourcePitch = false;
    };
    struct Choice
    {
        juce::String noteId, lyric;
        Catalog::Entry entry;
        bool continuesPrevious = false;
        juce::String bridgeAlias;
        // When present, the recording explicitly connects the previous CV
        // through this physical transition to the selected pronunciation.
        std::optional<Catalog::Entry> bridge;
    };
    struct Plan
    {
        std::uint64_t revision = 0;
        juce::String trackId;
        Options options;
        std::vector<Choice> choices;
        std::size_t bridgeAlternatives = 0;
        juce::StringArray unmatched;
        std::map<juce::String, juce::String> sourceHashes, manifestHashes;
    };
    static bool preview(const ProjectData&, std::uint64_t revision, const juce::String& trackId,
                        const std::vector<juce::String>& noteIds, const std::vector<Catalog::Root>&,
                        Options, Plan&, juce::String& error, Catalog::Cancel cancel = {});
    static bool apply(ProjectModel&, const Plan&, std::vector<ProjectModel::MaterialSourceBindingTicket>&,
                      juce::String& error, Catalog::Cancel cancel = {});
    struct ManualEdit
    {
        TrackData track;
        std::uint64_t revision = 0;
        std::vector<ProjectModel::MaterialSourceBindingTicket> tickets;
        std::map<juce::String, NativeSourcePitchReference> pendingState;
        std::map<juce::String, juce::String> materialFiles;
        std::set<juce::String> changedClips, removedClips;
        bool changed = false, missingBridge = false;
    };
    // Prepare on the picker's worker. Commit swaps only affected clips and group routes.
    static bool prepareManual(ProjectData, std::uint64_t revision, const juce::String& noteId,
                              const Catalog::Entry&, const std::vector<SampleRegionSetting>&,
                              const std::vector<Catalog::Entry>&, ManualEdit&, juce::String&, Catalog::Cancel = {});
    static bool commitManual(ProjectModel&, ManualEdit&, juce::String&);
};
}
