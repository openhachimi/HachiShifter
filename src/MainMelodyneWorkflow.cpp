#include "MainComponent.h"
#include "MelodyneWorkflow.h"

namespace hachi
{
void MainComponent::pairReferenceTrackForTuning()
{
    if (selectedTrackId.isEmpty()) return;
    const auto data = project.snapshot();
    const TrackData* tuned = nullptr;
    for (const auto& track : data.tracks) if (track.id == selectedTrackId) tuned = &track;
    if (tuned == nullptr || tuned->scoreReferenceOnly
        || project.scoreReferenceFor(data, selectedTrackId) != nullptr) return;

    // Offer the pairs that make sense: an explicit reference/accompaniment lane
    // first, then any other track. Nothing is paired without the user's choice,
    // and a track is never offered as its own reference.
    juce::PopupMenu menu;
    std::vector<juce::String> candidates;
    for (const auto& track : data.tracks)
    {
        if (track.id == selectedTrackId || track.scoreReferenceOnly) continue;
        if (!track.referenceOnly && !track.accompaniment) continue;
        candidates.push_back(track.id);
        menu.addItem(static_cast<int>(candidates.size()),
            track.name + (track.referenceOnly ? " (reference)" : " (accompaniment)"));
    }
    if (candidates.empty())
        for (const auto& track : data.tracks)
        {
            if (track.id == selectedTrackId || track.scoreReferenceOnly) continue;
            candidates.push_back(track.id);
            menu.addItem(static_cast<int>(candidates.size()), track.name);
        }
    if (candidates.empty()) { showError(strings.text("melodyne.noReference")); return; }

    juce::Component::SafePointer<MainComponent> safe(this);
    const auto tunedId = selectedTrackId;
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&pianoRoll),
        [safe, tunedId, candidates](int result)
        {
            if (safe == nullptr || result <= 0 || static_cast<std::size_t>(result) > candidates.size()) return;
            juce::String error;
            if (!safe->project.setTrackReference(tunedId, candidates[static_cast<std::size_t>(result - 1)], error))
            { safe->showError(error.isNotEmpty() ? error : safe->strings.text("melodyne.pairFailed")); return; }
            safe->refreshProjectControls();
        });
}

void MainComponent::alignSelectedNotesToPlayhead()
{
    const auto ids = pianoRoll.selectedNoteIds();
    if (ids.empty()) return;
    PartialCutAlignmentRequest request;
    request.noteIds = ids;
    request.targetStartSeconds = audio.position();
    // Preserve the recording's own internal spacing: this aligns material, it
    // does not re-time every note into a grid.
    request.keepFollowingGap = true;
    const auto plan = planPartialCutAlignment(project, request);
    if (!plan.ready)
    { showError(plan.reason.isNotEmpty() ? plan.reason : strings.text("melodyne.alignFailed")); return; }
    juce::String error;
    if (!applyPartialCutAlignment(project, plan, error))
    { showError(error.isNotEmpty() ? error : strings.text("melodyne.alignBlocked")); return; }
    pianoRoll.refreshFromModel();
    pianoRoll.repaint();
    menuItemsChanged();
}
}
