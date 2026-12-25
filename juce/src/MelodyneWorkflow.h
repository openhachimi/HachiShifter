#pragma once
// Melodyne-style reference + tuned track pairing, and the "drop material in,
// partially cut, then align it" workflow that Melodyne users actually follow.
//
// Reference semantics: a Melodyne user keeps the original performance on one
// track and works a tuned copy on another, so pitch/time comparisons stay
// honest. This header expresses that as a *view* over the existing model: it
// never duplicates audio, never invents a source, and never changes either
// track's stored data.
#include "ProjectModel.h"
#include <optional>
#include <vector>

namespace hachi
{
struct TunedTrackPair
{
    juce::String referenceTrackId; // the untouched performance
    juce::String tunedTrackId;     // the track being tuned
    bool ready = false;
    juce::String reason;
};
// Pairs one reference track with one tuned track. Explicit ids win. Otherwise a
// tuned track pairs with the track whose name it extends (e.g. "x (tuned)" with
// "x"); with nothing resolvable the pair is reported not ready rather than
// guessed.
TunedTrackPair pairTunedWithReference(const ProjectData&, const juce::String& tunedTrackId,
                                      const juce::String& explicitReferenceId = {});

// ---------------------------------------------------------------------------
// Partial-cut alignment ("不完全切割后直接对齐")
// ---------------------------------------------------------------------------
// Dropping audio in and aligning it to a score without splitting every boundary
// is the ordinary Melodyne workflow. The plan below only reports what the shared
// note-move authority would do; it performs no edit, invents no cut and never
// discards the recording's continuity. Callers apply it through the existing
// coupled-selection move transaction, so undo/cold read stay authoritative.
struct PartialCutAlignmentRequest
{
    std::vector<juce::String> noteIds;      // the notes to align
    double targetStartSeconds = 0;          // where the first note must land
    double targetMidi = 0;                  // optional pitch target
    bool movePitch = false;
    bool keepFollowingGap = true;           // preserve the performance's own spacing
};
struct PartialCutAlignmentPlan
{
    bool ready = false;
    juce::String reason;
    double appliedDeltaSeconds = 0;
    int movedNotes = 0;
    // True when the requested alignment would have to break an existing
    // non-trivial source cut or a virtual group to satisfy the target.
    bool blockedByOwnerContract = false;
    juce::StringArray clippedNotes;
    // Exactly the notes this plan moves; applying it never widens the selection.
    std::vector<juce::String> noteIds;
};
// The notes this plan would move, so the apply step cannot widen the scope.
inline const std::vector<juce::String>& noteIdsForMove(const PartialCutAlignmentPlan& plan)
{ return plan.noteIds; }
PartialCutAlignmentPlan planPartialCutAlignment(ProjectModel&, const PartialCutAlignmentRequest&);
// Applies the plan through the model's single move transaction: one undo, no
// new cut, no owner split. Returns false with a reason when the plan is blocked.
bool applyPartialCutAlignment(ProjectModel&, const PartialCutAlignmentPlan&, juce::String& error);
}
