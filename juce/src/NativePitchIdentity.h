#pragma once
#include "ProjectModel.h"
#include <algorithm>
#include <cmath>
namespace hachi
{
inline bool nativeTargetIsUnedited(const NoteData& note)
{
    if (note.sourceF0 && note.sourceF0->wasUnpitched)
        return !note.pitchUserAuthored && note.pitchControlPoints.empty() && !note.vibratoEnabled
            && std::none_of(note.contour.begin(), note.contour.end(), [](const auto& p){return p.hasManualTarget;});
    if (note.nativeUnpitched) return true;
    if (!note.sourcePitchMeasured || note.sourceMidiCenter < 0.0f || note.vibratoEnabled
        || std::abs(note.midiNote - note.sourceMidiCenter) > 1.0e-4f) return false;
    if (note.nativeMaterialPitchVersion == 1)
    {
        const auto targets = renderedContourCents(note);
        for (std::size_t i = 0; i < targets.size(); ++i)
            if (note.contour[i].voiced && std::abs(targets[i] - note.contour[i].relativeCents) >= .01f) return false;
        return true;
    }
    return std::all_of(note.contour.begin(), note.contour.end(), [&](const auto& point)
    { return !point.voiced || std::abs(renderedPitchCents(note, point) - point.relativeCents) < .01f; });
}
inline bool nativePitchIsUnedited(const NoteData& note)
{ return !note.sourceF0 && nativeTargetIsUnedited(note); }
inline bool nativeSourcePitchIsKnown(const NoteData& note)
{
    if (note.sourceF0) return true;
    if (note.nativeUnpitched) return true;
    return (note.sourcePitchMeasured && note.sourceMidiCenter >= 0.0f) || (!note.contour.empty()
        && std::none_of(note.contour.begin(), note.contour.end(), [](const auto& p){return p.voiced;}));
}
// Imported timing-only HJM regions temporarily carry a two-point C4 placeholder
// until GAME/FCPE returns. It is display metadata, not a request to resynthesise
// the recording. Be conservative: authored pitch/expressive changes still wait
// for measured F0 and may not take this shortcut.
inline bool nativePendingPitchIsNeutral(const NoteData& note)
{
    if (note.sourceF0) return false;
    return !note.sourcePitchMeasured && note.sourceMidiCenter < 0.f
        && note.nativeSourceStartSeconds >= 0.0
        && note.nativeSourceEndSeconds > note.nativeSourceStartSeconds
        && std::abs(note.midiNote - 60.f) < 1.e-4f
        && std::abs(note.drift - 1.f) < 1.e-4f
        && std::abs(note.modulation - 1.f) < 1.e-4f
        && !note.vibratoEnabled && note.pitchControlPoints.empty()
        && note.contour.size() == 2
        && std::all_of(note.contour.begin(), note.contour.end(), [](const auto& point)
        { return !point.hasManualTarget && point.voiced
            && point.relativeCents == 0.f && point.withoutVibratoCents == 0.f; });
}
}
