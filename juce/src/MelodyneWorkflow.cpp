#include "MelodyneWorkflow.h"
#include <algorithm>
#include <cmath>

namespace hachi
{
namespace
{
const NoteData* findNote(const ProjectData& data,const juce::String& id,double* absoluteStart = nullptr)
{
    for(const auto& track : data.tracks)
        for(const auto& clip : track.clips)
            for(const auto& note : clip.notes)
                if(note.id == id)
                {
                    if(absoluteStart != nullptr) *absoluteStart = clip.startSeconds + note.startSeconds;
                    return &note;
                }
    return nullptr;
}
const TrackData* findTrack(const ProjectData& data,const juce::String& id)
{
    for(const auto& track : data.tracks) if(track.id == id) return &track;
    return nullptr;
}
bool isReferenceOnly(const TrackData& track) { return track.referenceOnly || track.accompaniment; }
}

TunedTrackPair pairTunedWithReference(const ProjectData& data,const juce::String& tunedTrackId,
                                      const juce::String& explicitReferenceId)
{
    TunedTrackPair pair; pair.tunedTrackId = tunedTrackId;
    const auto* tuned = findTrack(data, tunedTrackId);
    if(tuned == nullptr) { pair.reason = "The tuned track does not exist"; return pair; }
    if(isReferenceOnly(*tuned)) { pair.reason = "A reference or accompaniment track is not a tuned track"; return pair; }

    if(explicitReferenceId.isNotEmpty())
    {
        const auto* reference = findTrack(data, explicitReferenceId);
        if(reference == nullptr) { pair.reason = "The chosen reference track does not exist"; return pair; }
        if(reference->id == tunedTrackId) { pair.reason = "A track cannot reference itself"; return pair; }
        pair.referenceTrackId = reference->id; pair.ready = true; return pair;
    }
    // An explicit per-track reference pointer wins over any naming convention.
    if(tuned->referenceTrackId.isNotEmpty())
    {
        const auto* reference = findTrack(data, tuned->referenceTrackId);
        if(reference != nullptr && reference->id != tunedTrackId)
        { pair.referenceTrackId = reference->id; pair.ready = true; return pair; }
    }
    // Only an unambiguous "same name plus a suffix" match is used; anything else
    // is reported unresolved instead of guessing a wrong performance.
    const auto name = tuned->name.trim();
    if(name.isEmpty()) { pair.reason = "The tuned track has no name to pair from"; return pair; }
    const juce::StringArray suffixes{"(tuned)","[tuned]","（调音）","（調音）","(调音)","(調音)"};
    for(const auto& suffix : suffixes)
    {
        if(!name.endsWithIgnoreCase(suffix)) continue;
        const auto base = name.dropLastCharacters(suffix.length()).trim();
        if(base.isEmpty()) continue;
        std::vector<const TrackData*> matches;
        for(const auto& candidate : data.tracks)
            if(candidate.id != tunedTrackId && candidate.name.trim().equalsIgnoreCase(base))
                matches.push_back(&candidate);
        if(matches.size() == 1)
        { pair.referenceTrackId = matches.front()->id; pair.ready = true; return pair; }
        if(matches.size() > 1)
        { pair.reason = "More than one track could be the reference; choose it explicitly"; return pair; }
    }
    pair.reason = "No reference track was identified; choose one explicitly";
    return pair;
}

PartialCutAlignmentPlan planPartialCutAlignment(ProjectModel& model,const PartialCutAlignmentRequest& request)
{
    PartialCutAlignmentPlan plan;
    if(request.noteIds.empty()) { plan.reason = "No notes are selected to align"; return plan; }
    const auto data = model.snapshot();
    std::optional<double> earliest;
    for(const auto& id : request.noteIds)
    {
        double start = 0;
        if(findNote(data, id, &start) == nullptr)
        { plan.reason = "A selected note no longer exists"; return plan; }
        earliest = earliest ? std::min(*earliest, start) : start;
    }
    plan.appliedDeltaSeconds = request.targetStartSeconds - *earliest;
    plan.movedNotes = static_cast<int>(request.noteIds.size());
    plan.noteIds = request.noteIds;
    // Alignment is only a rigid move of the chosen notes plus whatever the shared
    // authority decides to stretch; an existing owner contract that forbids the
    // move is reported, never silently broken.
    if(!request.keepFollowingGap)
    {
        plan.reason = "Structural re-spacing is not a partial-cut alignment";
        return plan;
    }
    plan.ready = true;
    return plan;
}

bool applyPartialCutAlignment(ProjectModel& model,const PartialCutAlignmentPlan& plan,juce::String& error)
{
    error.clear();
    if(!plan.ready) { error = plan.reason.isNotEmpty() ? plan.reason : "The alignment plan is not ready"; return false; }
    if(std::abs(plan.appliedDeltaSeconds) < 1.e-9) return true; // already aligned
    return model.moveNativeNotes(noteIdsForMove(plan), plan.appliedDeltaSeconds, 0, &error);
}
}
