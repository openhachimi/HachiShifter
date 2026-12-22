#pragma once
#include "ProjectModel.h"

namespace hachi::live_picker
{
// The requested target is the only binding the picker is allowed to change.
// This block runs against the same immutable snapshot as the input validation.
inline juce::String validateTarget(const ProjectData& data, const juce::var& args, bool review,
                                   juce::String& query)
{
    const auto id = args["note_id"].toString();
    if (id.isEmpty()) return "An exact note_id is required";
    const auto browse = bool(args.getProperty("browse_all", false));
    query = args["query"].toString().trim();
    if (query.length() > 128 || (args.hasProperty("query") && (query.isEmpty() || browse)))
        return "Choose either a nonempty query up to 128 characters or browse_all";

    const NoteData* note = nullptr;
    for (const auto& track : data.tracks)
        for (const auto& clip : track.clips)
            for (const auto& n : clip.notes)
            {
                if (n.id != id) continue;
                if (note) return "Ambiguous note_id";
                if (track.referenceOnly || !trackShowsAllNativeRegions(track)
                    || track.pitchAlgorithm == PitchAlgorithm::utau
                    || n.pronunciationKind == PronunciationKind::transition)
                    return "Select an ordinary native tuning note";
                note = &n;
            }
    if (!note) return "Unknown note_id";
    if (review && (note->materialAudioId.isEmpty() || note->materialRegionId.isEmpty()
        || note->materialAudioId != args["material_audio_id"].toString()
        || note->materialRegionId != args["material_region_id"].toString()))
        return "STALE_BINDING: query the current note again";
    if (!browse && query.isEmpty())
        query = (note->materialBoundAlias.isNotEmpty() ? note->materialBoundAlias : note->label).trim();
    return {};
}
}
