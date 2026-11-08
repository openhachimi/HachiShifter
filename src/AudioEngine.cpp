#include "backend/MixedEnvelopeIO.h"
#include "NativeSourceTimeMap.h"
#include "Mld5ContinuousSource.h"
#include "NativePitchIdentity.h"
#include "NativeSharedEnvelope.h"
#include "AudioEngine.h"
#include "NativeSourceEdgePlan.h"
#include "NativeOverlapConnection.h"
#include "NativeVirtualRenderPlan.h"
#include "NativeVirtualWaveformContext.h"
#include "ClipParts.h"
#include "TrackGainEnvelope.h"
#include "StartupLog.h"
#include "backend/MelodyneProvider.h"
#include "backend/DiffSingerRenderer.h"
#include "backend/HifisamplerFlags.h"
#include "I18n.h"
#include <juce_cryptography/juce_cryptography.h>
#include <algorithm>
#include <map>
#include <cmath>
#include <cstring>
#include <limits>
#include <unordered_map>
#include <unordered_set>

namespace hachi
{
namespace
{
double automaticUtauPitchTransitionInset(double leftDuration, double rightDuration)
{
    return std::max(0.002, std::min({ 0.020,
        std::max(0.01, leftDuration) * 0.20,
        std::max(0.01, rightDuration) * 0.20 }));
}

std::optional<std::pair<float, float>> contourAt(const NoteData& note, double localSeconds)
{
    if (note.nativeUnpitched) return std::nullopt;
    if (note.contour.empty()) return std::pair { 0.0f, 0.0f };
    const auto right = std::lower_bound(note.contour.begin(), note.contour.end(), localSeconds,
        [](const PitchPoint& point, double time) { return point.timeSeconds < time; });
    const auto rightIndex = right == note.contour.end()
        ? note.contour.size() - 1 : static_cast<std::size_t>(std::distance(note.contour.begin(), right));
    const auto leftIndex = rightIndex > 0 && note.contour[rightIndex].timeSeconds > localSeconds
        ? rightIndex - 1 : rightIndex;
    const auto& left = note.contour[leftIndex];
    const auto& next = note.contour[rightIndex];
    if (!left.voiced || !next.voiced) return std::nullopt;
    const auto amount = next.timeSeconds > left.timeSeconds
        ? static_cast<float>(juce::jlimit(0.0, 1.0,
            (localSeconds - left.timeSeconds) / (next.timeSeconds - left.timeSeconds))) : 0.0f;
    const auto source = left.relativeCents
        + (next.relativeCents - left.relativeCents) * amount;
    const auto leftTarget = renderedPitchCents(note, left);
    const auto rightTarget = renderedPitchCents(note, next);
    return std::pair { source, leftTarget + (rightTarget - leftTarget) * amount };
}

float amplitudeGainAt(const std::vector<AmplitudeEnvelopePoint>& envelope,
                      double localSeconds, float basePercent = 100.0f)
{
    // The base value scales the whole envelope, and an empty envelope is an
    // implied flat 0 dB line that the base raises just the same.  Everything
    // is done on the linear gain so the -60 dB floor and +12 dB ceiling match
    // the drawn envelope's own clamps.
    const auto factor = juce::jlimit(0.0f, 200.0f, basePercent) / 100.0f;
    const auto apply = [factor](float linearGain)
    {
        if (factor <= 1.0e-6f) return 0.0f;
        const auto scaled = linearGain * factor;
        if (scaled <= 1.0e-4f) return 0.0f;
        return juce::jlimit(0.0f, 3.981072f, scaled); // +12 dB ceiling.
    };
    if (envelope.empty()) return apply(1.0f);
    const auto right = std::lower_bound(envelope.begin(), envelope.end(), localSeconds,
        [](const auto& point, double time) { return point.timeSeconds < time; });
    if (right == envelope.begin())
        return apply(backend::envelopeGainFromDb(right->gainDb));
    if (right == envelope.end())
        return apply(backend::envelopeGainFromDb(envelope.back().gainDb));
    const auto& left = *(right - 1);
    const auto span = right->timeSeconds - left.timeSeconds;
    const auto amount = span > 1.0e-9
        ? static_cast<float>(juce::jlimit(0.0, 1.0,
            (localSeconds - left.timeSeconds) / span)) : 0.0f;
    const auto db = backend::envelopeDbBetween(left.gainDb,right->gainDb,amount,left.linearToNext);
    return apply(backend::envelopeGainFromDb(db));
}

std::pair<float, float> panGains(float pan, bool mono)
{
    pan = juce::jlimit(-1.0f, 1.0f, pan);
    if (mono)
        return { std::sqrt(0.5f * (1.0f - pan)),
                 std::sqrt(0.5f * (1.0f + pan)) };
    // Stereo tracks use a balance law: centre must preserve both source
    // channels at unity instead of applying an unintended -3 dB attenuation.
    return { pan > 0.0f ? std::sqrt(1.0f - pan) : 1.0f,
             pan < 0.0f ? std::sqrt(1.0f + pan) : 1.0f };
}

// holdOwnPitch: a track that allows audio overlap lets a note's audio run on
// past where the next note takes over the shared line.  That overhang is still
// this note's voice: it holds this note's own pitch instead of being bent to
// the next note's (which made overlapping score-material tails unusable).
void applyNativeSharedPitch(backend::Mld5FileRenderRequest& request, const ClipData& clip,
    const SharedPitchLines& lines, double requestOffset = 0.0, bool holdOwnPitch = false)
{
    const auto period = request.framePeriodMs / 1000.0;
    for (std::size_t frame = 0; frame < request.targetMidi.size(); ++frame)
    {
        const bool voiced=request.targetMidi[frame]>0;
        const bool hasIntent=frame<request.mld5TargetMidiIntent.size()&&request.mld5TargetMidiIntent[frame]>0;
        if (!voiced&&!hasIntent) continue; // never fabricate a source voicing mask
        const auto local = std::min(request.targetDurationSeconds, frame * period) - requestOffset;
        for (const auto& note : clip.notes)
        {
            if (local < note.startSeconds - 1.0e-9
                || local > note.startSeconds + note.durationSeconds + 1.0e-9) continue;
            const auto* member = lines.memberFor(note.id);
            if (!member || !member->nativeSharedCurve || !member->renderSharedCurve) continue;
            const auto absoluteTime = clip.startSeconds + local;
            if (member->connectionPitchOnly && std::none_of(member->connectionPitchWindows.begin(),member->connectionPitchWindows.end(),
                [&](const auto& window){return absoluteTime>=window.getStart()-1.0e-9&&absoluteTime<=window.getEnd()+1.0e-9;})) continue;
            auto lineTime = clip.startSeconds + local;
            if (holdOwnPitch && std::isfinite(member->ownTo) && lineTime > member->ownTo) lineTime = member->ownTo;
            const auto target=member->line->midiAt(lineTime)
                + (member->virtualSinglePitch ? 0.f : static_cast<float>(vibratoCentsAt(note,
                    juce::jlimit(0.0, note.durationSeconds, local - note.startSeconds)) / 100.0));
            if(voiced)request.targetMidi[frame]=target;
            if(hasIntent&&target>0)request.mld5TargetMidiIntent[frame]=target;
            break;
        }
    }
}

// joinedStart / joinedEnd say that the clip meets its neighbour there with a
// Melodyne pitch join; see AudioEngine::clipsJoinAt.
backend::Mld5FileRenderRequest makeRenderRequest(const ClipData& clip, const TrackData& track,
                                                  const juce::File& hifiganModelDirectory,
                                                  const backend::OrtExecutionConfig& inference,
                                                  bool joinedStart = false,
                                                  bool joinedEnd = false,
                                                  const SharedPitchLines* sharedLines = nullptr,
                                                  const NativeSharedEnvelopes* sharedEnvelopes = nullptr)
{
    const auto tracePath=juce::SystemStats::getEnvironmentVariable("HACHI_NATIVE_REQUEST_TRACE",{});
    const auto traceStart=tracePath.isNotEmpty()?juce::Time::getMillisecondCounterHiRes():0.;
    const auto trace=[&](const char* stage)
    {
        if(tracePath.isNotEmpty())juce::File(tracePath).appendText(juce::String(stage)+" | clip="+clip.id+" file="+clip.sourceFile.getFileName()+" target="+juce::String(clip.durationSeconds,6)+" notes="+juce::String(int(clip.notes.size()))+" elapsed_ms="+juce::String(juce::Time::getMillisecondCounterHiRes()-traceStart,3)+"\n");
    };
    trace("begin");
    backend::Mld5FileRenderRequest request;
    request.sourceFile = clip.sourceFile;
    request.sourceOffsetSeconds = clip.sourceOffsetSeconds;
    request.sourceDurationSeconds = clip.sourceDurationSeconds > 1.0e-9
        ? clip.sourceDurationSeconds : clip.durationSeconds;
    request.targetDurationSeconds = clip.durationSeconds;
    request.preserveUneditedSource = std::all_of(clip.notes.begin(), clip.notes.end(), [](const auto& note)
    { return nativeSourcePitchIsKnown(note) || nativePendingPitchIsNeutral(note); });
    request.hifiganModelDirectory = hifiganModelDirectory;
    request.inference = inference;
    // The neural decoder fades each edge over 3 ms so that a clip boundary
    // whose phase is unrelated to the next one does not click.  A joined seam
    // is not one of those -- the mixer crossfades it -- and baking a 3 ms fade
    // into both sides of every join dips the level at each of them.  A bare
    // de-click is enough there.
    if (track.pitchAlgorithm == PitchAlgorithm::nsfHifigan)
    {
        if (joinedStart) request.neuralGuardStartSeconds = 0.0005f;
        if (joinedEnd) request.neuralGuardEndSeconds = 0.0005f;
    }
    switch (track.pitchAlgorithm)
    {
        case PitchAlgorithm::nsfHifigan:
            request.pitchBackend = backend::PitchRenderBackend::nsfHifigan;
            break;
        case PitchAlgorithm::mld3:
            request.pitchBackend = backend::PitchRenderBackend::mld3;
            break;
        case PitchAlgorithm::world:
            request.pitchBackend = backend::PitchRenderBackend::world;
            break;
        case PitchAlgorithm::vocalShifter:
            request.pitchBackend = backend::PitchRenderBackend::vslib;
            break;
        case PitchAlgorithm::llsm2:
            request.pitchBackend = backend::PitchRenderBackend::llsm2;
            break;
        case PitchAlgorithm::utau:
        case PitchAlgorithm::mld5:
        default:
            request.pitchBackend = backend::PitchRenderBackend::mld5;
            break;
    }
    request.stretchAlgorithm = static_cast<int>(track.stretchAlgorithm);
    request.normalizeVolume = track.normalizeVolume;
    request.nsfSmoothPitchTransitions = track.nsfSmoothPitchTransitions;
    request.nsfNoiseProtection = track.nsfNoiseProtection;
    request.nsfIncrementalRender = track.nsfNoiseProtection;
    request.mld5SpliceBeforePitch=track.pitchAlgorithm==PitchAlgorithm::mld5&&track.renderOrder==RenderOrder::stretchSpliceThenPitch;
    // Decoding a clip on its own can leave its level below the source's; the
    // phrase-at-a-time order does not have that problem, because the model sees
    // the whole phrase.  The floor was raised in the per-clip order to
    // compensate -- but a splice-first reference never raises it, so per-clip
    // flooring is exactly what pulled a process-then-splice render away from a
    // splice-first bounce (each of many short clips floored independently).
    // Match the reference's behaviour: leave the neural level untouched here.
    request.matchNsfSourceLevel = false;
    for (const auto& point : nativeSourceTimeMap(clip))
        request.timeMap.push_back({ point.targetSeconds, point.sourceSeconds });
    constexpr auto framePeriodSeconds = 0.005;
    request.framePeriodMs = framePeriodSeconds * 1000.0;
    const auto frameCount = std::max(2, static_cast<int>(std::ceil(clip.durationSeconds
                                                                   / framePeriodSeconds)) + 1);
    request.sourceMidi.resize(static_cast<std::size_t>(frameCount), 0.0f);
    request.targetMidi.resize(static_cast<std::size_t>(frameCount), 0.0f);
    if(track.pitchAlgorithm==PitchAlgorithm::mld5){request.mld5SourceMidiHint.assign(std::size_t(frameCount),0.f);request.mld5TargetMidiIntent.assign(std::size_t(frameCount),0.f);}
    request.formantSemitones.resize(static_cast<std::size_t>(frameCount), 0.0f);
    trace("source-clock-ready");
    const auto ownEnvelopes = sharedEnvelopes ? NativeSharedEnvelopes{} : nativeSharedEnvelopes(track);
    trace("shared-envelopes-ready");
    const auto& envelopes = sharedEnvelopes ? *sharedEnvelopes : ownEnvelopes;
    request.noteGain.resize(static_cast<std::size_t>(frameCount), 1.0f);
    request.tension.resize(static_cast<std::size_t>(frameCount), 0.0f);
    request.breath.resize(static_cast<std::size_t>(frameCount), 0.0f);
    request.robustPitchCurve.resize(static_cast<std::size_t>(frameCount), 0.0f);
    for (int frame = 0; frame < frameCount; ++frame)
    {
        const auto time = std::min(clip.durationSeconds, static_cast<double>(frame) * framePeriodSeconds);
        for (std::size_t noteIndex = 0; noteIndex < clip.notes.size(); ++noteIndex)
        {
            const auto& note = clip.notes[noteIndex];
            const auto local = time - note.startSeconds;
            if (local < -1.0e-9 || local > note.durationSeconds + 1.0e-9) continue;
            request.formantSemitones[static_cast<std::size_t>(frame)] = note.formantSemitones;
            const auto clampedLocal = juce::jlimit(0.0, note.durationSeconds, local);
            request.noteGain[static_cast<std::size_t>(frame)] = note.gain
                * (envelopes.contains(note.id) ? backend::envelopeGainFromDb(nativeEnvelopeDbAt(*envelopes.at(note.id).points, clip.startSeconds + time))
                    : amplitudeGainAt(note.amplitudeEnvelope, clampedLocal, note.amplitudeEnvelopeBasePercent))
                * backend::nativeEnvelopeGain(note.nativeEnvelope,clampedLocal,note.durationSeconds);
            request.tension[static_cast<std::size_t>(frame)] = note.tension;
            request.breath[static_cast<std::size_t>(frame)] = note.breath;
            // Keep adjacent robust notes as separate detector regions.  A
            // boolean mask alone lets a slope limiter bridge two valid notes
            // at a hard musical interval and mistakes it for an F0 outlier.
            // Zero remains disabled; positive values identify the owning note.
            request.robustPitchCurve[static_cast<std::size_t>(frame)] =
                note.robustPitchCurve ? static_cast<float>(noteIndex + 1) : 0.0f;
            const auto cents = contourAt(note, clampedLocal);
            const auto sourceCenter = note.sourceMidiCenter >= 0.0f ? note.sourceMidiCenter : note.midiNote;
            if(track.pitchAlgorithm==PitchAlgorithm::mld5&&!note.nativeUnpitched&&note.sourceMidiCenter>=0&&nativeSourcePitchIsKnown(note)
                &&note.nativeRole!=NativeSegmentRole::silence&&note.nativeRole!=NativeSegmentRole::noise&&note.nativeRole!=NativeSegmentRole::breath)
            {
                // Legacy imports conflated missing sparse-property coverage with
                // true UV. Preserve its mask here; merely pass SAME-note intent.
                // Only the source-PCM detector may authorise a render-only repair.
                std::optional<std::pair<float,float>> intent=cents;
                if(!intent)for(const auto& point:note.contour)if(point.voiced&&point.timeSeconds<=clampedLocal+1.e-9)
                    intent=std::pair{point.relativeCents,renderedPitchCents(note,point)};
                if(intent){request.mld5SourceMidiHint[std::size_t(frame)]=sourceCenter+intent->first/100.f;
                    request.mld5TargetMidiIntent[std::size_t(frame)]=note.midiNote+(intent->second+vibratoCentsAt(note,clampedLocal))/100.f;}
            }
            if (!cents) break; // Preserve the analysed unvoiced mask for all existing backends.
            request.sourceMidi[static_cast<std::size_t>(frame)] = sourceCenter + cents->first / 100.0f;
            // Vibrato is a target-pitch edit, not a display-only decoration.
            // Keep it in the common request so NSF-HiFiGAN and every model-free
            // native backend hear exactly what the piano roll draws.
            request.targetMidi[static_cast<std::size_t>(frame)] = note.midiNote
                + (cents->second + vibratoCentsAt(note, clampedLocal)) / 100.0f;
            break;
        }
    }

    trace("frame-controls-ready");
    for (const auto& joinedNote : clip.notes)
    {
        if (!joinedNote.connectedToPrevious || joinedNote.nativeIndependentPitch) continue;
        const NoteData* previousNote = nullptr;
        auto previousEnd = -std::numeric_limits<double>::infinity();
        const auto joinedStart = clip.startSeconds + joinedNote.startSeconds;
        for (const auto& candidateClip : track.clips)
            for (const auto& candidate : candidateClip.notes)
            {
                const auto end = candidateClip.startSeconds + candidate.startSeconds
                    + candidate.durationSeconds;
                if (end <= joinedStart + 0.002
                    && end > previousEnd && candidate.id != joinedNote.id)
                {
                    previousEnd = end;
                    previousNote = &candidate;
                }
            }
        if (previousNote != nullptr && !previousNote->nativeIndependentPitch)
        {
            const auto previousCents = contourAt(*previousNote, previousNote->durationSeconds);
            const auto previousPitch = previousNote->midiNote + (previousCents
                ? (previousCents->second
                    + vibratoCentsAt(*previousNote, previousNote->durationSeconds)) / 100.0f
                : 0.0f);
            const auto joinSeconds = std::min(0.08,
                std::max(0.012, joinedNote.durationSeconds * 0.22));
            const auto firstFrame = juce::jlimit(0, frameCount - 1,
                static_cast<int>(std::llround(joinedNote.startSeconds / framePeriodSeconds)));
            const auto joinFrames = std::min(frameCount - firstFrame,
                std::max(2, static_cast<int>(std::ceil(joinSeconds / framePeriodSeconds))));
            if (joinFrames < 2) continue;
            for (int frame = 0; frame < joinFrames; ++frame)
            {
                auto& target = request.targetMidi[static_cast<std::size_t>(firstFrame + frame)];
                if (!(target > 0.0f)) continue;
                const auto x = static_cast<float>(frame) / static_cast<float>(joinFrames - 1);
                const auto smooth = x * x * (3.0f - 2.0f * x);
                target = previousPitch + (target - previousPitch) * smooth;
            }
        }
    }

    // Native timeline-pitch continuity: where two notes abut on the timeline
    // (not an explicit glide, just neighbours), the per-frame target otherwise
    // steps from the first note's tail pitch to the next note's head pitch in a
    // single frame -- an audible seam in the model backends.  Lay the same short
    // automatic S-transition the UTAU path uses (smoothstep across a small inset
    // either side of the boundary) directly into the target-MIDI line, so the
    // one native pitch line the models read is continuous across the seam.  Only
    // between two voiced sides, so an analysed unvoiced gap is never bridged.
    {
        std::vector<std::size_t> order(clip.notes.size());
        std::iota(order.begin(), order.end(), std::size_t { 0 });
        std::stable_sort(order.begin(), order.end(), [&](auto left, auto right)
        {
            return clip.notes[left].startSeconds < clip.notes[right].startSeconds;
        });
        const auto targetAt = [&](double seconds) -> float
        {
            const auto frame = static_cast<int>(std::llround(seconds / framePeriodSeconds));
            if (frame < 0 || frame >= frameCount) return 0.0f;
            return request.targetMidi[static_cast<std::size_t>(frame)];
        };
        for (std::size_t position = 1; position < order.size(); ++position)
        {
            const auto& previous = clip.notes[order[position - 1]];
            const auto& next = clip.notes[order[position]];
            // Measured F0 already contains the recording's own transition.
            // An analysis boundary must never introduce a target-pitch edit.
            if (nativePitchIsUnedited(previous) && nativePitchIsUnedited(next)) continue;
            // Explicit source-pitch restoration excludes artificial boundary bends.
            if (!previous.utauAutoPitchTransition || !next.utauAutoPitchTransition) continue;
            const auto previousEnd = previous.startSeconds + previous.durationSeconds;
            if (std::abs(previousEnd - next.startSeconds) > 0.002) continue;
            // An explicit connection already glided this seam above.
            if (next.connectedToPrevious) continue;
            const auto inset = automaticUtauPitchTransitionInset(
                previous.durationSeconds, next.durationSeconds);
            const auto startSeconds = previousEnd - inset;
            const auto endSeconds = next.startSeconds + inset;
            const auto startPitch = targetAt(startSeconds - framePeriodSeconds * 0.0);
            const auto endPitch = targetAt(endSeconds);
            // Both sides must be voiced (a real target); 0 marks unvoiced.
            if (!(startPitch > 0.0f) || !(endPitch > 0.0f)) continue;
            const auto firstFrame = juce::jlimit(0, frameCount - 1,
                static_cast<int>(std::llround(startSeconds / framePeriodSeconds)));
            const auto lastFrame = juce::jlimit(0, frameCount - 1,
                static_cast<int>(std::llround(endSeconds / framePeriodSeconds)));
            if (lastFrame - firstFrame < 2) continue;
            for (int frame = firstFrame; frame <= lastFrame; ++frame)
            {
                auto& target = request.targetMidi[static_cast<std::size_t>(frame)];
                if (!(target > 0.0f)) continue; // never fabricate over unvoiced
                const auto x = static_cast<float>(frame - firstFrame)
                    / static_cast<float>(lastFrame - firstFrame);
                const auto smooth = x * x * (3.0f - 2.0f * x);
                target = startPitch + (endPitch - startPitch) * smooth;
            }
        }
    }
    trace("adjacent-controls-ready");
    const auto localLines = sharedLines ? SharedPitchLines{} : sharedPitchLines(track);
    trace("shared-lines-ready");
    applyNativeSharedPitch(request, clip, sharedLines ? *sharedLines : localLines, 0.0, track.allowNativeAudioOverlap);
    for(std::size_t i=0;i<request.mld5TargetMidiIntent.size();++i)if(request.targetMidi[i]>0)request.mld5TargetMidiIntent[i]=request.targetMidi[i];
    trace("done");
    return request;
}

// One request covering a whole glide chain: the clips' time maps stitched
// end to end into one map, and one pitch line with every seam glided so the
// single decode never meets a hard F0 step inside the phrase.
}

backend::Mld5FileRenderRequest AudioEngine::mergedRequestFor(
    const std::vector<const ClipData*>& group, const TrackData& track,
    const juce::File& hifiganModelDirectory,
    const backend::OrtExecutionConfig& inference,
    std::optional<bool> legacyUvCarrier, bool skipSharedPitch,
    const SharedPitchLines* sharedLines)
{
    const bool useLegacyUvCarrier = legacyUvCarrier.value_or(!track.nsfNoiseProtection);
    backend::Mld5FileRenderRequest request;
    request.sourceFile = group.front()->sourceFile;
    auto sourceStart = std::numeric_limits<double>::max();
    auto sourceEnd = 0.0;
    std::vector<double> targetOffsets;
    targetOffsets.reserve(group.size());
    auto targetDuration = 0.0;
    for (const auto* clip : group)
    {
        targetOffsets.push_back(targetDuration);
        targetDuration += clip->durationSeconds;
        sourceStart = std::min(sourceStart, clip->sourceOffsetSeconds);
        sourceEnd = std::max(sourceEnd, clip->sourceOffsetSeconds + clip->sourceDurationSeconds);
    }
    request.sourceOffsetSeconds = sourceStart;
    request.sourceDurationSeconds = std::max(1.0e-6, sourceEnd - sourceStart);
    request.targetDurationSeconds = targetDuration;
    request.preserveUneditedSource = std::all_of(group.begin(), group.end(), [](const auto* clip)
    {return std::all_of(clip->notes.begin(), clip->notes.end(), nativeSourcePitchIsKnown);});
    request.hifiganModelDirectory = hifiganModelDirectory;
    request.inference = inference;
    request.pitchBackend = backend::PitchRenderBackend::nsfHifigan;
    request.stretchAlgorithm = static_cast<int>(track.stretchAlgorithm);
    request.normalizeVolume = track.normalizeVolume;
    request.nsfSmoothPitchTransitions = track.nsfSmoothPitchTransitions;
    request.nsfNoiseProtection = track.nsfNoiseProtection;
    request.nsfIncrementalRender = track.nsfNoiseProtection;
    request.isGlideMerged = true;
    // The variable-hop paths read the two sides of a source discontinuity in
    // order, choosing the old source before a seam and the new one after it,
    // so their anchors must not be sorted together across the seam.
    const auto preserveSourceSeams = track.stretchAlgorithm == StretchAlgorithm::variableMelHop
        || track.stretchAlgorithm == StretchAlgorithm::nsfShiftThenSplice
        || track.stretchAlgorithm == StretchAlgorithm::hifiShifterMel
        || track.stretchAlgorithm == StretchAlgorithm::wcsNonLoop;

    for (std::size_t index = 0; index < group.size(); ++index)
    {
        const auto& clip = *group[index];
        const auto targetOffset = targetOffsets[index];
        const auto sourceOffset = clip.sourceOffsetSeconds - sourceStart;
        std::vector<backend::TimeMapPoint> localAnchors;
        if (!clip.sourceTimeMap.empty())
        {
            for (const auto& point : clip.sourceTimeMap)
                localAnchors.push_back({
                    juce::jlimit(0.0, clip.durationSeconds, point.targetSeconds),
                    juce::jlimit(0.0, clip.sourceDurationSeconds, point.sourceSeconds) });
        }
        else
        {
            for (const auto& note : clip.notes)
            {
                const auto noteStart = juce::jlimit(0.0, clip.durationSeconds, note.startSeconds);
                const auto srcStart = clip.durationSeconds > 1.0e-9
                    ? noteStart / clip.durationSeconds * clip.sourceDurationSeconds : 0.0;
                localAnchors.push_back({ noteStart, srcStart });
                if (note.consonantSeconds <= 1.0e-6 || note.attackSpeed <= 1.0e-6f) continue;
                const auto targetAttack = juce::jlimit(noteStart, clip.durationSeconds,
                    noteStart + note.consonantSeconds);
                const auto sourceAttack = juce::jlimit(srcStart, clip.sourceDurationSeconds,
                    srcStart + note.consonantSeconds * static_cast<double>(note.attackSpeed));
                localAnchors.push_back({ targetAttack, sourceAttack });
            }
        }
        localAnchors.push_back({ 0.0, 0.0 });
        localAnchors.push_back({ clip.durationSeconds, clip.sourceDurationSeconds });
        std::stable_sort(localAnchors.begin(), localAnchors.end(),
                         [](const auto& left, const auto& right)
        {
            if (std::abs(left.targetSeconds - right.targetSeconds) > 1.0e-9)
                return left.targetSeconds < right.targetSeconds;
            return left.sourceSeconds < right.sourceSeconds;
        });
        std::vector<backend::TimeMapPoint> localMap;
        for (const auto& anchor : localAnchors)
        {
            if (localMap.empty())
            {
                localMap.push_back(anchor);
                continue;
            }
            auto& previous = localMap.back();
            if (std::abs(anchor.targetSeconds - previous.targetSeconds) <= 1.0e-7)
            {
                previous.sourceSeconds = std::max(previous.sourceSeconds, anchor.sourceSeconds);
                continue;
            }
            if (anchor.sourceSeconds > previous.sourceSeconds + 1.0e-7)
                localMap.push_back(anchor);
        }
        for (const auto& anchor : localMap)
        {
            const backend::TimeMapPoint mapped {
                targetOffset + anchor.targetSeconds,
                sourceOffset + anchor.sourceSeconds
            };
            if (!request.timeMap.empty()
                && std::abs(mapped.targetSeconds - request.timeMap.back().targetSeconds) <= 1.0e-7
                && std::abs(mapped.sourceSeconds - request.timeMap.back().sourceSeconds) <= 1.0e-7)
                continue;
            request.timeMap.push_back(mapped);
        }
    }
    if (!preserveSourceSeams)
    {
        auto anchors = std::move(request.timeMap);
        request.timeMap.clear();
        std::stable_sort(anchors.begin(), anchors.end(), [](const auto& left, const auto& right)
        {
            if (std::abs(left.targetSeconds - right.targetSeconds) > 1.0e-9)
                return left.targetSeconds < right.targetSeconds;
            return left.sourceSeconds < right.sourceSeconds;
        });
        for (const auto& anchor : anchors)
        {
            if (request.timeMap.empty())
            {
                request.timeMap.push_back(anchor);
                continue;
            }
            auto& previous = request.timeMap.back();
            if (std::abs(anchor.targetSeconds - previous.targetSeconds) <= 1.0e-7)
            {
                previous.sourceSeconds = std::max(previous.sourceSeconds, anchor.sourceSeconds);
                continue;
            }
            if (anchor.sourceSeconds > previous.sourceSeconds + 1.0e-7)
                request.timeMap.push_back(anchor);
        }
    }
    if (request.timeMap.empty() || request.timeMap.back().targetSeconds < targetDuration - 1.0e-7)
        request.timeMap.push_back({ targetDuration, sourceEnd - sourceStart });

    constexpr auto framePeriodSeconds = 0.005;
    request.framePeriodMs = framePeriodSeconds * 1000.0;
    const auto frameCount = std::max(2, static_cast<int>(
        std::ceil(targetDuration / framePeriodSeconds)) + 1);
    request.sourceMidi.assign(static_cast<std::size_t>(frameCount), 0.0f);
    request.targetMidi.assign(static_cast<std::size_t>(frameCount), 0.0f);
    request.formantSemitones.assign(static_cast<std::size_t>(frameCount), 0.0f);
    const auto envelopes = nativeSharedEnvelopes(track);
    request.noteGain.assign(static_cast<std::size_t>(frameCount), 1.0f);
    request.tension.assign(static_cast<std::size_t>(frameCount), 0.0f);
    request.breath.assign(static_cast<std::size_t>(frameCount), 0.0f);
    request.robustPitchCurve.assign(static_cast<std::size_t>(frameCount), 0.0f);
    auto lastSourceMidi = 0.0f;
    auto lastTargetMidi = 0.0f;
    for (int frame = 0; frame < frameCount; ++frame)
    {
        const auto time = std::min(targetDuration, static_cast<double>(frame) * framePeriodSeconds);
        std::size_t index = 0;
        while (index + 1 < group.size() && targetOffsets[index + 1] <= time) ++index;
        const auto& clip = *group[index];
        const auto local = time - targetOffsets[index];
        for (const auto& note : clip.notes)
        {
            const auto noteLocal = local - note.startSeconds;
            if (noteLocal < -1.0e-9 || noteLocal > note.durationSeconds + 1.0e-9) continue;
            request.formantSemitones[static_cast<std::size_t>(frame)] = note.formantSemitones;
            const auto clampedLocal = juce::jlimit(0.0, note.durationSeconds, noteLocal);
            request.noteGain[static_cast<std::size_t>(frame)] = note.gain
                * (envelopes.contains(note.id) ? backend::envelopeGainFromDb(nativeEnvelopeDbAt(*envelopes.at(note.id).points, clip.startSeconds + local))
                    : amplitudeGainAt(note.amplitudeEnvelope, clampedLocal, note.amplitudeEnvelopeBasePercent))
                * backend::nativeEnvelopeGain(note.nativeEnvelope,clampedLocal,note.durationSeconds);
            request.tension[static_cast<std::size_t>(frame)] = note.tension;
            request.breath[static_cast<std::size_t>(frame)] = note.breath;
            request.robustPitchCurve[static_cast<std::size_t>(frame)] =
                note.robustPitchCurve ? static_cast<float>(index + 1) : 0.0f;
            const auto cents = contourAt(note, clampedLocal);
            // Noise protection uses a true UV mask; the unprotected legacy
            // decoder keeps its previous voiced carrier, as old projects did.
            // Explicit native unpitched/muted regions must remain zero in both.
            if (!cents)
            {
                if (useLegacyUvCarrier && !note.nativeUnpitched)
                {
                    if (lastSourceMidi > 0.0f)
                    {
                        request.sourceMidi[static_cast<std::size_t>(frame)] = lastSourceMidi;
                        request.targetMidi[static_cast<std::size_t>(frame)] = lastTargetMidi;
                    }
                    continue;
                }
                break;
            }
            const auto sourceCenter = note.sourceMidiCenter >= 0.0f
                ? note.sourceMidiCenter : note.midiNote;
            lastSourceMidi = sourceCenter + cents->first / 100.0f;
            lastTargetMidi = note.midiNote
                + (cents->second + vibratoCentsAt(note, clampedLocal)) / 100.0f;
            request.sourceMidi[static_cast<std::size_t>(frame)] = lastSourceMidi;
            request.targetMidi[static_cast<std::size_t>(frame)] = lastTargetMidi;
            break;
        }
    }
    // Glide each seam out of the previous clip's tail pitch, so the one decode
    // never sees the step that splicing two independent renders would leave.
    for (std::size_t index = 1; index < group.size(); ++index)
    {
        const auto& previousClip = *group[index - 1];
        const auto& nextClip = *group[index];
        if ((!previousClip.notes.empty() && previousClip.notes.back().nativeIndependentPitch)
            || (!nextClip.notes.empty() && nextClip.notes.front().nativeIndependentPitch)) continue;
        auto previousPitch = previousClip.notes.empty()
            ? 0.0 : static_cast<double>(previousClip.notes.back().midiNote);
        if (!previousClip.notes.empty())
        {
            const auto& note = previousClip.notes.back();
            const auto cents = contourAt(note, note.durationSeconds);
            previousPitch = note.midiNote + (cents
                ? (cents->second + vibratoCentsAt(note, note.durationSeconds)) / 100.0f
                : 0.0f);
        }
        const auto joinSeconds = std::min(0.08, std::max(0.012, nextClip.durationSeconds * 0.22));
        const auto firstFrame = juce::jlimit(0, frameCount - 1,
            static_cast<int>(std::llround(targetOffsets[index] / framePeriodSeconds)));
        const auto joinFrames = std::min(frameCount - firstFrame,
            std::max(2, static_cast<int>(std::ceil(joinSeconds / framePeriodSeconds))));
        if (joinFrames < 2) continue;
        for (int frame = 0; frame < joinFrames; ++frame)
        {
            auto& target = request.targetMidi[static_cast<std::size_t>(firstFrame + frame)];
            if (!(target > 0.0f)) continue;
            const auto x = static_cast<float>(frame) / static_cast<float>(joinFrames - 1);
            const auto smooth = x * x * (3.0f - 2.0f * x);
            target = static_cast<float>(previousPitch + (target - previousPitch) * smooth);
        }
    }
    if (!skipSharedPitch)
    {
        const auto localLines = sharedLines ? SharedPitchLines{} : sharedPitchLines(track);
        const auto& lines = sharedLines ? *sharedLines : localLines;
        for (std::size_t index = 0; index < group.size(); ++index)
            applyNativeSharedPitch(request, *group[index], lines, targetOffsets[index]);
    }
    return request;
}

namespace
{
// Everything about one note that decides how it is rendered.  Written by
// the cache key, and hashed by the waveform display to ask whether the note
// under a drawn waveform is still the note that produced it -- one list, so
// the two can never disagree about what counts as an edit.
void writeNoteRenderFields(juce::MemoryOutputStream& stream, const NoteData& note,
                           bool withAmplitudeEnvelope = true,double startOriginSeconds=0)
{
    // Optional semantic intent: legacy false writes NO new bytes, preserving
    // accepted project/cache keys exactly. True changes the playable domain.
    if(note.pitchSupportAuthored)stream.writeString("pitch-support-authored-v1");
    if(note.nativeScoreMaterialAligned)stream.writeString("native-score-material-aligned-v1");
    if(withAmplitudeEnvelope&&note.nativeAmplitudeEnvelopeIndependent)
        stream.writeString("native-independent-amplitude-envelope-v1");
    const auto label = note.label.toUTF8();
    stream.write(label.getAddress(), label.sizeInBytes());
    const auto flags = note.utauFlags.toUTF8();
    stream.write(flags.getAddress(), flags.sizeInBytes());
    stream.writeInt(note.utauConsonantVelocity);
    stream.writeBool(note.utauPreutteranceOverrideEnabled);
    stream.writeDouble(note.utauPreutteranceSeconds);
    stream.writeBool(note.utauOverlapOverrideEnabled);
    stream.writeDouble(note.utauOverlapSeconds);
    stream.writeDouble(note.utauStpSeconds);
    stream.writeDouble(note.utauModulationPercent);
    // A note's own oto decides what it sounds, so it is part of what counts as
    // an edit -- for the render cache and for the waveform drawn under it.
    stream.writeBool(note.utauOto.enabled);
    stream.writeDouble(note.utauOto.offsetMs);
    stream.writeDouble(note.utauOto.consonantMs);
    stream.writeDouble(note.utauOto.cutoffMs);
    stream.writeDouble(note.utauOto.preutteranceMs);
    stream.writeDouble(note.utauOto.overlapMs);
    stream.writeDouble(note.utauOto.onsetMs);
    stream.writeDouble(note.utauOto.glideMs);
    stream.writeDouble(note.utauOto.nucleusMs);
    stream.writeBool(note.utauOto.hasRegions);
    stream.writeString(note.utauOto.classes);
    stream.writeBool(note.vibratoEnabled);
    stream.writeDouble(note.vibratoLengthPercent);
    stream.writeDouble(note.vibratoCycleMs);
    stream.writeDouble(note.vibratoDepthCents);
    stream.writeDouble(note.vibratoFadeInPercent);
    stream.writeDouble(note.vibratoFadeOutPercent);
    stream.writeDouble(note.vibratoPhasePercent);
    stream.writeDouble(note.vibratoOffsetPercent);
    stream.writeDouble(note.vibratoEndPercent);
    stream.writeDouble(note.vibratoReferenceDurationSeconds);
    stream.writeDouble(note.vibratoTimeOffsetSeconds);
    stream.writeBool(note.utauFlagSplit);
    stream.writeBool(note.utauFlagCurveEnabled);
    for (const auto& curve : note.utauFlagCurves)
    {
        if (curve.flag.startsWith("DS:AUTO:")) continue;
        stream.writeString(curve.flag);
        for (const auto& point : curve.points)
        {
            stream.writeDouble(point.timeSeconds);
            stream.writeDouble(point.value);
            stream.writeInt(static_cast<int>(point.shape));
            for (const auto handle : { point.bezierX1, point.bezierY1,
                                       point.bezierX2, point.bezierY2 })
                stream.writeFloat(handle);
        }
    }
    stream.writeBool(note.utauSplice);
    stream.writeBool(note.utauAutoPitchTransition);
    stream.writeBool(note.nativeIndependentPitch);
    stream.writeBool(note.nativeUnpitched);
    stream.writeBool(note.nativePitchHandlesPlaced);
    for (const auto& text : { note.utauRegionFlags1, note.utauRegionFlags2,
                              note.utauRegionFlags3, note.utauRegionFlags4 })
    {
        const auto raw = text.toUTF8();
        stream.write(raw.getAddress(), raw.sizeInBytes());
    }
    stream.writeBool(note.utauJieSplitSet);
    if(!note.cvvcBoundaries.empty()){stream.writeString("cvvc-boundaries-v1");
        stream.writeString(juce::JSON::toString(backend::cvvcBoundariesToVar(note.cvvcBoundaries),true,17));}
    stream.writeDouble(note.utauJieSplit1);
    stream.writeDouble(note.utauJieSplit2);
    stream.writeDouble(note.utauJieSplit3);
    stream.writeDouble(startOriginSeconds==0?note.startSeconds:note.startSeconds+startOriginSeconds);
    stream.writeDouble(note.durationSeconds);
    stream.writeFloat(note.midiNote);
    stream.writeFloat(note.sourceMidiCenter);
    stream.writeBool(note.sourcePitchMeasured);
    stream.writeString(note.diffSingerTiming);
    stream.writeString(note.diffSingerPronunciation);
    stream.writeDouble(note.consonantSeconds);
    stream.writeFloat(note.attackSpeed);
    stream.writeByte(static_cast<char>(note.robustPitchCurve ? 1 : 0));
    stream.writeByte(static_cast<char>(note.connectedToPrevious ? 1 : 0));
    stream.writeByte(static_cast<char>(note.connectedToNext ? 1 : 0));
    stream.writeFloat(note.modulation);
    stream.writeFloat(note.drift);
    stream.writeFloat(note.tension);
    stream.writeFloat(note.breath);
    stream.writeFloat(note.formantSemitones);
    stream.writeFloat(note.gain);
    if (withAmplitudeEnvelope)
    {
        stream.writeFloat(note.amplitudeEnvelopeBasePercent);
        stream.writeString(juce::JSON::toString(backend::nativeEnvelopeToVar(note.nativeEnvelope),true,17));
        stream.writeInt(note.utauTailFadeMode);
        stream.writeString(backend::mixedEnvelopeText(note.utauTailFade));
        stream.writeString(backend::mixedEnvelopeText(note.utauTailFade.head));
        if(note.utauTailFadeMode!=0)stream.writeString("oto-single-tail-v2");
        stream.writeDouble(note.utauTailFade.startFraction);
        stream.writeDouble(note.utauTailFade.endFraction);
        stream.writeDouble(note.utauTailFade.startGain);
        stream.writeDouble(note.utauTailFade.endGain);
        stream.writeDouble(note.utauTailFade.curvePower);
        stream.writeInt(note.utauTailFade.head.mode);
        stream.writeDouble(note.utauTailFade.head.startFraction);
        stream.writeDouble(note.utauTailFade.head.endFraction);
        stream.writeDouble(note.utauTailFade.head.startGain);
        stream.writeDouble(note.utauTailFade.head.endGain);
        stream.writeDouble(note.utauTailFade.head.curvePower);
        stream.writeBool(note.utauTailFade.head.customCurve);
        stream.writeDouble(note.utauTailFade.head.control1Time);
        stream.writeDouble(note.utauTailFade.head.control1Progress);
        stream.writeDouble(note.utauTailFade.head.control2Time);
        stream.writeDouble(note.utauTailFade.head.control2Progress);
    stream.writeBool(note.utauTailFade.customCurve);
    stream.writeDouble(note.utauTailFade.control1Time);
    stream.writeDouble(note.utauTailFade.control1Progress);
    stream.writeDouble(note.utauTailFade.control2Time);
    stream.writeDouble(note.utauTailFade.control2Progress);
        stream.writeInt64(static_cast<juce::int64>(note.amplitudeEnvelope.size()));
        for (const auto& point : note.amplitudeEnvelope)
        {
            stream.writeDouble(point.timeSeconds);
            stream.writeFloat(point.gainDb);
            stream.writeBool(point.linearToNext);
            stream.writeBool(point.nativeSeamAnchor);
        }
    }
    for (const auto& [part, curves] : note.cvvcEnvelopes)
        for (const auto& [key, points] : curves)
        {
            if (key.isEmpty() && !withAmplitudeEnvelope) continue;
            stream.writeString("cvvc-envelope-v1"); stream.writeInt(part); stream.writeString(key);
            stream.writeInt(static_cast<int>(points.size()));
            for (const auto& point : points)
            {
                stream.writeDouble(point.position); stream.writeFloat(point.value); stream.writeBool(point.linear);
                stream.writeBool(point.bezier.has_value());
                if(point.bezier){stream.writeDouble(point.bezier->control1Time);stream.writeDouble(point.bezier->control1Progress);
                    stream.writeDouble(point.bezier->control2Time);stream.writeDouble(point.bezier->control2Progress);}
            }
        }
    for (const auto& point : note.contour)
    {
        stream.writeDouble(point.timeSeconds);
        stream.writeFloat(point.relativeCents);
        stream.writeFloat(point.withoutVibratoCents);
        stream.writeByte(static_cast<char>(point.voiced ? 1 : 0));
        stream.writeFloat(point.manualTargetCents);
        stream.writeByte(static_cast<char>(point.hasManualTarget ? 1 : 0));
    }
    if (!note.diffSingerPitchOffset.empty())
    {
        stream.writeString("DS pitch offset");
        stream.writeInt64(static_cast<juce::int64>(note.diffSingerPitchOffset.size()));
        for (const auto& point : note.diffSingerPitchOffset)
        { stream.writeDouble(point.timeSeconds);stream.writeFloat(point.targetMidi); }
    }
    stream.writeInt64(static_cast<juce::int64>(note.pitchControlPoints.size()));
    for (const auto& point : note.pitchControlPoints)
    {
        stream.writeDouble(point.timeSeconds);
        stream.writeFloat(point.targetMidi);
        stream.writeInt(static_cast<int>(point.shape));
        stream.writeFloat(point.bezierX1);
        stream.writeFloat(point.bezierY1);
        stream.writeFloat(point.bezierX2);
        stream.writeFloat(point.bezierY2);
        if (point.highPrecisionBezier) stream.writeString("cropped-bezier-double-v1");
    }
}

// The note as the cache key sees it, in one number.  Two notes with the same
// value render the same audio, which is what lets a drawn waveform be checked
// against the note still under it.
std::uint64_t noteRenderHash(const NoteData& note)
{
    return AudioEngine::utauNoteRenderHash(note);
}

std::uint64_t noteRenderHashImpl(const NoteData& note, bool withAmplitudeEnvelope = true)
{
    juce::MemoryOutputStream stream;
    writeNoteRenderFields(stream, note, withAmplitudeEnvelope);
    // FNV-1a: no dependency, and collisions here cost a waveform that is drawn
    // when it should not be, not audio that is wrong.
    std::uint64_t hash = 1469598103934665603ull;
    const auto* bytes = static_cast<const unsigned char*>(stream.getData());
    for (std::size_t index = 0; index < stream.getDataSize(); ++index)
    {
        hash ^= bytes[index];
        hash *= 1099511628211ull;
    }
    return hash;
}

std::string voicebankRenderStamp(const TrackData& track)
{
    juce::MemoryOutputStream stream;
    if (trackUsesVoicebankSynthesis(track) && track.voicebankDirectory.isDirectory())
    {
        juce::Array<juce::File> otoFiles;
        track.voicebankDirectory.findChildFiles(
            otoFiles, juce::File::findFiles, true, "*");
        otoFiles.removeIf([](const juce::File& file)
        {
            const auto name = file.getFileName();
            return !name.equalsIgnoreCase("oto.ini")
                && !name.equalsIgnoreCase("oto.jie.ini")
                && !name.equalsIgnoreCase("oto4.ini")
                && !name.equalsIgnoreCase("otomou.ini")
                && !name.equalsIgnoreCase("presamp.ini")
                && !name.equalsIgnoreCase("prefix.map")
                && !file.hasFileExtension("yaml;json;onnx;emb;txt;wav;flac;aif;aiff");
        });
        otoFiles.sort();
        for (const auto& file : otoFiles)
        {
            const auto relative = file.getRelativePathFrom(
                track.voicebankDirectory).toUTF8();
            stream.write(relative.getAddress(), relative.sizeInBytes());
            stream.writeInt64(file.getLastModificationTime().toMilliseconds());
            stream.writeInt64(file.getSize());
        }
    }
    return std::string(static_cast<const char*>(stream.getData()), stream.getDataSize());
}

void writeNativePitchContext(juce::MemoryOutputStream& stream, const ClipData& clip, const TrackData& track)
{
    if (!trackShowsAllNativeRegions(track)) return;
    stream.writeString("native-shared-pitch-envelope-131");
    // Overhanging tails use a different target curve when overlap is enabled.
    // Both render keys and waveform identities consume this shared context.
    stream.writeBool(track.allowNativeAudioOverlap);
    const auto group = clip.nativePitchGroupId.isNotEmpty() ? clip.nativePitchGroupId : clip.id;
    std::vector<NoteData> notes;
    // Expanding a parent copies all its parts, notes and contours.  Called for
    // every clip, that made each rebuild O(N^2) copies on the message thread
    // (seconds per edit on a 700-clip import).  The group of each expanded
    // part is known from the parent alone, so skip parents that cannot match.
    const auto mayContribute = [&](const ClipData& parent)
    {
        if (parent.parts.empty())
            return (parent.nativePitchGroupId.isNotEmpty() ? parent.nativePitchGroupId : parent.id) == group;
        return std::any_of(parent.parts.begin(), parent.parts.end(), [&](const ClipData& part)
        {
            return (part.nativePitchGroupId.isNotEmpty() ? part.nativePitchGroupId
                : parent.nativeAudioLinked ? parent.id : parent.id + ":" + part.id) == group;
        });
    };
    for (const auto& parent : track.clips)
        if (mayContribute(parent))
        for (const auto& part : expandedClipParts(parent))
        {
            const auto otherGroup = part.nativePitchGroupId.isNotEmpty() ? part.nativePitchGroupId
                : parent.nativeAudioLinked ? parent.id : part.id;
            if (otherGroup != group) continue;
            for (auto note : part.notes)
            {
                note.startSeconds += part.startSeconds;
                notes.push_back(std::move(note));
            }
        }
    std::stable_sort(notes.begin(), notes.end(), [](const auto& a, const auto& b)
    { return a.startSeconds == b.startSeconds ? a.id < b.id : a.startSeconds < b.startSeconds; });
    stream.writeInt64(static_cast<juce::int64>(notes.size()));
    for (const auto& note : notes) writeNoteRenderFields(stream, note);
}

backend::RequestedVoicebankFamily requestedVoicebankFamily(const TrackData& track)
{
    if (!trackUsesVoicebankSynthesis(track)) return backend::RequestedVoicebankFamily::legacyAuto;
    return trackIsDiffSinger(track) ? backend::RequestedVoicebankFamily::diffSinger
        : backend::RequestedVoicebankFamily::utau;
}

// MLD5 renders a whole source session, so each clip's cache identity depends on
// every clip cut from the same recording.  Writing that session verbatim into
// every clip key made each key O(session) bytes and building all keys O(N^2):
// a 745-clip Melodyne import (526 clips from one MP3) built GBs of key strings
// (4.5 GB peak) before rendering anything.  The session is now reduced to a
// SHA-256 once per (track, source) per rebuild; the key stays content-exact.
struct Mld5SessionDigest { juce::MemoryBlock digest; double origin = 0.0; };
using Mld5SessionDigestMemo = std::unordered_map<std::string, Mld5SessionDigest>;
Mld5SessionDigestMemo*& activeMld5SessionDigestMemo()
{
    static thread_local Mld5SessionDigestMemo* memo = nullptr;
    return memo;
}
struct Mld5SessionDigestScope
{
    Mld5SessionDigestScope() { if (activeMld5SessionDigestMemo() == nullptr) { activeMld5SessionDigestMemo() = &memo; owner = true; } }
    ~Mld5SessionDigestScope() { if (owner) activeMld5SessionDigestMemo() = nullptr; }
    Mld5SessionDigestScope(const Mld5SessionDigestScope&) = delete;
    Mld5SessionDigestScope& operator=(const Mld5SessionDigestScope&) = delete;
    Mld5SessionDigestMemo memo;
    bool owner = false;
};

Mld5SessionDigest computeMld5SourceSessionDigest(const TrackData& track, const juce::File& source)
{
    std::vector<ClipData> owners;
    for(const auto& parent:track.clips)for(auto& owner:expandedClipParts(parent))if(owner.sourceFile==source)owners.push_back(std::move(owner));
    Mld5SessionDigest result;
    if(!owners.empty())
    {
        result.origin=owners.front().startSeconds;
        for(const auto& owner:owners)result.origin=std::min(result.origin,owner.startSeconds);
    }
    juce::MemoryOutputStream stream;
    for(const auto& owner:owners)
    {
        stream.writeString(owner.id);stream.writeString(owner.materialSourceUsageGroupId);stream.writeBool(owner.muted);
        stream.writeDouble(owner.startSeconds-result.origin);stream.writeDouble(owner.durationSeconds);stream.writeDouble(owner.sourceOffsetSeconds);stream.writeDouble(owner.sourceDurationSeconds);
        stream.writeDouble(owner.fadeInSeconds);stream.writeDouble(owner.fadeOutSeconds);stream.writeDouble(owner.crossfadeInSeconds);stream.writeDouble(owner.crossfadeOutSeconds);
        for(const auto& p:owner.sourceTimeMap){stream.writeDouble(p.targetSeconds);stream.writeDouble(p.sourceSeconds);}
        for(const auto& note:owner.notes)writeNoteRenderFields(stream,note);
    }
    const juce::SHA256 sha(stream.getData(),stream.getDataSize());
    result.digest=sha.getRawData();
    return result;
}

// Memo identity inside one rebuild: the track object and a cheap structural
// fingerprint.  Contents cannot change during a rebuild; the fingerprint only
// guards against a temporary copy being re-created at the same address.
std::string mld5SessionMemoKey(const TrackData& track, const juce::File& source)
{
    std::uint64_t h=1469598103934665603ull;
    const auto mix=[&](std::uint64_t v){h^=v+0x9e3779b97f4a7c15ull+(h<<6)+(h>>2);};
    const auto mixDouble=[&](double v){std::uint64_t bits=0;std::memcpy(&bits,&v,sizeof bits);mix(bits);};
    for(const auto& clip:track.clips)
    {
        mix(static_cast<std::uint64_t>(clip.id.hashCode64()));mixDouble(clip.startSeconds);mixDouble(clip.durationSeconds);
        mixDouble(clip.sourceOffsetSeconds);mixDouble(clip.sourceDurationSeconds);mix(clip.muted?1u:0u);
        mix(clip.parts.size());mix(clip.sourceTimeMap.size());mix(clip.notes.size());
        for(const auto& note:clip.notes)
        {
            mixDouble(note.startSeconds);mixDouble(note.durationSeconds);mixDouble(note.midiNote);mix(note.contour.size());
            if(!note.contour.empty()){mixDouble(note.contour.front().relativeCents);mixDouble(note.contour[note.contour.size()/2].relativeCents);mixDouble(note.contour.back().relativeCents);}
        }
    }
    return (track.id+"|"+source.getFullPathName()+"|"+juce::String::toHexString(static_cast<juce::int64>(reinterpret_cast<std::uintptr_t>(track.clips.data())))
        +"|"+juce::String::toHexString(static_cast<juce::int64>(h))).toStdString();
}

Mld5SessionDigest mld5SourceSessionDigest(const TrackData& track, const juce::File& source)
{
    auto* memo=activeMld5SessionDigestMemo();
    if(memo==nullptr)return computeMld5SourceSessionDigest(track,source);
    const auto key=mld5SessionMemoKey(track,source);
    if(const auto found=memo->find(key);found!=memo->end())return found->second;
    return memo->emplace(key,computeMld5SourceSessionDigest(track,source)).first->second;
}

void writeMld5SourceSessionContext(juce::MemoryOutputStream& stream,const ClipData& clip,const TrackData& track)
{
    if(track.pitchAlgorithm!=PitchAlgorithm::mld5)return;
    stream.writeString("mld5-source-session-context-v3");
    const auto session=mld5SourceSessionDigest(track,clip.sourceFile);
    stream.write(session.digest.getData(),session.digest.getSize());
    stream.writeDouble(clip.startSeconds-session.origin);
}

std::string renderKey(const ClipData& clip, const TrackData& track,
                      const juce::File& hifiganModelDirectory,
                      const backend::OrtExecutionConfig& inference,
                      const juce::File& utauResamplerFile, const juce::var& dsOptions = {},
                      UtauOutputEngine defaultEngine = UtauOutputEngine::resampler,
                      const juce::File& wavtool = {}, const std::string* voicebankStamp = nullptr,
                      const std::vector<NativeConnection>* connections = nullptr)
{
    juce::MemoryOutputStream stream;
    writeNativePitchContext(stream, clip, track);
    if(track.pitchAlgorithm==PitchAlgorithm::mld5)stream.writeString(backend::Mld5Renderer::implementationId);
    writeMld5SourceSessionContext(stream,clip,track);
    if (connections != nullptr && !connections->empty())
    {
        const auto digest = connectionPitchDigest(track, *connections, clip);
        // Empty graphs keep the historical cache bytes exactly unchanged.
        if (digest.isNotEmpty()) { stream.writeString("explicit-pitch-bridge-v1"); stream.writeString(digest); }
    }
    if (!trackUsesVoicebankSynthesis(track) && !trackIsDiffSinger(track))
        stream.writeInt(2026100711); // Free-crop sample alignment and source-preservation semantics.
    if (trackIsDiffSinger(track)) stream.writeString(juce::JSON::toString(dsOptions));
    if (trackUsesVoicebankSynthesis(track))
    {
        backend::UtauRenderRequest routing;
        routing.voicebankDirectory = track.voicebankDirectory;
        routing.requestedFamily = requestedVoicebankFamily(track);
        const auto family = backend::resolveRequestedVoicebankFamily(routing);
        // Matching historic routes (including native Hachi files) add no bytes.
        // Only an explicitly corrected route/blocked old fallback gets a new key.
        if (family.cacheDiscriminator.isNotEmpty()) stream.writeString(family.cacheDiscriminator);
    }
    // The render order reaches the per-clip render through matchNsfSourceLevel,
    // so two orders are two different buffers and must not share a cache entry.
    stream.writeInt(static_cast<int>(track.renderOrder));
    stream.writeBool(track.mergeContiguousSource);
    if (trackUsesVoicebankSynthesis(track))
    {
        // A selected note can read a curve edited on an unselected neighbour
        // or another clip. The clip cache must include those dependencies too.
        stream.writeInt(20260921);
        stream.writeDouble(clip.startSeconds);
        stream.writeInt64(static_cast<juce::int64>(track.clips.size()));
        for (const auto& neighbourClip : track.clips)
        {
            stream.writeDouble(neighbourClip.startSeconds);
            stream.writeInt64(static_cast<juce::int64>(neighbourClip.notes.size()));
            for (const auto& neighbour : neighbourClip.notes)
                writeNoteRenderFields(stream, neighbour);
        }
    }
    const auto path = clip.sourceFile.getFullPathName().toUTF8();
    stream.write(path.getAddress(), path.sizeInBytes());
    stream.writeInt64(clip.sourceFile.getLastModificationTime().toMilliseconds());
    stream.writeDouble(clip.sourceOffsetSeconds);
    stream.writeDouble(clip.sourceDurationSeconds);
    stream.writeDouble(clip.durationSeconds);
    stream.writeInt64(static_cast<juce::int64>(clip.sourceTimeMap.size()));
    for (const auto& point : clip.sourceTimeMap)
    {
        stream.writeDouble(point.targetSeconds);
        stream.writeDouble(point.sourceSeconds);
    }
    stream.writeInt(static_cast<int>(track.pitchAlgorithm));
    stream.writeInt(static_cast<int>(track.stretchAlgorithm));
    stream.writeBool(track.normalizeVolume);
    stream.writeBool(track.nsfSmoothPitchTransitions);
    stream.writeBool(track.nsfNoiseProtection);
    stream.writeBool(track.nativeNsfAudio);
    stream.writeInt(static_cast<int>(track.utauMode));
    stream.writeBool(track.chineseCvvc);
    stream.writeBool(track.cvvcCurveCrossfade);
    if(track.chineseCvvc)stream.writeString("cvvc-single-edge-envelope-v2");
    if (track.chineseCvvc && track.utauMode == UtauMode::classic)
        stream.writeString("zh-cvvc-signed-velocity-timing-v4");
    stream.writeInt(static_cast<int>(effectiveUtauOutputEngine(track, defaultEngine)));
    if (effectiveUtauOutputEngine(track, defaultEngine) == UtauOutputEngine::pcNsfHifigan)
        stream.writeString("hifisampler-held-crossfade-v2");
    const auto selectedResampler = effectiveUtauResampler(track, utauResamplerFile);
    const auto selectedWavtool = effectiveUtauWavtool(track, wavtool);
    stream.writeString(selectedWavtool.getFullPathName());
    stream.writeInt64(selectedWavtool.getLastModificationTime().toMilliseconds());
    stream.writeInt64(selectedWavtool.getSize());
    stream.writeInt(track.utauConsonantVelocity);
    const auto globalFlags = track.utauGlobalFlags.toUTF8();
    stream.write(globalFlags.getAddress(), globalFlags.sizeInBytes());
    const auto voicebankPath = track.voicebankDirectory.getFullPathName().toUTF8();
    stream.write(voicebankPath.getAddress(), voicebankPath.sizeInBytes());
    stream.writeInt64(track.voicebankDirectory.getLastModificationTime().toMilliseconds());
    stream.writeString(track.diffSingerLanguage);
    stream.writeString(track.diffSingerSpeaker);
    stream.writeString(track.diffSingerDictionary);
    const auto bankStamp = voicebankStamp != nullptr ? *voicebankStamp : voicebankRenderStamp(track);
    stream.write(bankStamp.data(), bankStamp.size());
    const auto resamplerPath = selectedResampler.getFullPathName().toUTF8();
    stream.write(resamplerPath.getAddress(), resamplerPath.sizeInBytes());
    stream.writeInt64(selectedResampler.getLastModificationTime().toMilliseconds());
    stream.writeInt64(selectedResampler.getSize());
    const auto modelPath = hifiganModelDirectory.getFullPathName().toUTF8();
    stream.write(modelPath.getAddress(), modelPath.sizeInBytes());
    auto modelDirectory = hifiganModelDirectory.existsAsFile()
        ? hifiganModelDirectory.getParentDirectory() : hifiganModelDirectory;
    if (!modelDirectory.getChildFile("pc_nsf_hifigan.onnx").existsAsFile()) {
        const auto env = juce::SystemStats::getEnvironmentVariable("HACHISHIFTER_NSF_HIFIGAN_MODEL_DIR", {});
        if (env.isNotEmpty()) modelDirectory = juce::File(env);
        else if (hifiganModelDirectory == juce::File{}) modelDirectory = juce::File::getSpecialLocation(
            juce::File::currentExecutableFile).getParentDirectory().getChildFile("models/nsf_hifigan");
    }
    const auto model = modelDirectory.getChildFile("pc_nsf_hifigan.onnx");
    const auto config = modelDirectory.getChildFile("config.json");
    stream.writeInt64(model.getLastModificationTime().toMilliseconds());
    stream.writeInt64(model.getSize());
    stream.writeInt64(config.getLastModificationTime().toMilliseconds());
    stream.writeInt64(config.getSize());
    for (const auto* relative : { "hifisampler.json", "hnsep/model.onnx", "hnsep/config.json" }) {
        const auto file = modelDirectory.getChildFile(relative);
        stream.writeInt64(file.getLastModificationTime().toMilliseconds());
        stream.writeInt64(file.getSize());
    }
    stream.writeInt(static_cast<int>(inference.requested));
    stream.writeInt(inference.deviceIndex);
    stream.writeInt(inference.intraOpThreads);
    for (const auto& note : clip.notes)
        writeNoteRenderFields(stream, note);
    return std::string(static_cast<const char*>(stream.getData()), stream.getDataSize());
}

// One cache entry per phrase: the clips it is made of, in order, plus the
// order itself so the two never collide.
std::string mergedRenderKey(const std::vector<const ClipData*>& group, const TrackData& track,
                            const juce::File& hifiganModelDirectory,
                            const backend::OrtExecutionConfig& inference,
                            const std::vector<NativeConnection>* connections = nullptr)
{
    std::string key = "merged|" + std::to_string(static_cast<int>(track.renderOrder)) + "|";
    for (const auto* clip : group)
        key += renderKey(*clip, track, hifiganModelDirectory, inference, {}, {},
            UtauOutputEngine::resampler, {}, nullptr, connections) + ";";
    if(track.pitchAlgorithm==PitchAlgorithm::mld5)
    {
        juce::MemoryOutputStream timeline;timeline.writeString("mld5-continuous-source-union-v2");
        for(const auto* clip:group){timeline.writeDouble(clip->startSeconds-group.front()->startSeconds);timeline.writeDouble(clip->durationSeconds);timeline.writeString(clip->materialSourceUsageGroupId);}
        key+="timeline="+juce::SHA256(timeline.getData(),timeline.getDataSize()).toHexString().toStdString();
    }
    return key;
}

// One musical planner shared by UI/native projections and host packets. The
// optional switches retain explicit bench probes, never saved rendering modes.
std::vector<AudioEngine::ProjectedNotePitch> projectTrackPitchImpl(const TrackData& track,
    const std::vector<NativeConnection>& connections,bool ownHostPitch=true,bool nominalHostBridge=true)
{
    // Read over the whole track, not this request: a render is of the notes
    // selected, and the point that bends a selected note's tail may belong to
    // a note that was not.
    const auto sharedLines = ownHostPitch ? SharedPitchLines{} : sharedPitchLines(track);
    // A note's pitch before any transition is laid over it: the curve it is
    // sung along, and where its own line runs from and to -- which is where
    // the roll hands it over to the transition: its own outermost points when
    // it has points of its own, and the inset the automatic curve is drawn
    // with when it has none.
    struct PlannedPitch
    {
        backend::UtauNoteRenderSpec spec;   // its pitch only; startSeconds absolute
        bool automaticTransition = false;
        bool sharesPrevious = false;
        bool sharesNext = false;
        bool ownPointsPlaced = false;
        double ownFirst = 0.0;
        double ownLast = 0.0;
    };
    const auto planPitch = [&sharedLines, ownHostPitch, nominalHostBridge](const NoteData& note, double absoluteStart)
    {
        PlannedPitch planned;
        auto& renderedNote = planned.spec;
        renderedNote.startSeconds = absoluteStart;
        renderedNote.durationSeconds = note.durationSeconds;
        renderedNote.midiNote = note.midiNote;
        planned.automaticTransition = note.utauAutoPitchTransition;
        const auto* sharedMember = ownHostPitch ? nullptr : sharedLines.memberFor(note.id);
        planned.sharesPrevious = sharedMember != nullptr && sharedMember->joinsPrevious;
        planned.sharesNext = sharedMember != nullptr && sharedMember->joinsNext;
        if (sharedMember != nullptr)
        {
            // The renderer queries the immutable line at its actual sounding
            // times. The sampled vector below is only a preview/test view, not
            // a limit on the lead-in or tail that PIT is allowed to read.
            const auto line = sharedMember->line;
            const auto centsAt = [line, absoluteStart, note](double time)
            {
                return (line->midiAt(absoluteStart + time) - note.midiNote) * 100.0f
                    + static_cast<float>(vibratoCentsAt(note,
                          juce::jlimit(0.0, note.durationSeconds, time)));
            };
            renderedNote.timelinePitchCents = centsAt;
            constexpr auto before = 0.6;
            constexpr auto after = 0.3;
            const auto last = note.durationSeconds + after;
            // Every five milliseconds, on the grid a note's own curve has always
            // been sampled on -- from its first point, stepping exactly as it
            // always stepped -- so inside its own stretch a note is sent the
            // very same samples as before; the grid is only carried further,
            // back over its consonant and on past its end.
            const auto origin = note.pitchControlPoints.empty()
                ? 0.0 : std::min(0.0, note.pitchControlPoints.front().timeSeconds);
            std::vector<double> times;
            times.reserve(static_cast<std::size_t>(std::ceil((last + before) / 0.005)) + 16);
            for (auto time = origin - 0.005; time >= -before; time -= 0.005) times.push_back(time);
            for (auto time = origin; time < note.durationSeconds; time += 0.005) times.push_back(time);
            times.push_back(note.durationSeconds);
            for (auto time = note.durationSeconds + 0.005; time < last; time += 0.005)
                times.push_back(time);
            times.push_back(last);
            for (const auto corner : line->cornersBetween(absoluteStart - before, absoluteStart + last))
                times.push_back(corner - absoluteStart);
            std::sort(times.begin(), times.end());
            times.erase(std::unique(times.begin(), times.end(), [](double left, double right)
            {
                return std::abs(left - right) < 1.0e-7;
            }), times.end());
            renderedNote.pitchCurve.reserve(times.size());
            for (const auto time : times)
                renderedNote.pitchCurve.push_back({ time, centsAt(time) });
        }
        else if (!note.pitchControlPoints.empty())
        {
            auto firstTime = std::min(0.0,
                note.pitchControlPoints.front().timeSeconds);
            // Legacy host support remains nominal even when imported control
            // geometry extends past the body. Only an actual authoring action
            // opts into its stored curve extent; coordinates remain canonical.
            auto lastTime = note.durationSeconds;
            if (!ownHostPitch || note.pitchSupportAuthored)
                for (const auto& point : note.pitchControlPoints)
                {
                    lastTime = std::max(lastTime, point.timeSeconds);
                    if(note.pitchSupportAuthored)firstTime=std::min(firstTime,point.timeSeconds);
                }
            renderedNote.pitchCurve.reserve(static_cast<std::size_t>(
                std::ceil((lastTime - firstTime) / 0.005)) + 2);
            const auto centsAt = [note](double time)
            {
                return (evaluatePitchCurve(note.pitchControlPoints, time) - note.midiNote)
                    * 100.0f + static_cast<float>(vibratoCentsAt(note,
                        juce::jlimit(0.0, note.durationSeconds, time)));
            };
            renderedNote.timelinePitchCents = centsAt;
            for (auto time = firstTime; time < lastTime; time += 0.005)
                renderedNote.pitchCurve.push_back({ time, centsAt(time) });
            renderedNote.pitchCurve.push_back({ lastTime, centsAt(lastTime) });
            if(note.pitchSupportAuthored)
            {
                // Authoring guards can be shorter than the legacy 5ms grid.
                // Retain actual out-of-body corners and body boundaries without
                // changing any legacy-false sample or inventing support points.
                for(const auto& point:note.pitchControlPoints)
                    if(point.timeSeconds<0||point.timeSeconds>note.durationSeconds)
                        renderedNote.pitchCurve.push_back({point.timeSeconds,centsAt(point.timeSeconds)});
                renderedNote.pitchCurve.push_back({0,centsAt(0)});
                renderedNote.pitchCurve.push_back({note.durationSeconds,centsAt(note.durationSeconds)});
                std::stable_sort(renderedNote.pitchCurve.begin(),renderedNote.pitchCurve.end(),[](const auto& a,const auto& b){return a.timeSeconds<b.timeSeconds;});
                renderedNote.pitchCurve.erase(std::unique(renderedNote.pitchCurve.begin(),renderedNote.pitchCurve.end(),[](const auto& a,const auto& b){return a.timeSeconds==b.timeSeconds;}),renderedNote.pitchCurve.end());
            }
        }
        else
        {
            if (note.vibratoEnabled)
            {
                // A plain UTAU note carries a two-point contour: its start and
                // its end.  Sampling the swing only at those two instants
                // flattens it away entirely, so resample the base pitch densely
                // and add the swing to every point.
                const auto baseCentsAt = [&note](double time)
                {
                    if (note.contour.empty()) return 0.0f;
                    if (time <= note.contour.front().timeSeconds)
                        return renderedPitchCents(note, note.contour.front());
                    if (time >= note.contour.back().timeSeconds)
                        return renderedPitchCents(note, note.contour.back());
                    for (std::size_t index = 1; index < note.contour.size(); ++index)
                    {
                        const auto& left = note.contour[index - 1];
                        const auto& right = note.contour[index];
                        if (time > right.timeSeconds) continue;
                        const auto width = right.timeSeconds - left.timeSeconds;
                        const auto amount = width > 1.0e-9
                            ? static_cast<float>((time - left.timeSeconds) / width) : 0.0f;
                        return renderedPitchCents(note, left)
                            + (renderedPitchCents(note, right)
                               - renderedPitchCents(note, left)) * amount;
                    }
                    return renderedPitchCents(note, note.contour.back());
                };
                auto firstTime=0.0,lastTime=note.durationSeconds;
                if(note.pitchSupportAuthored)for(const auto& point:note.contour)
                {firstTime=std::min(firstTime,point.timeSeconds);lastTime=std::max(lastTime,point.timeSeconds);}
                renderedNote.pitchCurve.reserve(static_cast<std::size_t>(
                    std::ceil((lastTime-firstTime) / 0.005)) + 2);
                for (auto time = firstTime; time < lastTime; time += 0.005)
                    renderedNote.pitchCurve.push_back({ time,
                        baseCentsAt(time)
                            + static_cast<float>(vibratoCentsAt(note, time)) });
                renderedNote.pitchCurve.push_back({ lastTime,
                    baseCentsAt(lastTime)
                        + static_cast<float>(vibratoCentsAt(note, lastTime)) });
                if(note.pitchSupportAuthored)
                {
                    for(const auto& point:note.contour)if(point.timeSeconds<0||point.timeSeconds>note.durationSeconds)
                        renderedNote.pitchCurve.push_back({point.timeSeconds,baseCentsAt(point.timeSeconds)+static_cast<float>(vibratoCentsAt(note,point.timeSeconds))});
                    for(const auto time:{0.0,note.durationSeconds})
                        renderedNote.pitchCurve.push_back({time,baseCentsAt(time)+static_cast<float>(vibratoCentsAt(note,time))});
                    std::stable_sort(renderedNote.pitchCurve.begin(),renderedNote.pitchCurve.end(),[](const auto& a,const auto& b){return a.timeSeconds<b.timeSeconds;});
                    renderedNote.pitchCurve.erase(std::unique(renderedNote.pitchCurve.begin(),renderedNote.pitchCurve.end(),[](const auto& a,const auto& b){return a.timeSeconds==b.timeSeconds;}),renderedNote.pitchCurve.end());
                }
            }
            else
            {
                renderedNote.pitchCurve.reserve(note.contour.size());
                for (const auto& point : note.contour)
                    renderedNote.pitchCurve.push_back({ point.timeSeconds,
                                                        renderedPitchCents(note, point) });
            }
        }
        const auto own = ownPitchPoints(note);
        auto first = 0.0;
        auto last = note.durationSeconds;
        if (!note.pitchControlPoints.empty() && !own.empty())
        {
            first = own.front().timeSeconds;
            last = own.front().timeSeconds;
            for (const auto& point : own)
            {
                first = std::min(first, point.timeSeconds);
                last = std::max(last, point.timeSeconds);
            }
        }
        planned.ownFirst = first;
        planned.ownLast = last;
        planned.ownPointsPlaced = !note.pitchControlPoints.empty();
        // Diagnostic isolation: the old host sampled the packet before reading
        // automatic-bridge endpoints, not through a continuous callback.
        if (nominalHostBridge) renderedNote.timelinePitchCents = {};
        return planned;
    };

    // Adjacent notes retain independent tail/head pitches, and the automatic
    // S transition carries the pitch from where one note's own line ends to
    // where the next one's begins -- the very stretch the roll draws it over.
    // With points of their own those are the points themselves, so dragging
    // them moves the transition; the automatic curve hands over an inset in
    // from each end instead, as it is drawn.  The identical absolute-pitch
    // bridge is written into both resampler requests so their overlap /
    // crossfade cannot produce two contradictory pitch trajectories.
    const auto centsAt = [](const backend::UtauNoteRenderSpec& note, double time)
    {
        if (note.timelinePitchCents) return note.timelinePitchCents(time);
        if (note.pitchCurve.empty()) return 0.0f;
        const auto right = std::lower_bound(note.pitchCurve.begin(), note.pitchCurve.end(), time,
            [](const backend::UtauPitchPoint& point, double value)
            {
                return point.timeSeconds < value;
            });
        if (right == note.pitchCurve.begin()) return right->cents;
        if (right == note.pitchCurve.end()) return note.pitchCurve.back().cents;
        const auto& left = *std::prev(right);
        const auto amount = right->timeSeconds > left.timeSeconds
            ? static_cast<float>((time - left.timeSeconds)
                / (right->timeSeconds - left.timeSeconds)) : 0.0f;
        return left.cents + (right->cents - left.cents) * amount;
    };
    const auto replaceCurveRange = [](backend::UtauNoteRenderSpec& note,
                                      double start, double end,
                                      float startMidi, float endMidi)
    {
        if (note.timelinePitchCents)
        {
            const auto existing = note.timelinePitchCents;
            note.timelinePitchCents = [existing, start, end, startMidi, endMidi,
                                      baseMidi = note.midiNote](double time)
            {
                if (time < start || time > end) return existing(time);
                const auto u = static_cast<float>(juce::jlimit(0.0, 1.0,
                    (time - start) / std::max(1.0e-6, end - start)));
                return (startMidi + (endMidi - startMidi) * u * u * (3.0f - 2.0f * u)
                        - baseMidi) * 100.0f;
            };
        }
        note.pitchCurve.erase(std::remove_if(note.pitchCurve.begin(), note.pitchCurve.end(),
            [&](const auto& point)
            {
                return point.timeSeconds >= start - 1.0e-7
                    && point.timeSeconds <= end + 1.0e-7;
            }), note.pitchCurve.end());
        const auto duration = std::max(1.0e-6, end - start);
        std::vector<backend::UtauPitchPoint> bridge;
        for (auto time = start; time < end; time += 0.005)
        {
            const auto u = static_cast<float>(juce::jlimit(0.0, 1.0,
                (time - start) / duration));
            const auto shaped = u * u * (3.0f - 2.0f * u);
            const auto midi = startMidi + (endMidi - startMidi) * shaped;
            bridge.push_back({ time, (midi - note.midiNote) * 100.0f });
        }
        bridge.push_back({ end, (endMidi - note.midiNote) * 100.0f });
        note.pitchCurve.insert(note.pitchCurve.end(), bridge.begin(), bridge.end());
        std::stable_sort(note.pitchCurve.begin(), note.pitchCurve.end(),
            [](const auto& left, const auto& right)
            {
                return left.timeSeconds < right.timeSeconds;
            });
    };
    const auto layTransition = [&](PlannedPitch& previousPlan, PlannedPitch& nextPlan)
    {
        auto& previous = previousPlan.spec;
        auto& next = nextPlan.spec;
        const auto previousEnd = previous.startSeconds + previous.durationSeconds;
        if (std::abs(previousEnd - next.startSeconds) > 0.002) return;
        // Only between two notes that both take the editor's transition: a
        // note from a UST is sung at the pitch its file gives it.
        if (!previousPlan.automaticTransition || !nextPlan.automaticTransition) return;
        // Nor between two that share a line: the line already says how one
        // turns into the other, and a bridge laid over it would sing
        // something else at the very points being dragged.
        if (previousPlan.sharesNext && nextPlan.sharesPrevious) return;
        const auto inset = automaticUtauPitchTransitionInset(
            previous.durationSeconds, next.durationSeconds);
        auto previousTailTime = previousPlan.ownPointsPlaced
            ? previousPlan.ownLast : previous.durationSeconds - inset;
        auto nextHeadTime = nextPlan.ownPointsPlaced ? nextPlan.ownFirst : inset;
        if (nominalHostBridge)
        {
            previousTailTime = previous.durationSeconds - inset;
            nextHeadTime = inset;
        }
        if (previous.durationSeconds + nextHeadTime <= previousTailTime + 1.0e-6)
        {
            // Their own lines already meet, or cross: there is no stretch
            // between them for the transition to carry, so it stays where it
            // has always been, an inset in from each side of the boundary.
            previousTailTime = previous.durationSeconds - inset;
            nextHeadTime = inset;
        }
        const auto startMidi = previous.midiNote
            + centsAt(previous, previousTailTime) / 100.0f;
        const auto endMidi = next.midiNote
            + centsAt(next, nextHeadTime) / 100.0f;
        replaceCurveRange(previous, previousTailTime,
                          previous.durationSeconds + nextHeadTime, startMidi, endMidi);
        replaceCurveRange(next, previousTailTime - previous.durationSeconds,
                          nextHeadTime, startMidi, endMidi);
    };

    // Planned over the whole track, as the roll draws them, and not over this
    // request.  A render holds only the notes selected, and pairing just
    // those left a note selected on its own with no transition into it or
    // out of it at all: sung at its first point from its very start, however
    // the line was drawn into it.  A transition only forms between touching
    // notes, so each run of touching notes that holds a note being sent is
    // planned whole, and a note is sung the same whatever else was selected
    // with it.
    std::vector<std::pair<double, const NoteData*>> timeline;   // absolute start
    for (const auto& trackClip : track.clips)
        for (const auto& note : trackClip.notes)
            timeline.emplace_back(trackClip.startSeconds + note.startSeconds, &note);
    // In the order the roll takes them in.
    std::stable_sort(timeline.begin(), timeline.end(), [](const auto& left, const auto& right)
    {
        if (std::abs(left.first - right.first) > 1.0e-9) return left.first < right.first;
        return left.first + left.second->durationSeconds
            < right.first + right.second->durationSeconds;
    });
    std::vector<PlannedPitch> planned;
    planned.reserve(timeline.size());
    for(const auto& entry:timeline)planned.push_back(planPitch(*entry.second,entry.first));
    for(std::size_t i=1;i<planned.size();++i)layTransition(planned[i-1],planned[i]);
    std::unordered_set<std::string> trackNoteIds;
    for(const auto& entry:timeline)trackNoteIds.insert(entry.second->id.toStdString());
    const auto hasIncidentPitch=std::any_of(connections.begin(),connections.end(),[&](const auto& edge)
    {return !edge.pitchCurve.empty()&&trackNoteIds.contains(edge.leftNoteId.toStdString())&&trackNoteIds.contains(edge.rightNoteId.toStdString());});
    const auto graph=hasIncidentPitch?resolvedConnectionPitchCurves(track,connections):std::vector<ResolvedConnectionPitchCurve>{};
    std::vector<AudioEngine::ProjectedNotePitch> result;result.reserve(planned.size());
    for(std::size_t i=0;i<planned.size();++i)
    {
        const auto& note=*timeline[i].second;auto renderedNote=std::move(planned[i].spec);
        AudioEngine::ProjectedNotePitch projected;projected.noteId=note.id;
        projected.absoluteStartSeconds=timeline[i].first;projected.durationSeconds=note.durationSeconds;projected.midiNote=note.midiNote;
        projected.supportStartSeconds=projected.absoluteStartSeconds;projected.supportEndSeconds=projected.absoluteStartSeconds+note.durationSeconds;
        // Rests participated in legacy context planning, never voiced output.
        if(note.nativeUnpitched||backend::isRestLyric(note.label)){result.push_back(std::move(projected));continue;}
        renderedNote.timelinePitchCents={};const auto base=renderedNote;
        const auto baseStart=base.pitchCurve.empty()?0.0:std::min(0.0,base.pitchCurve.front().timeSeconds);
        const auto baseEnd=base.pitchCurve.empty()?note.durationSeconds:std::max(note.durationSeconds,base.pitchCurve.back().timeSeconds);
        std::vector<const ResolvedConnectionPitchCurve*> incident;
        for(const auto& c:graph)if(c.active&&(c.leftNoteId==note.id||c.rightNoteId==note.id))incident.push_back(&c);
        std::stable_sort(incident.begin(),incident.end(),[](const auto* x,const auto* y){return x->fromSeconds<y->fromSeconds;});
        if(!incident.empty())
        {
            const auto graphAt=[&](const ResolvedConnectionPitchCurve& c,double local)
            {return (evaluatePitchCurve(c.points,projected.absoluteStartSeconds+local)-note.midiNote)*100.0f
                +static_cast<float>(vibratoCentsAt(note,juce::jlimit(0.0,note.durationSeconds,local)));};
            const auto inside=[&](double local){const auto t=projected.absoluteStartSeconds+local;
                return std::any_of(incident.begin(),incident.end(),[&](const auto* c){return t>=c->fromSeconds&&t<=c->toSeconds;});};
            std::vector<backend::UtauPitchPoint> samples;
            for(const auto& point:base.pitchCurve)if(!inside(point.timeSeconds))samples.push_back(point);
            for(const auto* c:incident)
            {
                const auto from=c->fromSeconds-projected.absoluteStartSeconds,to=c->toSeconds-projected.absoluteStartSeconds;
                // One-sided guards prevent graph edits leaking into the original
                // owned-domain interpolation. Extended tails hold their endpoint.
                if(from>baseStart&&from<=baseEnd){const auto t=std::nextafter(from,-std::numeric_limits<double>::infinity());samples.push_back({t,centsAt(base,t)});}
                // Keep curved graph projection below a tenth of a cent before
                // the host's integer-cent quantization. Base 5ms samples remain
                // byte-for-byte unchanged; only explicit graph windows refine.
                std::function<void(double,float,double,float,int)> appendGraph;
                appendGraph=[&](double a,float va,double b,float vb,int depth)
                {
                    bool flat=true;
                    for(const auto fraction:{.25,.5,.75})
                    {
                        const auto t=a+(b-a)*fraction;
                        if(std::abs(graphAt(*c,t)-(va+(vb-va)*static_cast<float>(fraction)))>.1f){flat=false;break;}
                    }
                    if(!flat&&depth<20&&b-a>1.e-6)
                    {const auto mid=(a+b)*.5;const auto value=graphAt(*c,mid);appendGraph(a,va,mid,value,depth+1);appendGraph(mid,value,b,vb,depth+1);}
                    else samples.push_back({b,vb});
                };
                samples.push_back({from,graphAt(*c,from)});
                std::vector<double> graphKnots{from,to};
                for(const auto& point:c->points)if(point.timeSeconds>c->fromSeconds&&point.timeSeconds<c->toSeconds)
                    graphKnots.push_back(point.timeSeconds-projected.absoluteStartSeconds);
                std::sort(graphKnots.begin(),graphKnots.end());graphKnots.erase(std::unique(graphKnots.begin(),graphKnots.end()),graphKnots.end());
                for(std::size_t k=1;k<graphKnots.size();++k)for(auto t=graphKnots[k-1];t<graphKnots[k];)
                {const auto next=std::min(graphKnots[k],t+.005);appendGraph(t,graphAt(*c,t),next,graphAt(*c,next),0);t=next;}
                for(const auto& point:c->points)if(point.timeSeconds>=c->fromSeconds&&point.timeSeconds<=c->toSeconds)
                {const auto t=point.timeSeconds-projected.absoluteStartSeconds;samples.push_back({t,graphAt(*c,t)});}
                if(to>=baseStart&&to<baseEnd){const auto t=std::nextafter(to,std::numeric_limits<double>::infinity());samples.push_back({t,centsAt(base,t)});}
            }
            if(samples.empty())samples={{baseStart,centsAt(base,baseStart)},{baseEnd,centsAt(base,baseEnd)}};
            std::stable_sort(samples.begin(),samples.end(),[](const auto& x,const auto& y){return x.timeSeconds<y.timeSeconds;});
            std::vector<backend::UtauPitchPoint> unique;
            for(const auto& point:samples)if(!unique.empty()&&unique.back().timeSeconds==point.timeSeconds)unique.back()=point;else unique.push_back(point);
            renderedNote.pitchCurve=std::move(unique);
        }
        // Both native/display readers and the packet see this bounded composition.
        const auto packet=renderedNote;
        renderedNote.timelinePitchCents=[packet,centsAt](double local){return centsAt(packet,local);};
        projected.sampledLocalCents=std::move(renderedNote.pitchCurve);projected.continuousLocalCents=std::move(renderedNote.timelinePitchCents);
        if(!projected.sampledLocalCents.empty())
        {
            projected.supportStartSeconds=projected.absoluteStartSeconds+std::min(0.0,projected.sampledLocalCents.front().timeSeconds);
            projected.supportEndSeconds=projected.absoluteStartSeconds+std::max(note.durationSeconds,projected.sampledLocalCents.back().timeSeconds);
        }
        result.push_back(std::move(projected));
    }
    return result;
}

// Pure expression adapter, separate from the bank-independent musical plan.
// Its caller retains the pre-existing DiffSinger capability decision; no other
// host receives a saved DS-specific offset merely because that field exists.
void applyDiffSingerPitchOffset(AudioEngine::ProjectedNotePitch& projection,
    const std::vector<PitchCurveEditPoint>& offsets)
{
    auto base=projection.continuousLocalCents;
    if(!base)
    {
        std::vector<PitchCurveEditPoint> cents;
        for(const auto& point:projection.sampledLocalCents)cents.push_back({point.timeSeconds,point.cents,PitchCurveShape::linear});
        base=[cents](double time){return cents.empty()?0.0f:evaluatePitchCurve(cents,time);};
    }
    const auto shifted=[base,offsets](double time){return base(time)+100.0f*evaluatePitchCurve(offsets,time);};
    auto from=-.6,to=projection.durationSeconds+.3;
    if(!projection.sampledLocalCents.empty())
    {from=std::min(from,projection.sampledLocalCents.front().timeSeconds);to=std::max(to,projection.sampledLocalCents.back().timeSeconds);}
    std::vector<double> times;
    for(auto time=from;time<to;time+=.005)times.push_back(time);
    times.push_back(to);
    for(const auto& point:offsets)times.push_back(point.timeSeconds);
    for(const auto& point:projection.sampledLocalCents)times.push_back(point.timeSeconds);
    std::sort(times.begin(),times.end());times.erase(std::unique(times.begin(),times.end()),times.end());
    projection.sampledLocalCents.clear();
    for(const auto time:times)projection.sampledLocalCents.push_back({time,shifted(time)});
    projection.continuousLocalCents=shifted;
    projection.supportStartSeconds=projection.absoluteStartSeconds+from;projection.supportEndSeconds=projection.absoluteStartSeconds+to;
}

backend::UtauRenderRequest makeUtauRequest(const ClipData& clip, const TrackData& track,
                                           const juce::File& resampler,
                                           const ProjectData& project, std::optional<bool> ownHostPitch = {},
                                           std::optional<bool> nominalHostBridge = {})
{
    backend::UtauRenderRequest request;
    request.requestedFamily = requestedVoicebankFamily(track);
    request.voicebankDirectory = track.voicebankDirectory;
    request.diffSingerCacheSession = backend::DiffSingerRenderer::cacheSession();
    request.diffSingerLanguage = track.diffSingerLanguage;
    request.diffSingerSpeaker = track.diffSingerSpeaker;
    request.diffSingerDictionary = track.diffSingerDictionary;
    request.resamplerExecutable = resampler;
    request.fourRegion = utauModeUsesRegions(track.utauMode);
    request.chineseCvvc = track.chineseCvvc && track.utauMode == UtauMode::classic && !trackIsDiffSinger(track);
    request.cvvcCurveCrossfade=track.cvvcCurveCrossfade;
    request.consonantClasses = track.utauMode == UtauMode::mou;
    request.targetDurationSeconds = clip.durationSeconds;
    request.bpm = project.bpm;
    request.notes.reserve(clip.notes.size());
    auto projections=ownHostPitch.has_value()||nominalHostBridge.has_value()
        ?projectTrackPitchImpl(track,project.nativeConnections,ownHostPitch.value_or(true),nominalHostBridge.value_or(true))
        :AudioEngine::projectTrackNotePitch(track,project.nativeConnections);
    std::unordered_map<std::string,AudioEngine::ProjectedNotePitch> planned;
    for(auto& projection:projections)planned.emplace(projection.noteId.toStdString(),std::move(projection));

    for (const auto& note : clip.notes)
    {
        backend::UtauNoteRenderSpec renderedNote;
        renderedNote.alias = note.nativeUnpitched ? "RR" : note.label;
        renderedNote.diffSingerTiming = note.diffSingerTiming;
        renderedNote.diffSingerPronunciation = note.diffSingerPronunciation;
        renderedNote.diffSingerContext = clip.id;
        // The engine parses flags first-wins, so the note has to come first
        // for its own settings to override the track's rather than the other
        // way round.  This is also the order UTAU itself concatenates in.
        renderedNote.flags = note.utauFlags + track.utauGlobalFlags;
        renderedNote.splice = note.utauSplice;
        renderedNote.flagCurve = note.utauFlagCurveEnabled;
        if (request.chineseCvvc)
        {
            renderedNote.cvvcBoundaries = note.cvvcBoundaries;
            renderedNote.cvvcEnvelopes = note.cvvcEnvelopes;
            for (auto& [part, curves] : renderedNote.cvvcEnvelopes)
                if (auto it = curves.find(juce::String()); it != curves.end())
                    for (auto& point : it->second)
                    {
                        const auto percent = backend::envelopeGainFromDb(point.value)
                            * juce::jlimit(0.0f, 200.0f, note.amplitudeEnvelopeBasePercent);
                        point.value = percent <= .1f ? -60.0f : 20.0f * std::log10(percent / 100.0f);
                    }
        }
        // The engine reads a curve as straight lines between the points it is
        // given, so a curved segment is sampled into enough of them to follow.
        // Its store holds 64 per curve and drops the rest silently, so the
        // budget is spent here rather than losing the tail of a long curve.
        constexpr int flagCurvePointLimit = 60;
        for (const auto& curve : note.utauFlagCurves)
        {
            if (curve.flag.startsWith("DS:")) continue;
            const auto& drawn = curve.points;
            if (drawn.empty()) {
                // Empty HIFI overrides intentionally suppress a saved legacy
                // curve while retaining it for the traditional resampler.
                if (curve.flag.startsWith("HIFI:")) renderedNote.flagCurves.emplace_back(curve.flag, std::vector<std::pair<double,double>>{});
                continue;
            }
            auto curved = 0;
            for (std::size_t index = 1; index < drawn.size(); ++index)
                if (drawn[index].shape != PitchCurveShape::linear) ++curved;
            const auto perSegment = curved > 0
                ? juce::jlimit(2, 12,
                    (flagCurvePointLimit - static_cast<int>(drawn.size())) / curved)
                : 0;
            std::vector<std::pair<double, double>> sampled;
            for (std::size_t index = 0; index < drawn.size(); ++index)
            {
                if (index > 0 && drawn[index].shape != PitchCurveShape::linear)
                    for (auto step = 1; step <= perSegment; ++step)
                    {
                        const auto at = drawn[index - 1].timeSeconds
                            + (drawn[index].timeSeconds - drawn[index - 1].timeSeconds)
                                * step / static_cast<double>(perSegment + 1);
                        sampled.emplace_back(at, flagCurveValueAt(drawn, at));
                    }
                sampled.emplace_back(drawn[index].timeSeconds, drawn[index].value);
            }
            renderedNote.flagCurves.emplace_back(curve.flag, std::move(sampled));
        }
        if (trackIsDiffSinger(track))
            renderedNote.flagCurves = sampleDiffSingerFlagCurves(note);
        renderedNote.startSeconds = note.startSeconds;
        renderedNote.durationSeconds = note.durationSeconds;
        renderedNote.midiNote = note.midiNote;
        renderedNote.gain = note.gain;
        renderedNote.nativeFormantSemitones = note.formantSemitones;
        renderedNote.nativeTension = note.tension;
        renderedNote.nativeBreath = note.breath;
        renderedNote.tailFadeMode = trackIsDiffSinger(track)?0:note.utauTailFadeMode;
        renderedNote.tailFadeSettings = note.utauTailFade;
        if(trackIsDiffSinger(track))renderedNote.tailFadeSettings.head.mode=0;
        {
            // A note with no envelope of its own still has one: a flat 100%.
            // Written out here so a base value raises it like any other.
            auto shaped = note.amplitudeEnvelope;
            const auto base = juce::jlimit(0.0f, 200.0f, note.amplitudeEnvelopeBasePercent);
            if(request.chineseCvvc && shaped.empty())renderedNote.cvvcDefaultEnvelopeGain=base/100.f;
            if (!request.chineseCvvc && shaped.empty() && std::abs(base - 100.0f) > 1.0e-6f)
                shaped = { { 0.0, 0.0f, true },
                           { std::max(0.01, note.durationSeconds), 0.0f, true } };
            shaped = scaledAmplitudeEnvelope(shaped, base);
            renderedNote.amplitudeEnvelope.reserve(shaped.size());
            for (const auto& point : shaped)
                renderedNote.amplitudeEnvelope.push_back({ point.timeSeconds, point.gainDb,
                                                          point.linearToNext });
        }
        // Fitting the envelope to the note it is now is left to the mixer,
        // which is where the note's real lead-in is known.  Carrying only the
        // closing point out to the end here stretched the fall that belongs to
        // it, so a note twice as long faded for twice as long -- a shape
        // nobody chose, and not the one the roll was drawing.
        renderedNote.consonantVelocity =
            note.utauConsonantVelocity != inheritedUtauConsonantVelocity
            ? note.utauConsonantVelocity : track.utauConsonantVelocity;
        renderedNote.preutteranceOverrideEnabled =
            note.utauPreutteranceOverrideEnabled;
        renderedNote.preutteranceSeconds = note.utauPreutteranceSeconds;
        renderedNote.overlapOverrideEnabled = note.utauOverlapOverrideEnabled;
        renderedNote.overlapSeconds = note.utauOverlapSeconds;
        renderedNote.stpSeconds = note.utauStpSeconds;
        renderedNote.modulationPercent = note.utauModulationPercent;
        renderedNote.oto = note.utauOto;
        renderedNote.jieSplitSet = note.utauJieSplitSet;
        renderedNote.jieSplit = { note.utauJieSplit1, note.utauJieSplit2,
                                  note.utauJieSplit3 };
        renderedNote.flagSplit = note.utauFlagSplit;
        renderedNote.regionFlags = { note.utauRegionFlags1, note.utauRegionFlags2,
                                     note.utauRegionFlags3, note.utauRegionFlags4 };
        renderedNote.bpm = project.tempoAtSeconds(
            clip.startSeconds + note.startSeconds);
        if(const auto found=planned.find(note.id.toStdString());found!=planned.end())
        {
            auto projection=found->second;
            if(trackIsDiffSinger(track)&&!note.diffSingerPitchOffset.empty())applyDiffSingerPitchOffset(projection,note.diffSingerPitchOffset);
            renderedNote.pitchCurve=std::move(projection.sampledLocalCents);
            renderedNote.timelinePitchCents=std::move(projection.continuousLocalCents);
        }
        request.notes.push_back(std::move(renderedNote));
    }

    return request;
}

// A render of a selection holds only the notes selected, and starts a second
// ahead of the first of them rather than at the clip's start: enough lead-in
// for an ordinary oto.ini preutterance without a song-length buffer for a
// small marquee selection.  Each note keeps its time on the track -- the clip
// moves by what its notes do -- and the offset is returned.
double startRequestAtSelection(ClipData& requestClip, bool neural = false)
{
    if (requestClip.notes.empty()) return 0.0;
    const auto first = std::min_element(requestClip.notes.begin(), requestClip.notes.end(),
        [](const auto& left, const auto& right)
        {
            return left.startSeconds < right.startSeconds;
        });
    const auto last = std::max_element(requestClip.notes.begin(), requestClip.notes.end(),
        [](const auto& left, const auto& right)
        {
            return left.startSeconds + left.durationSeconds
                < right.startSeconds + right.durationSeconds;
        });
    const auto offset = std::max(neural ? -requestClip.startSeconds : 0.0, first->startSeconds - 1.0);
    const auto selectedEnd = last->startSeconds + last->durationSeconds + 0.25;
    requestClip.durationSeconds = std::max(0.03,
        std::min(requestClip.durationSeconds, selectedEnd) - offset);
    for (auto& note : requestClip.notes)
        note.startSeconds -= offset;
    requestClip.startSeconds += offset;
    return offset;
}
}

std::vector<AudioEngine::ProjectedNotePitch> AudioEngine::projectTrackNotePitch(
    const TrackData& track,const std::vector<NativeConnection>& connections)
{
    return projectTrackPitchImpl(track,connections);
}

AudioEngine::AudioEngine(bool initialiseOutputDevice)
{
    startupLog("AudioEngine: construct");
    // Before anyone says otherwise, the engine that travels with the
    // application is the one to use.  Without this a headless caller that
    // never sets a resampler renders through the built-in fallback and sounds
    // plausible while the packaged engine sits unused beside it.
    utauResamplerFile = bundledUtauResampler(juce::File::getSpecialLocation(
        juce::File::currentExecutableFile).getParentDirectory());
    // Read the same preferences for GUI, offline export and headless MCP.
    juce::PropertiesFile::Options options;
    options.applicationName = "HachiShifterNext";
    options.filenameSuffix = "settings";
    options.folderName = juce::SystemStats::getEnvironmentVariable("HACHI_TEST_SETTINGS_DIR", "HachiShifterNext");
    options.osxLibrarySubFolder = "Application Support";
    options.storageFormat = juce::PropertiesFile::storeAsXML;
    juce::PropertiesFile settings(options);
    setUtauResamplerFile(juce::File(settings.getValue("algorithm.utauResampler").trim().unquoted()));
    setUtauOutputDefaults(parseUtauOutputEngine(settings.getValue("algorithm.utauOutputEngine")),
        juce::File(settings.getValue("algorithm.utauWavtool").trim().unquoted()));
    hifiganModelDirectory = juce::File(settings.getValue("algorithm.hifiganPath").trim().unquoted());
    formatManager.registerBasicFormats();
    sourcePlayer.setSource(this);
    if (initialiseOutputDevice)
    {
        startupLog("AudioEngine: opening default devices");
        deviceManager.initialiseWithDefaultDevices(0, 2);
        startupLog("AudioEngine: default devices returned");
        deviceManager.addAudioCallback(&sourcePlayer);
    }
}

AudioEngine::~AudioEngine()
{
    if (asyncCoordinator)
    {
        {
            const std::lock_guard<std::mutex> guard(asyncBuildMutex);
            asyncBuildStopping = true;
            queuedAsyncBuild.reset();
        }
        asyncBuildGeneration.fetch_add(1, std::memory_order_acq_rel);
        asyncBuildWake.notify_all();
        if (asyncBuildThread.joinable()) asyncBuildThread.join();
        delegatedEngine.store(nullptr, std::memory_order_seq_cst);
        while (delegatedReaders.load(std::memory_order_seq_cst) != 0) juce::Thread::sleep(1);
        {
            const std::lock_guard<std::mutex> guard(delegatedOwnerMutex);
            if (delegatedOwner) delegatedOwner->removeChangeListener(this);
            delegatedOwner.reset();
        }
        retiredEngines.clear();
    }
    // The device callback may be running on the driver's real-time thread.
    // Detach it before changing/destroying the AudioSourcePlayer; doing these
    // operations in the opposite order leaves a small release-build race in
    // which the driver can enter a player whose source is being torn down.
    playing.store(false, std::memory_order_release);
    deviceManager.removeAudioCallback(&sourcePlayer);
    sourcePlayer.setSource(nullptr);

    // RenderService is declared before the playback/cache members and would
    // therefore normally be destroyed after them.  Stop its jobs explicitly
    // while all callback targets and caches are still alive.
    renderService.cancelAll();
    deviceManager.closeAudioDevice();
}

AudioEngine::DelegateReadGuard::DelegateReadGuard(const AudioEngine& ownerToRead)
    : owner(ownerToRead)
{
    owner.delegatedReaders.fetch_add(1, std::memory_order_seq_cst);
    engine = owner.delegatedEngine.load(std::memory_order_seq_cst);
}

AudioEngine::DelegateReadGuard::~DelegateReadGuard()
{
    if (owner.delegatedReaders.fetch_sub(1, std::memory_order_seq_cst) == 1)
        owner.asyncBuildWake.notify_one();
}

void AudioEngine::enableAsyncCoordinator()
{
    if (asyncCoordinator) return;
    asyncCoordinator = true;
    asyncBuildThread = std::thread([this] { asyncProjectBuildLoop(); });
}

void AudioEngine::retireDelegatedEngine()
{
    std::shared_ptr<AudioEngine> old;
    {
        const std::scoped_lock guard(delegatedOwnerMutex, asyncBuildMutex);
        asyncBuildGeneration.fetch_add(1, std::memory_order_acq_rel);
        asyncBuildPending.store(true, std::memory_order_release);
        asyncBuildFailed.store(false, std::memory_order_release);
        delegatedEngine.store(nullptr, std::memory_order_seq_cst);
        if (delegatedOwner)
        {
            delegatedOwner->removeChangeListener(this);
            old = std::move(delegatedOwner);
        }
        if (old) retiredEngines.push_back(std::move(old));
        latestAsyncBuild.reset();
        queuedAsyncBuild.reset();
    }
    asyncBuildWake.notify_one();
}

std::uint64_t AudioEngine::syncProjectAsync(ProjectData project, bool diffSingerExport,
                                            WavExportComponent component)
{
    if (!asyncCoordinator)
    {
        syncProject(project, diffSingerExport, component);
        return 0;
    }
    AsyncProjectBuild request;
    request.project = std::make_shared<const ProjectData>(std::move(project));
    request.diffSingerExport = diffSingerExport;
    request.component = component;
    std::uint64_t generation = 0;
    {
        const std::scoped_lock guard(delegatedOwnerMutex, asyncBuildMutex);
        if (asyncBuildStopping) return 0;
        request.generation = asyncBuildGeneration.fetch_add(1, std::memory_order_acq_rel) + 1;
        generation = request.generation;
        asyncBuildPending.store(true, std::memory_order_release);
        asyncBuildFailed.store(false, std::memory_order_release);
        latestAsyncBuild = request;
        queuedAsyncBuild = std::move(request);
    }
    asyncBuildWake.notify_one();
    return generation;
}

void AudioEngine::cancelProjectBuild(std::uint64_t generation)
{
    if (!asyncCoordinator || generation == 0) return;
    {
        const std::scoped_lock guard(delegatedOwnerMutex, asyncBuildMutex);
        if (asyncBuildGeneration.load(std::memory_order_acquire) != generation
            || !asyncBuildPending.load(std::memory_order_acquire))
            return;
        asyncBuildGeneration.fetch_add(1, std::memory_order_acq_rel);
        if (queuedAsyncBuild && queuedAsyncBuild->generation == generation)
            queuedAsyncBuild.reset();
        if (latestAsyncBuild && latestAsyncBuild->generation == generation)
            latestAsyncBuild.reset();
        asyncBuildPending.store(false, std::memory_order_release);
    }
    asyncBuildWake.notify_one();
}

void AudioEngine::refreshPendingAsyncBuild()
{
    if (!asyncCoordinator || !asyncBuildPending.load(std::memory_order_acquire)) return;
    {
        const std::scoped_lock guard(delegatedOwnerMutex, asyncBuildMutex);
        if (asyncBuildStopping || !latestAsyncBuild) return;
        latestAsyncBuild->generation = asyncBuildGeneration.fetch_add(1, std::memory_order_acq_rel) + 1;
        queuedAsyncBuild = *latestAsyncBuild;
    }
    asyncBuildWake.notify_one();
}

void AudioEngine::asyncProjectBuildLoop()
{
    for (;;)
    {
        std::optional<AsyncProjectBuild> request;
        std::vector<std::shared_ptr<AudioEngine>> retired;
        {
            std::unique_lock<std::mutex> guard(asyncBuildMutex);
            asyncBuildWake.wait(guard, [&]
            {
                return asyncBuildStopping || queuedAsyncBuild.has_value()
                    || (!retiredEngines.empty() && delegatedReaders.load(std::memory_order_seq_cst) == 0);
            });
            if (asyncBuildStopping) return;
            request = std::move(queuedAsyncBuild);
            queuedAsyncBuild.reset();
            if (delegatedReaders.load(std::memory_order_seq_cst) == 0)
                retired.swap(retiredEngines);
        }
        retired.clear();
        if (!request) continue;

        asyncBuildRunningGeneration.store(request->generation, std::memory_order_release);
        struct RunningBuildScope
        {
            std::atomic<std::uint64_t>& generation;
            std::uint64_t expected;
            ~RunningBuildScope()
            {
                generation.compare_exchange_strong(expected, 0, std::memory_order_acq_rel);
            }
        } runningBuild { asyncBuildRunningGeneration, request->generation };

        juce::File resampler, wavtool, modelDirectory;
        UtauOutputEngine outputEngine;
        backend::OrtExecutionConfig inference;
        juce::String auditionTrack;
        std::vector<juce::String> selectedNotes;
        std::unordered_map<std::string, std::shared_ptr<RenderedClip>> reusableCache;
        std::unordered_map<std::string, std::shared_ptr<RenderedClip>> playbackFallback;
        std::unordered_set<std::string> renderedNoteHistory;
        {
            const juce::ScopedReadLock guard(renderLock);
            resampler = utauResamplerFile; wavtool = utauWavtoolFile;
            outputEngine = defaultUtauOutputEngine; modelDirectory = hifiganModelDirectory;
            inference = inferenceConfiguration; auditionTrack = auditionTrackId;
            selectedNotes.reserve(utauRenderNoteSelection.size());
            for (const auto& id : utauRenderNoteSelection) selectedNotes.emplace_back(id);
            for (const auto& [key, entry] : renderCache)
                if (entry != nullptr && entry->ready.load(std::memory_order_acquire)
                    && entry->finished.load(std::memory_order_acquire))
                    reusableCache.emplace(key, entry);
            for (const auto& [id, entry] : playbackFallbackByClip)
                if (entry != nullptr && entry->ready.load(std::memory_order_acquire))
                    playbackFallback.emplace(id, entry);
            renderedNoteHistory = utauRenderedNoteHistory;
        }
        {
            const DelegateReadGuard active(*this);
            if (active.get() != nullptr)
            {
                const juce::ScopedReadLock guard(active.get()->renderLock);
                reusableCache.clear();
                playbackFallback.clear();
                renderedNoteHistory = active.get()->utauRenderedNoteHistory;
                for (const auto& [key, entry] : active.get()->renderCache)
                    if (entry != nullptr && entry->ready.load(std::memory_order_acquire)
                        && entry->finished.load(std::memory_order_acquire))
                        reusableCache.emplace(key, entry);
                for (const auto& [id, entry] : active.get()->playbackFallbackByClip)
                    if (entry != nullptr && entry->ready.load(std::memory_order_acquire))
                        playbackFallback.emplace(id, entry);
            }
        }
        std::shared_ptr<AudioEngine> candidate;
        try
        {
            candidate = std::make_shared<AudioEngine>(false);
            candidate->buildGenerationSource = &asyncBuildGeneration;
            candidate->buildGenerationExpected = request->generation;
            candidate->renderCache = std::move(reusableCache);
            candidate->playbackFallbackByClip = std::move(playbackFallback);
            candidate->utauRenderedNoteHistory = std::move(renderedNoteHistory);
            candidate->setUtauResamplerFile(resampler);
            candidate->setUtauOutputDefaults(outputEngine, wavtool);
            candidate->setHifiganModelDirectory(modelDirectory);
            candidate->setInferenceConfiguration(inference.requested, inference.deviceIndex);
            candidate->setAuditionTrack(auditionTrack);
            candidate->setUtauRenderNoteSelection(selectedNotes);
            candidate->prepareToPlay(512, outputSampleRate.load(std::memory_order_acquire));
            candidate->setPosition(position());
            candidate->setPlayUntil(playUntilSeconds.load(std::memory_order_acquire));
            candidate->syncProject(*request->project, request->diffSingerExport, request->component);
        }
        catch (...)
        {
            if (asyncBuildGeneration.load(std::memory_order_acquire) == request->generation
                && !asyncBuildStopping.load(std::memory_order_acquire))
            {
                asyncBuildFailed.store(true, std::memory_order_release);
                asyncBuildPending.store(false, std::memory_order_release);
                sendChangeMessage();
            }
            continue;
        }

        if (asyncBuildGeneration.load(std::memory_order_acquire) != request->generation)
        {
            candidate->removeChangeListener(this);
            continue;
        }
        bool resume = false;
        std::shared_ptr<AudioEngine> previous;
        {
            const std::lock_guard<std::mutex> ownerGuard(delegatedOwnerMutex);
            if (asyncBuildGeneration.load(std::memory_order_acquire) != request->generation
                || asyncBuildStopping.load(std::memory_order_acquire))
            {
                candidate->removeChangeListener(this);
                continue;
            }
            resume = isPlaying();
            const auto publishPosition = position();
            candidate->addChangeListener(this);
            previous = std::move(delegatedOwner);
            delegatedOwner = std::move(candidate);
            delegatedOwner->prepareToPlay(0, outputSampleRate.load(std::memory_order_acquire));
            delegatedEngine.store(delegatedOwner.get(), std::memory_order_seq_cst);
            delegatedOwner->setPosition(publishPosition);
            playing.store(resume, std::memory_order_release);
            if (resume) delegatedOwner->play();
            asyncBuildFailed.store(false, std::memory_order_release);
            asyncBuildPending.store(false, std::memory_order_release);
        }
        if (previous)
        {
            previous->removeChangeListener(this);
            const std::lock_guard<std::mutex> guard(asyncBuildMutex);
            retiredEngines.push_back(std::move(previous));
            asyncBuildWake.notify_one();
        }
        sendChangeMessage();
    }
}

void AudioEngine::changeListenerCallback(juce::ChangeBroadcaster* source)
{
    if (source != this) sendChangeMessage();
}

bool AudioEngine::ensureOutputDevice(juce::String& error)
{
    const auto hasOutput = [this]
    {
        const auto* device = deviceManager.getCurrentAudioDevice();
        return device != nullptr
            && device->getActiveOutputChannels().countNumberOfSetBits() > 0;
    };
    if (hasOutput())
    {
        error.clear();
        return true;
    }
    // A driver may appear after startup (USB interface connected, Bluetooth
    // endpoint enabled, or Windows device service restarted).  Retry here so
    // Play does not enter a false playing state with no callback to advance
    // the transport.
    startupLog("AudioEngine: opening output device");
    error = deviceManager.initialiseWithDefaultDevices(0, 2);
    startupLog("AudioEngine: device initialisation returned: " + error);
    if (hasOutput())
    {
        error.clear();
        return true;
    }
    if (error.isEmpty()) error = "No audio output device is available";
    return false;
}

void AudioEngine::restoreDeviceState(juce::PropertiesFile& properties)
{
    const auto saved = properties.getValue("audio.deviceState");
    if (saved.isEmpty()) return;
    const auto xml = juce::parseXML(saved);
    if (xml == nullptr) return;
    startupLog("AudioEngine: restoring saved device");
    deviceManager.initialise(0, 2, xml.get(), true);
    startupLog("AudioEngine: saved device returned");
}

void AudioEngine::saveDeviceState(juce::PropertiesFile& properties) const
{
    if (const auto state = deviceManager.createStateXml())
    {
        properties.setValue("audio.deviceState", state->toString());
        properties.saveIfNeeded();
    }
}

void AudioEngine::prepareToPlay(int, double sampleRate)
{
    outputSampleRate.store(sampleRate > 0.0 ? sampleRate : 48'000.0);
    const DelegateReadGuard delegated(*this);
    if (delegated.get()) delegated.get()->prepareToPlay(0, sampleRate);
}

void AudioEngine::releaseResources()
{
}

std::optional<double> AudioEngine::probeDuration(const juce::File& file)
{
    if (auto reader = std::unique_ptr<juce::AudioFormatReader>(formatManager.createReaderFor(file)))
        return static_cast<double>(reader->lengthInSamples) / reader->sampleRate;
    return std::nullopt;
}

bool AudioEngine::setAuditionFile(const juce::File& file)
{
    auto reader = std::shared_ptr<juce::AudioFormatReader>(formatManager.createReaderFor(file));
    if (reader == nullptr) return false;
    stop();
    const auto savedProjectPosition = position();
    {
        const juce::ScopedWriteLock guard(renderLock);
        auditionReader = std::move(reader);
        auditionScratch.setSize(juce::jlimit(1, 2, static_cast<int>(auditionReader->numChannels)), 2);
        // Only on the way in: swapping one audition file for another must not
        // overwrite the project position with an audition one.
        if (!auditionMode.exchange(true))
            projectTimelineSample.store(static_cast<juce::int64>(savedProjectPosition * outputSampleRate.load()));
    }
    timelineSample.store(0);
    sendChangeMessage();
    return true;
}

void AudioEngine::clearAuditionFile()
{
    stop();
    {
        const juce::ScopedWriteLock guard(renderLock);
        auditionReader.reset();
        auditionScratch.setSize(0, 0);
        auditionMode.store(false);
    }
    // Back on the project's own timeline, standing where it was left.  Zeroing
    // it here sent the playhead to the beginning every time the sample editor
    // was closed, and the next zoom then dragged the whole view after it.
    timelineSample.store(projectTimelineSample.load());
    const auto restoredPosition = static_cast<double>(timelineSample.load()) / outputSampleRate.load();
    const DelegateReadGuard delegated(*this);
    if (delegated.get()) delegated.get()->setPosition(restoredPosition);
    renderService.setPlaybackPosition(position());
    sendChangeMessage();
}

bool AudioEngine::clipsJoinAt(const ClipData& clip, const ClipData& neighbour,
                              bool asNext)
{
    if (clip.notes.empty()) return false;
    // Melodyne places the two elements of a pitch join exactly back to back,
    // so a seam that is not touching is not one of them however the notes are
    // marked.  Two milliseconds is the same tolerance the fades use.
    const auto overlap = asNext
        ? clip.startSeconds + clip.durationSeconds - neighbour.startSeconds
        : neighbour.startSeconds + neighbour.durationSeconds - clip.startSeconds;
    if (std::abs(overlap) > 0.002) return false;
    return asNext ? clip.notes.back().connectedToNext
                  : clip.notes.front().connectedToPrevious;
}

namespace
{
// One bucket per millisecond of the note, holding the extremes of the samples
// inside it.  A bucket is what a waveform is drawn from, and a millisecond is
// finer than any zoom this roll offers, so the peaks survive zooming in
// without the whole rendered buffer being kept around to be re-read.
UtauNoteWaveform measureNoteWaveform(const juce::AudioBuffer<float>& buffer,
                                     double sampleRate, double startInBuffer,
                                     double durationSeconds,
                                     const std::function<float(double)>& gainAt = {},
                                     double leadInSeconds = 0.0,
                                     const std::function<float(double)>& fadesAt = {})
{
    UtauNoteWaveform waveform;
    waveform.durationSeconds = durationSeconds;
    if (sampleRate <= 0.0 || durationSeconds <= 0.0 || buffer.getNumSamples() <= 0)
        return waveform;
    const auto buckets = std::max(1, static_cast<int>(std::ceil(durationSeconds * 1000.0)));
    waveform.minima.assign(static_cast<std::size_t>(buckets), 0.0f);
    waveform.maxima.assign(static_cast<std::size_t>(buckets), 0.0f);
    waveform.unshapedMinima.assign(static_cast<std::size_t>(buckets), 0.0f);
    waveform.unshapedMaxima.assign(static_cast<std::size_t>(buckets), 0.0f);
    const auto first = static_cast<juce::int64>(std::llround(startInBuffer * sampleRate));
    const auto samples = static_cast<juce::int64>(std::llround(durationSeconds * sampleRate));
    for (int bucket = 0; bucket < buckets; ++bucket)
    {
        const auto from = first + samples * bucket / buckets;
        const auto to = first + samples * (bucket + 1) / buckets;
        auto low = 0.0f;
        auto high = 0.0f;
        auto bareLow = 0.0f;
        auto bareHigh = 0.0f;
        for (auto index = std::max<juce::int64>(0, from);
             index < std::min<juce::int64>(to, buffer.getNumSamples()); ++index)
            for (int channel = 0; channel < buffer.getNumChannels(); ++channel)
            {
                const auto sample = buffer.getSample(channel, static_cast<int>(index));
                // Read where this sample is: the piece begins a lead-in before
                // the note, and both gains are measured from the note.
                const auto localSeconds = static_cast<double>(index) / sampleRate
                    - leadInSeconds;
                // The piece before the envelope, but with the fades the mix
                // puts on it regardless: what the envelope lane's line acts
                // on, which stops where the next note takes over.
                const auto bare = fadesAt ? sample * fadesAt(localSeconds) : sample;
                bareLow = std::min(bareLow, bare);
                bareHigh = std::max(bareHigh, bare);
                // And with everything, envelope included: what is heard of it.
                const auto value = gainAt ? sample * gainAt(localSeconds) : sample;
                low = std::min(low, value);
                high = std::max(high, value);
            }
        waveform.minima[static_cast<std::size_t>(bucket)] = low;
        waveform.maxima[static_cast<std::size_t>(bucket)] = high;
        waveform.unshapedMinima[static_cast<std::size_t>(bucket)] = bareLow;
        waveform.unshapedMaxima[static_cast<std::size_t>(bucket)] = bareHigh;
    }
    return waveform;
}
}

std::uint64_t AudioEngine::utauNoteRenderHash(const NoteData& note)
{
    return noteRenderHashImpl(note);
}

std::uint64_t AudioEngine::utauNoteAudioHash(const NoteData& note)
{
    return noteRenderHashImpl(note, false);
}

std::uint64_t AudioEngine::utauNotePhonemeHash(const NoteData& note)
{
    // Envelope/FLAG edits do not change phoneme placement. Keep the editable
    // spans available while the asynchronous audio render catches up.
    NoteData timing;
    timing.label=note.label; timing.startSeconds=note.startSeconds;
    timing.durationSeconds=note.durationSeconds; timing.midiNote=note.midiNote;
    timing.cvvcBoundaries=note.cvvcBoundaries;
    timing.utauSplice=note.utauSplice;
    timing.utauConsonantVelocity=note.utauConsonantVelocity;
    timing.utauPreutteranceOverrideEnabled=note.utauPreutteranceOverrideEnabled;
    timing.utauPreutteranceSeconds=note.utauPreutteranceSeconds;
    timing.utauOverlapOverrideEnabled=note.utauOverlapOverrideEnabled;
    timing.utauOverlapSeconds=note.utauOverlapSeconds;
    timing.utauOto=note.utauOto; timing.utauStpSeconds=note.utauStpSeconds;
    return noteRenderHashImpl(timing, false);
}

std::uint64_t AudioEngine::utauPhonemeMixContextHash(const TrackData& track)
{
    auto hash = static_cast<std::uint64_t>(track.voicebankDirectory.getFullPathName().hashCode64());
    const auto add = [&](std::uint64_t value) { hash ^= value + 0x9e3779b97f4a7c15ULL + (hash<<6) + (hash>>2); };
    if (track.chineseCvvc) { add(164); add(track.cvvcCurveCrossfade); }
    add(static_cast<std::uint64_t>(track.outputEngine));
    add(static_cast<std::uint64_t>(track.utauConsonantVelocity));
    add(static_cast<std::uint64_t>(track.utauMode));
    add(static_cast<std::uint64_t>(track.chineseCvvc));
    add(static_cast<std::uint64_t>(track.outputResampler.getFullPathName().hashCode64()));
    for (const auto& clip : track.clips)
    {
        add(static_cast<std::uint64_t>(std::llround(clip.startSeconds*1000000)));
        for (const auto& note : clip.notes) add(utauNotePhonemeHash(note));
    }
    return hash;
}

std::vector<backend::UtauNoteRenderSpec> AudioEngine::utauRequestNotesForClip(
    const ProjectData& project, const juce::String& clipId)
{
    for (const auto& track : project.tracks) for (const auto& clip : track.clips)
        if (clip.id == clipId) return makeUtauRequest(clip, track, {}, project).notes;
    return {};
}

std::vector<backend::UtauNoteRenderSpec> AudioEngine::diagnosticUtauRequestNotes(
    const ProjectData& project, const juce::String& clipId,
    const std::vector<juce::String>& selection)
{
    for (const auto& track : project.tracks)
        for (const auto& clip : track.clips)
            if (clip.id == clipId)
            {
                if (selection.empty()) return makeUtauRequest(clip, track, {}, project).notes;
                if (trackIsDiffSinger(track) || (track.chineseCvvc && track.utauMode == UtauMode::classic))
                {
                    auto context=clip;
                    for (auto& note:context.notes)
                        if (std::find(selection.begin(),selection.end(),note.id)==selection.end()) note.gain=0;
                    return makeUtauRequest(context,track,{},project).notes;
                }
                auto requestClip = clip;
                std::erase_if(requestClip.notes, [&selection](const auto& note)
                {
                    return std::find(selection.begin(), selection.end(), note.id)
                        == selection.end();
                });
                startRequestAtSelection(requestClip);
                return makeUtauRequest(requestClip, track, {}, project).notes;
            }
    return {};
}

backend::RequestedVoicebankFamily AudioEngine::diagnosticUtauRequestedFamily(
    const ProjectData& project, const juce::String& clipId)
{
    for (const auto& track : project.tracks)
        for (const auto& clip : track.clips)
            if (clip.id == clipId) return makeUtauRequest(clip, track, {}, project).requestedFamily;
    return backend::RequestedVoicebankFamily::legacyAuto;
}

std::string AudioEngine::diagnosticUtauRenderKey(const ProjectData& project,
                                               const juce::String& clipId, UtauOutputEngine defaultEngine,
    const juce::File& resampler, const juce::File& wavtool)
{
    for (const auto& track : project.tracks)
        for (const auto& clip : track.clips)
            if (clip.id == clipId) return renderKey(clip, track, {}, {}, resampler, {}, defaultEngine, wavtool, nullptr, &project.nativeConnections);
    return {};
}

std::shared_ptr<const std::vector<UtauNoteWaveform>>
    AudioEngine::utauNoteWaveforms() const
{
    const DelegateReadGuard delegated(*this);
    if (delegated.get()) return delegated.get()->utauNoteWaveforms();
    const juce::ScopedLock guard(utauWaveformLock);
    return utauWaveformSnapshot;
}

void AudioEngine::refreshUtauWaveformSnapshot()
{
    auto collected = std::make_shared<std::vector<UtauNoteWaveform>>();
    {
        const juce::ScopedReadLock guard(renderLock);
        for (const auto& loaded : loadedClips)
        {
            // The last render that was ready, which is the one being heard --
            // so an edit that has not finished rendering leaves the notes it
            // did not touch showing what they still sound like.
            const auto& entry = loaded->rendered != nullptr
                                && loaded->rendered->ready.load(std::memory_order_acquire)
                ? loaded->rendered : loaded->fallbackRendered;
            if (entry == nullptr || !entry->ready.load(std::memory_order_acquire)) continue;
            const juce::ScopedLock sliceGuard(entry->sliceLock);
            for (const auto& waveform : entry->utauWaveforms) {
                collected->push_back(waveform);
                // A fallback can belong to a previous bank/phrase/pitch context.
                if (entry != loaded->rendered) collected->back().diffSingerParameters.clear();
            }
        }
    }
    const juce::ScopedLock guard(utauWaveformLock);
    utauWaveformSnapshot = std::move(collected);
}

std::uint64_t AudioEngine::nativeClipWaveformHash(const ClipData& viewClip, const TrackData& track,
    const std::vector<NativeVirtualGroup>* virtualGroups)
{
    const auto clip = nativeAudioPreviewClip(viewClip);
    juce::MemoryOutputStream stream;
    writeNativePitchContext(stream, clip, track);
    if(track.pitchAlgorithm==PitchAlgorithm::mld5)stream.writeString(backend::Mld5Renderer::implementationId);
    writeMld5SourceSessionContext(stream,clip,track);
    stream.writeString(track.id); stream.writeString(clip.sourceFile.getFullPathName());
    stream.writeDouble(clip.startSeconds); stream.writeDouble(clip.sourceOffsetSeconds);
    stream.writeDouble(clip.sourceDurationSeconds); stream.writeDouble(clip.durationSeconds);
    stream.writeInt(static_cast<int>(track.pitchAlgorithm));
    stream.writeInt(static_cast<int>(track.stretchAlgorithm));
    stream.writeInt(static_cast<int>(track.renderOrder)); stream.writeBool(track.mergeContiguousSource); stream.writeBool(track.normalizeVolume);
    stream.writeBool(track.nsfSmoothPitchTransitions);
    stream.writeBool(track.nsfNoiseProtection);
    stream.writeInt64(static_cast<juce::int64>(clip.sourceTimeMap.size()));
    for(const auto& point:clip.sourceTimeMap)
    {stream.writeDouble(point.targetSeconds);stream.writeDouble(point.sourceSeconds);}
    stream.writeInt64(static_cast<juce::int64>(clip.notes.size()));
    for(const auto& note:clip.notes) writeNoteRenderFields(stream,note);
    // Only groups that actually own one of this clip's notes affect its audio.
    if(virtualGroups!=nullptr)
        for(const auto& group:*virtualGroups)
        {
            if(group.trackId!=track.id)continue;
            const auto owns=std::any_of(clip.notes.begin(),clip.notes.end(),[&](const auto& note)
            {return std::find(group.orderedNoteIds.begin(),group.orderedNoteIds.end(),note.id)!=group.orderedNoteIds.end();});
            // A disabled group contributes nothing to the audio, so it must
            // leave the original waveform identity byte-for-byte untouched.
            if(!owns||!group.enabled)continue;
            stream.writeString("native-source-assembly-v1");
            // Assembly bakes author amplitude BEFORE the one neural decode.
            // Stamp all selected physical owners, including inherited envelopes.
            for(const auto& id:group.orderedNoteIds)
                for(const auto& parent:track.clips)for(const auto& note:parent.notes)if(note.id==id)
                {
                    const ClipData* owner=parent.parts.empty()?&parent:nullptr;
                    for(const auto& part:parent.parts)if(part.id==note.clipPartId)owner=&part;
                    if(!owner)continue;
                    stream.writeFloat(owner->gain);stream.writeDouble(owner->fadeInSeconds);stream.writeDouble(owner->fadeOutSeconds);
                    stream.writeDouble(owner->crossfadeInSeconds);stream.writeDouble(owner->crossfadeOutSeconds);
                    juce::ValueTree gain("AssemblyAuthorGain");writeClipGainEnvelope(gain,*owner);gain.writeToStream(stream);
                }
            writeNativeVirtualWaveformPeers(stream,track,group,[](auto& output,const auto& note,double origin){writeNoteRenderFields(output,note,true,origin);});
            stream.writeString(group.id);
            stream.writeBool(group.automaticPitch);stream.writeDouble(group.pitchDurationSeconds);
            if(group.sharedPitch)stream.writeString("shared-virtual-pitch-v1");
            if(group.pitchCurveEncoding!=1)stream.writeInt(group.pitchCurveEncoding);
            for(const auto& id:group.orderedNoteIds)stream.writeString(id);
            stream.writeDouble(group.pitchFromOffsetSeconds);stream.writeDouble(group.pitchToOffsetSeconds);
            if(!group.handoverWindows.empty())
            {
                stream.writeString("virtual-handover-windows-v1");stream.writeInt64(static_cast<juce::int64>(group.handoverWindows.size()));
                for(const auto& window:group.handoverWindows)
                {stream.writeString(window.leftNoteId);stream.writeString(window.rightNoteId);stream.writeDouble(window.fromOffsetSeconds);stream.writeDouble(window.toOffsetSeconds);}
            }
            for(const auto& hop:group.hopPitchCurves)
            {
                stream.writeString(hop.leftNoteId);stream.writeString(hop.rightNoteId);stream.writeInt(hop.pitchCurveEncoding);
                stream.writeDouble(hop.pitchFromOffsetSeconds);stream.writeDouble(hop.pitchToOffsetSeconds);
                for(const auto& point:hop.pitchCurve){stream.writeDouble(point.timeSeconds);stream.writeFloat(point.targetMidi);stream.writeInt(int(point.shape));stream.writeFloat(point.bezierX1);stream.writeFloat(point.bezierY1);stream.writeFloat(point.bezierX2);stream.writeFloat(point.bezierY2);stream.writeBool(point.highPrecisionBezier);}
            }
            for(const auto& point:group.pitchCurve)
            {
                stream.writeDouble(point.timeSeconds);stream.writeFloat(point.targetMidi);
                stream.writeInt(static_cast<int>(point.shape));
                stream.writeDouble(point.bezierX1);stream.writeDouble(point.bezierY1);
                stream.writeDouble(point.bezierX2);stream.writeDouble(point.bezierY2);stream.writeBool(point.highPrecisionBezier);
            }
        }
    std::uint64_t hash=1469598103934665603ull;
    const auto* bytes=static_cast<const unsigned char*>(stream.getData());
    for(std::size_t i=0;i<stream.getDataSize();++i){hash^=bytes[i];hash*=1099511628211ull;}
    return hash;
}

std::shared_ptr<const std::vector<NativeRenderedWaveform>> AudioEngine::nativeClipWaveforms() const
{
    const DelegateReadGuard delegated(*this);
    if (delegated.get()) return delegated.get()->nativeClipWaveforms();
    const juce::ScopedLock guard(nativeWaveformLock);return nativeWaveformSnapshot;
}

void AudioEngine::refreshNativeWaveforms()
{
    const DelegateReadGuard delegated(*this);
    if (delegated.get()) { delegated.get()->refreshNativeWaveforms(); return; }
    const auto generation=nativeWaveformGeneration->load(std::memory_order_acquire);
    if(generation==nativeWaveformSnapshotGeneration)return;
    nativeWaveformSnapshotGeneration=generation;
    auto collected=std::make_shared<std::vector<NativeRenderedWaveform>>();
    {
        const juce::ScopedReadLock guard(renderLock);
        for(const auto& loaded:loadedClips)
        {
            // Old fallback audio may still be heard while rebuilding. It is
            // never labelled as the new render in the tuning editor.
            const auto& entry=loaded->rendered;
            if(loaded->nativeWaveformHash==0||!entry||!entry->ready.load(std::memory_order_acquire)
                ||!entry->nativePeaks)continue;
            if(loaded->virtualBindings.empty()){collected->push_back({loaded->nativeWaveformHash,entry->nativePeaks});continue;}
            // Read the same assembly output the mixer/export consumes. Never
            // advertise the now-suppressed per-source render as the group sound.
            bool assembledReady=true;
            for(const auto& binding:loaded->virtualBindings)
            {
                const auto id="__virtual-source-assembly/"+binding.plan->members.front().noteId;
                const auto output=std::find_if(loadedClips.begin(),loadedClips.end(),[&](const auto& value){return value->clip.id==id;});
                if(output==loadedClips.end()||!(*output)->rendered||!(*output)->rendered->ready.load(std::memory_order_acquire)){assembledReady=false;break;}
            }
            if(!assembledReady)continue;
            if(loaded->contributionPeaksEntry!=entry.get())
            {
                loaded->contributionPeaks.reset();
                if(const auto cached=contributionPeakCache.find(loaded->nativeWaveformHash);cached!=contributionPeakCache.end()&&cached->second.entry.lock()==entry)
                    loaded->contributionPeaks=cached->second.peaks.lock();
                if(!loaded->contributionPeaks)
                {
                const auto origin=loaded->clip.startSeconds+entry->timelineOffsetSeconds;
                const auto originSamples=origin*entry->sampleRate;
                const bool onGrid=std::isfinite(originSamples)&&std::abs(originSamples-std::round(originSamples))<1.e-7;
                auto composite=entry->buffer;
                for(int sample=0;sample<composite.getNumSamples();++sample)
                {
                    const auto absolute=onGrid?(std::round(originSamples)+sample)/entry->sampleRate:origin+sample/entry->sampleRate;
                    const auto local=absolute-loaded->clip.startSeconds;
                    const auto* binding=virtualBindingAt(*loaded,local,absolute);if(!binding)continue;
                    const auto id="__virtual-source-assembly/"+binding->plan->members.front().noteId;
                    const auto output=std::find_if(loadedClips.begin(),loadedClips.end(),[&](const auto& value){return value->clip.id==id;});
                    const auto& assembled=*(*output)->rendered;
                    const auto position=(absolute-(*output)->clip.startSeconds)*assembled.sampleRate;
                    float partition=0,total=0;
                    for(std::size_t i=0;i<binding->plan->members.size();++i)
                    {
                        const auto weight=float(nativeVirtualMemberContribution(*binding->plan,i,absolute));total+=weight;
                        if(i==binding->member)partition=weight;
                    }
                    partition=total>1.e-9f?partition/total:0.f; // display-only shares sum to one
                    for(int ch=0;ch<composite.getNumChannels();++ch)
                    {
                        float value=0;
                        if(position>=0&&position<assembled.buffer.getNumSamples())
                        {
                            const auto a=int(position),b=std::min(a+1,assembled.buffer.getNumSamples()-1);
                            const auto c=std::min(ch,assembled.buffer.getNumChannels()-1);
                            value=std::lerp(assembled.buffer.getSample(c,a),assembled.buffer.getSample(c,b),float(position-a));
                        }
                        composite.setSample(ch,sample,value*partition);
                    }
                }
                loaded->contributionPeaks=measureNativeRenderedPeaks(composite,entry->sampleRate);
                contributionPeakCache[loaded->nativeWaveformHash]={entry,loaded->contributionPeaks};
                }
                loaded->contributionPeaksEntry=entry.get();
            }
            collected->push_back({loaded->nativeWaveformHash,loaded->contributionPeaks});
        }
    }
    std::erase_if(contributionPeakCache,[](const auto& item){return item.second.entry.expired()||item.second.peaks.expired();});
    const juce::ScopedLock guard(nativeWaveformLock);nativeWaveformSnapshot=std::move(collected);
}

std::vector<std::vector<const ClipData*>> AudioEngine::glideChains(
    const std::vector<const ClipData*>& orderedClips)
{
    const auto count = orderedClips.size();
    const auto usable = [](const ClipData& clip)
    {
        return !clip.muted && !clip.notes.empty() && clip.sourceFile.existsAsFile();
    };
    std::vector<std::vector<const ClipData*>> chains;
    std::vector<bool> taken(count, false);
    for (std::size_t index = 0; index < count; ++index)
    {
        if (taken[index]) continue;
        const auto& start = *orderedClips[index];
        if (!start.glideConnectedToNext || !usable(start)) continue;
        std::vector<const ClipData*> chain { &start };
        taken[index] = true;
        const auto* cursor = &start;
        for (;;)
        {
            // The successor need not be the next clip in start order: it is
            // the one whose own preceding join says it is glide-connected and
            // whose source range continues this clip's, on the same recording.
            const ClipData* found = nullptr;
            std::size_t foundAt = 0;
            for (std::size_t other = 0; other < count; ++other)
                if (!taken[other] && usable(*orderedClips[other])
                    && orderedClips[other]->sourceFile == cursor->sourceFile
                    && orderedClips[other]->glideConnectedFromPrevious
                    && std::abs(orderedClips[other]->sourceOffsetSeconds
                        - (cursor->sourceOffsetSeconds + cursor->sourceDurationSeconds)) <= 0.01)
                {
                    found = orderedClips[other];
                    foundAt = other;
                    break;
                }
            if (found == nullptr) break;
            chain.push_back(found);
            taken[foundAt] = true;
            cursor = found;
            if (!cursor->glideConnectedToNext) break;
        }
        // One clip on its own is not a phrase, so it goes down the ordinary
        // per-clip path instead; release it so a later chain may still take it.
        if (chain.size() >= 2)
            chains.push_back(std::move(chain));
        else
            taken[index] = false;
    }
    return chains;
}

int AudioEngine::diagnosticMergedPhraseCount() const
{
    const DelegateReadGuard delegated(*this);
    if (delegated.get()) return delegated.get()->diagnosticMergedPhraseCount();
    const juce::ScopedReadLock guard(renderLock);
    auto phrases = 0;
    for (const auto& [key, entry] : renderCache)
        if (key.rfind("merged|", 0) == 0) ++phrases;
    return phrases;
}

juce::var AudioEngine::diagnosticMld5SourceSessions() const
{
    const DelegateReadGuard delegated(*this);
    if (delegated.get()) return delegated.get()->diagnosticMld5SourceSessions();
    const juce::ScopedReadLock guard(renderLock);return juce::var(mld5SourceSessionTrace);
}

std::vector<float> AudioEngine::diagnosticNativeTargetMidi(
    const ProjectData& project, int trackIndex, int clipIndex)
{
    if (trackIndex < 0 || trackIndex >= static_cast<int>(project.tracks.size()))
        return {};
    const auto& track = project.tracks[static_cast<std::size_t>(trackIndex)];
    if (clipIndex < 0 || clipIndex >= static_cast<int>(track.clips.size()))
        return {};
    const auto& clip = track.clips[static_cast<std::size_t>(clipIndex)];
    if(std::any_of(project.nativeVirtualGroups.begin(),project.nativeVirtualGroups.end(),[](const auto& group){return group.enabled;}))
    {
        ProjectData projected;std::vector<NativeVirtualRenderGroup> groups;juce::String error;
        if(!prepareNativeVirtualRender(project,projected,groups,error))return {};
        const auto& renderTrack=projected.tracks[static_cast<std::size_t>(trackIndex)];
        const auto& renderClip=renderTrack.clips[static_cast<std::size_t>(clipIndex)];
        auto lines=sharedPitchLines(renderTrack,projected.nativeConnections);
        lines=overlayResolvedConnectionPitchCurves(renderTrack,std::move(lines),nativeVirtualResolvedPitchCurves(groups,renderTrack.id));
        std::vector<ResolvedConnectionPitchCurve> continuity;
        for(const auto& group:groups)if(group.trackId==renderTrack.id)
        {auto curves=nativeVirtualContinuityCurves(renderTrack,group.id,group.plan,lines);continuity.insert(continuity.end(),curves.begin(),curves.end());}
        if(!continuity.empty())lines=overlayResolvedConnectionPitchCurves(renderTrack,std::move(lines),continuity);
        for(const auto& group:groups)if(group.trackId==renderTrack.id)bindNativeVirtualSinglePitch(lines,renderTrack,group.id,group.plan);
        return makeRenderRequest(renderClip,renderTrack,{}, {},false,false,&lines).targetMidi;
    }
    const auto lines = sharedPitchLines(track, project.nativeConnections);
    const auto request = makeRenderRequest(clip, track, juce::File{},
                                           backend::OrtExecutionConfig{}, false, false, &lines);
    return request.targetMidi;
}
backend::Mld5FileRenderRequest AudioEngine::diagnosticNativeRequest(const ClipData& clip,const TrackData& track)
{return makeRenderRequest(clip,track,{},{});}

void AudioEngine::syncProject(const ProjectData& project, bool diffSingerExport,
                              WavExportComponent component)
{
    if (asyncCoordinator) retireDelegatedEngine();
    {
        const juce::ScopedWriteLock guard(renderLock);
        renderComponent = component;
        componentExportError = component == WavExportComponent::full ? juce::String{}
            : componentExportIssue(project, utauResamplerFile, {},
                std::vector<juce::String>(utauRenderNoteSelection.begin(), utauRenderNoteSelection.end()),
                {}, auditionTrackId, defaultUtauOutputEngine);
        rebuildLoadedClips(project, diffSingerExport);
        auto contentDuration = 0.0;
        for (const auto& track : project.tracks)
            for (const auto& clip : track.clips)
                if (!clip.muted)
                    contentDuration = std::max(contentDuration, clip.startSeconds + clip.durationSeconds);
        projectDurationSeconds.store(contentDuration);
    }
    if (asyncCoordinator)
    {
        const std::lock_guard<std::mutex> guard(asyncBuildMutex);
        if (!latestAsyncBuild) asyncBuildPending.store(false, std::memory_order_release);
    }
}

bool AudioEngine::trackIsAudible(bool muted, bool solo, bool anySolo,
                                 bool referenceOnly, bool beingWorkedOn)
{
    if (muted) return false;
    if (anySolo && !solo) return false;
    // A material track is there to be worked against, not to be part of the
    // piece: it sounds while it is the one in hand and never when anything
    // else is playing.
    if (referenceOnly && !beingWorkedOn) return false;
    return true;
}

void AudioEngine::setAuditionTrack(const juce::String& trackId)
{
    const juce::ScopedWriteLock guard(renderLock);
    auditionTrackId = trackId;
    {
        const std::lock_guard<std::mutex> ownerGuard(delegatedOwnerMutex);
        const DelegateReadGuard delegated(*this);
        if (delegated.get()) delegated.get()->setAuditionTrack(trackId);
    }
    refreshPendingAsyncBuild();
}

void AudioEngine::setUtauRenderNoteSelection(const std::vector<juce::String>& noteIds)
{
    const juce::ScopedWriteLock guard(renderLock);
    // A normal marquee is an exact audition scope.  Keeping old IDs here made
    // every later marquee silently accumulate historical notes and caused the
    // rendered phrase to disagree with the visible selection.  Shift-marquee
    // is already represented by noteIds containing both old and new notes.
    ++utauRenderRequestGeneration;
    utauRenderNoteSelection.clear();
    for (const auto& id : noteIds)
        if (id.isNotEmpty())
        {
            utauRenderNoteSelection.insert(id.toStdString());
            utauRenderedNoteHistory.insert(id.toStdString());
        }
    {
        const std::lock_guard<std::mutex> ownerGuard(delegatedOwnerMutex);
        const DelegateReadGuard delegated(*this);
        if (delegated.get()) delegated.get()->setUtauRenderNoteSelection(noteIds);
    }
    refreshPendingAsyncBuild();
}

int AudioEngine::selectEveryUtauNote(const ProjectData& project)
{
    std::vector<juce::String> everyNote;
    for (const auto& track : project.tracks)
        if (!track.accompaniment && track.pitchAlgorithm == PitchAlgorithm::utau)
            for (const auto& clip : track.clips)
                for (const auto& note : clip.notes) everyNote.push_back(note.id);
    if (everyNote.empty()) return 0;
    setUtauRenderNoteSelection(everyNote);
    return static_cast<int>(everyNote.size());
}

bool AudioEngine::selectAllRenderedUtauNotes()
{
    const juce::ScopedWriteLock guard(renderLock);
    const std::lock_guard<std::mutex> ownerGuard(delegatedOwnerMutex);
    const DelegateReadGuard delegated(*this);
    if (delegated.get()) return delegated.get()->selectAllRenderedUtauNotes();
    ++utauRenderRequestGeneration;
    utauRenderNoteSelection = utauRenderedNoteHistory;
    return !utauRenderNoteSelection.empty();
}

void AudioEngine::setHifiganModelDirectory(const juce::File& directory)
{
    const juce::ScopedWriteLock guard(renderLock);
    if (hifiganModelDirectory == directory) return;
    hifiganModelDirectory = directory;
    renderCache.clear();
    {
        const std::lock_guard<std::mutex> ownerGuard(delegatedOwnerMutex);
        const DelegateReadGuard delegated(*this);
        if (delegated.get()) delegated.get()->setHifiganModelDirectory(directory);
    }
    refreshPendingAsyncBuild();
}

juce::File AudioEngine::bundledUtauResampler(const juce::File& executableDirectory)
{
    if (executableDirectory == juce::File{}) return {};
    // The engine this application is built to drive, in the two places a
    // portable copy would carry it.  Named outright rather than "any exe
    // here" -- the folder is full of DLLs, and guessing would be worse than
    // nothing.
    for (const auto* relative : { "engines/WCSNDM.exe", "WCSNDM.exe" })
    {
        const auto bundled = executableDirectory.getChildFile(relative);
        if (bundled.existsAsFile()) return bundled;
    }
    return {};
}

juce::File AudioEngine::resolveUtauResampler(const juce::String& configured,
                                             const juce::File& executableDirectory)
{
    // What the caller names wins, so a chosen engine is never quietly swapped.
    // Quotes and padding are tolerated because this often arrives pasted.
    const juce::File chosen(configured.trim().unquoted());
    if (chosen.existsAsFile()) return chosen;
    return bundledUtauResampler(executableDirectory);
}

void AudioEngine::setUtauOutputDefaults(UtauOutputEngine engine, const juce::File& wavtool)
{
    const juce::ScopedWriteLock guard(renderLock);
    const auto selected = engine == UtauOutputEngine::pcNsfHifigan ? engine : UtauOutputEngine::resampler;
    if (defaultUtauOutputEngine == selected && utauWavtoolFile == wavtool) return;
    defaultUtauOutputEngine = selected;
    utauWavtoolFile = wavtool;
    renderCache.clear();
    {
        const std::lock_guard<std::mutex> ownerGuard(delegatedOwnerMutex);
        const DelegateReadGuard delegated(*this);
        if (delegated.get()) delegated.get()->setUtauOutputDefaults(selected, wavtool);
    }
    refreshPendingAsyncBuild();
}

UtauOutputEngine AudioEngine::currentUtauOutputEngine() const
{
    const DelegateReadGuard delegated(*this);
    return delegated.get() ? delegated.get()->currentUtauOutputEngine() : defaultUtauOutputEngine;
}

juce::File AudioEngine::currentUtauWavtoolFile() const
{
    const DelegateReadGuard delegated(*this);
    return delegated.get() ? delegated.get()->currentUtauWavtoolFile() : utauWavtoolFile;
}

juce::String AudioEngine::outputEngineDisplayName(const TrackData& track) const
{
    const DelegateReadGuard delegated(*this);
    if (delegated.get()) return delegated.get()->outputEngineDisplayName(track);
    const juce::ScopedReadLock guard(renderLock);
    if (track.accompaniment || !trackUsesVoicebankSynthesis(track)) return {};
    if (trackIsDiffSinger(track)) return "DiffSinger";
    if (effectiveUtauOutputEngine(track, defaultUtauOutputEngine) == UtauOutputEngine::pcNsfHifigan)
        return juce::String::fromUTF8("HiFisampler（PC-NSF-HiFiGAN）");
    const auto engine = effectiveUtauResampler(track, utauResamplerFile);
    return engine == juce::File{} ? juce::String::fromUTF8("重采样器未配置") : engine.getFileNameWithoutExtension();
}

void AudioEngine::setUtauResamplerFile(const juce::File& executable)
{
    const juce::ScopedWriteLock guard(renderLock);
    // A settings value carried over from another machine names a file that is
    // not there; fall back rather than render through nothing.
    const auto resolved = executable.existsAsFile()
        ? executable
        : bundledUtauResampler(juce::File::getSpecialLocation(
              juce::File::currentExecutableFile).getParentDirectory());
    if (utauResamplerFile == resolved) return;
    utauResamplerFile = resolved;
    renderCache.clear();
    {
        const std::lock_guard<std::mutex> ownerGuard(delegatedOwnerMutex);
        const DelegateReadGuard delegated(*this);
        if (delegated.get()) delegated.get()->setUtauResamplerFile(resolved);
    }
    refreshPendingAsyncBuild();
}

void AudioEngine::setInferenceConfiguration(backend::InferenceBackend inference, int deviceIndex)
{
    const backend::OrtExecutionConfig next {
        inference, deviceIndex, std::max(1, juce::SystemStats::getNumCpus() - 1)
    };
    const juce::ScopedWriteLock guard(renderLock);
    if (inferenceConfiguration.requested == next.requested
        && inferenceConfiguration.deviceIndex == next.deviceIndex
        && inferenceConfiguration.intraOpThreads == next.intraOpThreads)
        return;
    inferenceConfiguration = next;
    renderCache.clear();
    {
        const std::lock_guard<std::mutex> ownerGuard(delegatedOwnerMutex);
        const DelegateReadGuard delegated(*this);
        if (delegated.get()) delegated.get()->setInferenceConfiguration(inference, deviceIndex);
    }
    refreshPendingAsyncBuild();
}

void AudioEngine::rebuildLoadedClips(const ProjectData& originalProject, bool diffSingerExport)
{
    if (asyncBuildWasCancelled()) return;
    const Mld5SessionDigestScope mld5SessionDigests;
    const auto tracePath=juce::SystemStats::getEnvironmentVariable("HACHI_NATIVE_REQUEST_TRACE",{});
    const auto traceStart=tracePath.isNotEmpty()?juce::Time::getMillisecondCounterHiRes():0.;
    const auto trace=[&](const juce::String& stage){if(tracePath.isNotEmpty())juce::File(tracePath).appendText("engine: "+stage+" elapsed_ms="+juce::String(juce::Time::getMillisecondCounterHiRes()-traceStart,3)+"\n");};
    trace("rebuild begin");
    nativeSourceEdgeError.clear();
    nativeScorePrerollStartSeconds.store(0.0);
    // UI and render must identify the AUTHORING waveform, not the ephemeral
    // projection which suppresses internal connected/fade flags. Expand only
    // affected tracks through the existing part authority, never the project.
    std::map<juce::String,std::uint64_t> authorWaveformHashes;
    for(const auto& track:originalProject.tracks)
    {
        if (asyncBuildWasCancelled()) return;
        const auto owns=[&](const ClipData& clip)
        {
            for(const auto& group:originalProject.nativeVirtualGroups)if(group.enabled&&group.trackId==track.id)
                for(const auto& note:clip.notes)if(std::find(group.orderedNoteIds.begin(),group.orderedNoteIds.end(),note.id)!=group.orderedNoteIds.end())return true;
            return false;
        };
        if(std::none_of(track.clips.begin(),track.clips.end(),owns))continue;
        ProjectData oneTrack;oneTrack.tracks.push_back(track);expandProjectClipParts(oneTrack);
        const auto& author=oneTrack.tracks.front();
        for(const auto& clip:author.clips)if(owns(clip))
        {
            if (asyncBuildWasCancelled()) return;
            const auto hash=nativeClipWaveformHash(clip,author,&originalProject.nativeVirtualGroups);
            for(const auto& note:clip.notes)authorWaveformHashes.emplace(note.id,hash);
        }
    }
    trace("author waveform hashes ready");
    std::optional<ProjectData> virtualProjection;
    std::vector<NativeVirtualRenderGroup> virtualGroups;
    if(std::any_of(originalProject.nativeVirtualGroups.begin(),originalProject.nativeVirtualGroups.end(),[](const auto& group){return group.enabled;}))
    {
        virtualProjection.emplace();juce::String error;juce::StringArray unavailable;
        if(!prepareNativeVirtualRender(originalProject,*virtualProjection,virtualGroups,error,&unavailable))
        {
            // An unresolved route must never erase unrelated song audio. Keep
            // the authoring snapshot and expose the error; export remains
            // blocked by the existing render-warning gate until it is fixed.
            nativeSourceEdgeError="Invalid virtual connection: "+error;
            virtualProjection.reset();virtualGroups.clear();
        }
        else if(!unavailable.isEmpty())nativeSourceEdgeError=unavailable.joinIntoString("; ");
    }
    trace("virtual render projection ready");
    const auto& sourceProject=virtualProjection?*virtualProjection:originalProject;
    std::map<juce::String,NativeVirtualBinding> virtualBindings;
    for(auto& group:virtualGroups)
    {
        if (asyncBuildWasCancelled()) return;
        // Loaded bindings outlive this rebuild. Keep the validated planning
        // value available below too: moving it here erased every member before
        // the common target F0 could be prepared (diagnostics did not move it).
        const auto plan=std::make_shared<const NativeVirtualConnectionPlan>(group.plan);
        for(std::size_t i=0;i<plan->members.size();++i)virtualBindings.emplace(plan->members[i].noteId,NativeVirtualBinding{plan,i});
    }
    std::optional<ProjectData> contentProject;
    for (const auto& track : sourceProject.tracks)
    {
        if (asyncBuildWasCancelled()) return;
        if (std::any_of(track.clips.begin(), track.clips.end(), [](const auto& clip)
            { return clip.audioDurationSeconds >= 0.0 || !clip.parts.empty(); })) { contentProject = sourceProject; break; }
    }
    if (contentProject) expandProjectClipParts(*contentProject);
    if (contentProject)
        for (auto& track : contentProject->tracks)
        {
            // Voicebanks synthesize notes placed in the extended empty area.
            const auto voicebank = trackUsesVoicebankSynthesis(track);
            if (voicebank) continue;
            std::erase_if(track.clips, [](const auto& clip) { return clip.audioDurationSeconds == 0.0; });
            for (auto& clip : track.clips)
                if (clip.audioDurationSeconds >= 0.0)
                {
                    const auto offset = clip.audioStartSeconds;
                    clip.startSeconds += offset;
                    clip.durationSeconds = clip.audioDurationSeconds;
                    for (auto& note : clip.notes) note.startSeconds -= offset;
                    for (auto& point : clip.sourceTimeMap) point.targetSeconds -= offset;
                    shiftClipGainEnvelopes(clip,-offset);
                    clip.audioStartSeconds = 0.0; clip.audioDurationSeconds = -1.0;
                }
        }
    const auto& project = contentProject ? *contentProject : sourceProject;
    const auto dsOptions = backend::DiffSingerRenderer::inferenceOptions(diffSingerExport);
    std::unordered_set<std::string> projectNoteIds;
    std::unordered_set<std::string> projectClipIds;
    for (const auto& track : project.tracks)
    {
        if (asyncBuildWasCancelled()) return;
        for (const auto& clip : track.clips)
        {
            if (asyncBuildWasCancelled()) return;
            projectClipIds.insert(clip.id.toStdString());
            for (const auto& note : clip.notes)
                projectNoteIds.insert(note.id.toStdString());
        }
    }
    std::erase_if(utauRenderNoteSelection, [&projectNoteIds](const auto& id)
    {
        return !projectNoteIds.contains(id);
    });
    std::erase_if(utauRenderedNoteHistory, [&projectNoteIds](const auto& id)
    {
        return !projectNoteIds.contains(id);
    });
    std::erase_if(playbackFallbackByClip, [&projectClipIds](const auto& item)
    {
        return !projectClipIds.contains(item.first);
    });
    for (const auto& loaded : loadedClips)
    {
        if (asyncBuildWasCancelled()) return;
        auto ready = loaded->rendered != nullptr
                && loaded->rendered->ready.load(std::memory_order_acquire)
            ? loaded->rendered : loaded->fallbackRendered;
        if (ready != nullptr && ready->ready.load(std::memory_order_acquire))
            playbackFallbackByClip[loaded->clip.id.toStdString()] = std::move(ready);
    }
    loadedClips.clear();
    trackMeters.clear();
    std::unordered_map<std::string, std::shared_ptr<juce::AudioFormatReader>> readers;
    std::unordered_set<std::string> activeRenderKeys;
    // Submit the complete snapshot before any worker picks its next task, so
    // the first track in project order cannot jump ahead of the playhead.
    renderService.setPlaybackPosition(static_cast<double>(auditionMode.load()
        ? projectTimelineSample.load() : timelineSample.load()) / outputSampleRate.load());
    renderService.beginUpdate();
    struct QueueUpdateScope
    {
        backend::RenderService& service;
        const std::unordered_set<std::string>& keys;
        ~QueueUpdateScope() { service.endUpdate(keys); }
    };
    const QueueUpdateScope queueUpdate { renderService, activeRenderKeys };
    // Hand one clip its span of a decoded phrase.  The audible range is found
    // here rather than copied from the phrase, because it is asked per clip.
    const auto sliceInto = [generation=nativeWaveformGeneration](const RenderedClip& phrase,
                              const RenderedClip::SliceTarget& target)
    {
        if (target.clip == nullptr || phrase.buffer.getNumSamples() <= 0) return;
        const auto channels = phrase.buffer.getNumChannels();
        const auto copied = std::min(target.sampleCount,
            std::max(0, phrase.buffer.getNumSamples() - target.startSample));
        target.clip->buffer.setSize(channels, std::max(1, target.sampleCount));
        target.clip->buffer.clear();
        for (int channel = 0; channel < channels; ++channel)
            target.clip->buffer.copyFrom(channel, 0, phrase.buffer, channel,
                                         target.startSample, copied);
        target.clip->contributionNormalization=target.contributionNormalization;
        target.clip->timelineOffsetSeconds=target.timelineOffsetSeconds;
        auto firstAudible = target.clip->buffer.getNumSamples();
        auto lastAudible = -1;
        constexpr auto audibleThreshold = 1.0e-5f;
        for (int channel = 0; channel < channels; ++channel)
            for (int sample = 0; sample < target.clip->buffer.getNumSamples(); ++sample)
                if (std::abs(target.clip->buffer.getSample(channel, sample)) > audibleThreshold)
                {
                    firstAudible = std::min(firstAudible, sample);
                    lastAudible = std::max(lastAudible, sample);
                }
        target.clip->firstAudibleSample = firstAudible;
        target.clip->lastAudibleSample = lastAudible;
        target.clip->sampleRate = phrase.sampleRate;
        target.clip->nativePeaks = measureNativeRenderedPeaks(target.clip->buffer, phrase.sampleRate);
        target.clip->backend = phrase.backend;
        target.clip->warning = phrase.warning;
        target.clip->progress.store(1.0f, std::memory_order_release);
        target.clip->ready.store(true, std::memory_order_release);
        target.clip->finished.store(true, std::memory_order_release);
        generation->fetch_add(1, std::memory_order_release);
    };
    mld5SourceSessionTrace.clear();
    // Tracks sharing a bank share one metadata scan in this update.
    std::unordered_map<std::string, std::string> updateBankStamps;
    std::unordered_set<std::string> changedBanks;
    const auto anySolo = std::any_of(project.tracks.begin(), project.tracks.end(),
                                     [](const auto& track) { return track.solo; });
    for (const auto& track : project.tracks)
    {
        if (asyncBuildWasCancelled()) return;
        auto meter = std::make_shared<std::atomic<float>>(0.0f);
        const auto nativeEnvelopes = nativeSharedEnvelopes(track);
        trackMeters[track.id.toStdString()] = meter;
        if (!trackIsAudible(track.muted, track.solo, anySolo, track.referenceOnly,
                            track.id == auditionTrackId))
            continue;
        std::vector<const ClipData*> orderedClips;
        orderedClips.reserve(track.clips.size());
        for (const auto& clip : track.clips) orderedClips.push_back(&clip);
        // Empty tracks have no render requests or OTO dependencies to stamp.
        if (orderedClips.empty()) continue;
        std::stable_sort(orderedClips.begin(), orderedClips.end(), [](const auto* left, const auto* right)
        {
            return left->startSeconds < right->startSeconds;
        });
        std::map<juce::String,std::vector<NativeSourceEdgeSpan>> sourceEdgeSpans;
        const auto original=std::find_if(sourceProject.tracks.begin(),sourceProject.tracks.end(),[&](const auto& candidate){return candidate.id==track.id;});
        std::vector<ResolvedNativeOverlapBoundary> overlapBoundaries;
        std::set<juce::String> explicitAssemblyClips;
        bool assemblyValid=true;
        if(original!=sourceProject.tracks.end())for(const auto& edge:sourceProject.nativeConnections)
        {
            if(edge.type!="native-overlap")continue;
            const bool ownsLeft=std::any_of(original->clips.begin(),original->clips.end(),[&](const auto& clip)
            {return std::any_of(clip.notes.begin(),clip.notes.end(),[&](const auto& note){return note.id==edge.leftNoteId;});});
            if(!ownsLeft)continue;
            ResolvedNativeOverlapBoundary boundary;juce::String issue;
            if(!resolveNativeOverlapBoundary(*original,edge,boundary,issue))
            {nativeSourceEdgeError+="Invalid native overlap assembly ["+track.id+"]: "+issue+"; ";assemblyValid=false;break;}
            explicitAssemblyClips.insert(boundary.parentClipId+":"+boundary.leftOwnerId);
            explicitAssemblyClips.insert(boundary.parentClipId+":"+boundary.rightOwnerId);
            overlapBoundaries.push_back(std::move(boundary));
        }
        if(!assemblyValid)continue;
        // Native-overlap edges require the true compound/source proof, which
        // rendering's expanded child track intentionally no longer contains.
        // Keep the legacy path exact unless an explicit physical assembly exists.
        const auto& pitchAuthority=overlapBoundaries.empty()?track:*original;
        trace("track "+track.id+" shared pitch BEGIN");
        auto nativePitchLines=trackShowsAllNativeRegions(track)?sharedPitchLines(pitchAuthority,project.nativeConnections):SharedPitchLines{};
        trace("track "+track.id+" shared pitch END");
        auto virtualPitchCurves=nativeVirtualResolvedPitchCurves(virtualGroups,track.id);
        if(!virtualPitchCurves.empty())nativePitchLines=overlayResolvedConnectionPitchCurves(pitchAuthority,std::move(nativePitchLines),virtualPitchCurves);
        {
            // One target line per virtual group across member overlaps (same
            // overlay; included in the per-clip cache suffix below).
            std::vector<ResolvedConnectionPitchCurve> continuity;
            for(const auto& group:virtualGroups)if(group.trackId==track.id)
            {auto curves=nativeVirtualContinuityCurves(pitchAuthority,group.id,group.plan,nativePitchLines);continuity.insert(continuity.end(),curves.begin(),curves.end());}
            if(!continuity.empty())
            {
                nativePitchLines=overlayResolvedConnectionPitchCurves(pitchAuthority,std::move(nativePitchLines),continuity);
                virtualPitchCurves.insert(virtualPitchCurves.end(),continuity.begin(),continuity.end());
            }
            for(const auto& group:virtualGroups)if(group.trackId==track.id)bindNativeVirtualSinglePitch(nativePitchLines,pitchAuthority,group.id,group.plan);
        }
        const bool hasSourceEdges=trackShowsAllNativeRegions(track)&&std::any_of(orderedClips.begin(),orderedClips.end(),[](const auto* clip)
        {return !clip->muted&&std::any_of(clip->notes.begin(),clip->notes.end(),[](const auto& note){return note.nativePronunciationEdges.has_value();});});
        if(hasSourceEdges)
        {
            std::vector<juce::String> actualIds;
            for(const auto* clip:orderedClips)if(!clip->muted&&clip->sourceFile.existsAsFile())for(const auto& note:clip->notes)
                if(note.nativeScoreMaterialAligned||(note.startSeconds<clip->durationSeconds&&note.startSeconds+note.durationSeconds>0))actualIds.push_back(note.id);
            NativeSourceEdgePlan plan;juce::String error;
            bool valid=original!=sourceProject.tracks.end()&&!actualIds.empty()&&resolveNativeSourceEdgePlan(*original,actualIds,plan,error);
            std::set<std::size_t> suppressedEntries,suppressedExits;
            if(valid)for(const auto& boundary:overlapBoundaries)
            {
                const auto a=std::find_if(plan.members.begin(),plan.members.end(),[&](const auto& member){return member.noteId==boundary.leftNoteId;});
                const auto b=std::find_if(plan.members.begin(),plan.members.end(),[&](const auto& member){return member.noteId==boundary.rightNoteId;});
                if(a!=plan.members.end())suppressedExits.insert(a->component);
                if(b!=plan.members.end())suppressedEntries.insert(b->component);
            }
            if(valid)for(const auto& member:plan.members)
            {
                const auto owner=std::find_if(orderedClips.begin(),orderedClips.end(),[&](const auto* clip){return clip->id==member.expandedClipId;});
                if(owner==orderedClips.end()||(*owner)->sourceFile!=member.sourceFile){valid=false;error="Source-edge expanded owner changed";break;}
                const auto& clip=**owner;
                const auto note=std::find_if(clip.notes.begin(),clip.notes.end(),[&](const auto& value){return value.id==member.noteId&&value.materialAudioId==member.audioId&&value.materialRegionId==member.regionId;});
                if(note==clip.notes.end()){valid=false;error="Source-edge note binding changed";break;}
                NativeSourceEdgeSpan span;span.begin=member.supportFromTargetSeconds-clip.startSeconds;span.end=member.supportToTargetSeconds-clip.startSeconds;
                span.entryWindowActive=member.entryWindowActive&&!suppressedEntries.count(member.component);
                span.exitWindowActive=member.exitWindowActive&&!suppressedExits.count(member.component);
                span.entryFrom=member.entryFromTargetSeconds-clip.startSeconds;span.entryTo=member.entryToTargetSeconds-clip.startSeconds;
                span.exitFrom=member.exitFromTargetSeconds-clip.startSeconds;span.exitTo=member.exitToTargetSeconds-clip.startSeconds;
                span.termination=member.terminationTargetSeconds-clip.startSeconds;
                // Activated component windows can cross retained source slices.
                // Their anchors remain on the common component clock, including
                // negative local time in a later child. Only this member's real
                // coverage must lie within the expanded owner.
                if(span.begin< -1.e-7||span.end>clip.durationSeconds+1.e-7
                    ||(span.entryWindowActive&&(!std::isfinite(span.entryFrom)||!std::isfinite(span.entryTo)||span.entryTo<=span.entryFrom))
                    ||(span.exitWindowActive&&(!std::isfinite(span.exitFrom)||!std::isfinite(span.exitTo)||!std::isfinite(span.termination)||span.exitTo<=span.exitFrom)))
                {valid=false;error="Invalid source-edge component window binding";break;}
                sourceEdgeSpans[clip.id].push_back(span);
            }
            if(valid)for(auto& [id,spans]:sourceEdgeSpans)
            {
                std::sort(spans.begin(),spans.end(),[](const auto& a,const auto& b){return a.begin<b.begin;});
                for(std::size_t i=1;i<spans.size();++i)if(spans[i].begin<spans[i-1].end-1.e-7)
                {valid=false;error="Overlapping source-edge ownership in one physical clip";break;}
            }
            if(!valid)
            {
                if(nativeSourceEdgeError.isNotEmpty())nativeSourceEdgeError+="; ";
                nativeSourceEdgeError+="Native source edges ["+track.id+"]: "+error;
                continue; // explicit invalid opt-in never silently renders with legacy guessed edges
            }
        }
        const auto bankPath = trackUsesVoicebankSynthesis(track)
            ? track.voicebankDirectory.getFullPathName().toStdString() : std::string{};
        auto [updateStamp, firstTrack] = updateBankStamps.try_emplace(bankPath);
        if (firstTrack) {
            updateStamp->second = voicebankRenderStamp(track);
            if (trackUsesVoicebankSynthesis(track)) {
                auto [it, inserted] = voicebankRenderStamps.try_emplace(bankPath, updateStamp->second);
                if (!inserted && it->second != updateStamp->second) {
                    it->second = updateStamp->second;
                    changedBanks.insert(bankPath);
                    backend::UtauRenderer::recheckVoicebankFiles(track.voicebankDirectory);
                }
            }
        }
        const auto& bankStamp = updateStamp->second;
        const auto bankChanged = changedBanks.contains(bankPath);
        const auto count = orderedClips.size();
        // stretchSpliceThenPitch: a chain of clips joined by Melodyne pitch
        // joins is decoded in one pass instead of being spliced afterwards.
        // Only the neural decoder is worth doing this for -- it is the one
        // whose phase and mel continuity a splice actually breaks.
        struct PendingGroup
        {
            std::vector<const ClipData*> clips;
            std::vector<std::shared_ptr<RenderedClip>> rendered;
            std::vector<std::shared_ptr<LoadedClip>> loaded;
            std::optional<backend::Mld5FileRenderRequest> mld5Request;
        };
        std::vector<PendingGroup> pendingGroups;
        std::vector<bool> inGlideGroup(count, false),mld5InnerStart(count,false),mld5InnerEnd(count,false),mld5TouchIn(count,false),mld5TouchOut(count,false);
        const auto mergedMode = track.compose && !track.accompaniment
            && (track.renderOrder == RenderOrder::stretchSpliceThenPitch || track.mergeContiguousSource)
            && track.pitchAlgorithm == PitchAlgorithm::nsfHifigan;
        if (mergedMode)
            for (auto& chain : glideChains(orderedClips))
            {
                // Explicit virtual assembly always owns its support, regardless
                // of the legacy per-clip/merged rendering preference.
                if(std::any_of(chain.begin(),chain.end(),[&](const auto* clip)
                    {return std::any_of(clip->notes.begin(),clip->notes.end(),[&](const auto& n){return virtualBindings.count(n.id)!=0;});}))continue;
                PendingGroup group;
                for (const auto* member : chain)
                {
                    group.clips.push_back(member);
                    for (std::size_t index = 0; index < count; ++index)
                        if (orderedClips[index] == member) { inGlideGroup[index] = true; break; }
                }
                pendingGroups.push_back(std::move(group));
            }
        if(track.compose&&!track.accompaniment&&track.pitchAlgorithm==PitchAlgorithm::mld5
            &&(track.mergeContiguousSource||track.renderOrder==RenderOrder::stretchSpliceThenPitch))
        {
            // MLD5 owns a continuous physical source session, not NSF's legacy
            // concatenated-duration glide phrase. Overlaps retain timeline time.
            std::map<juce::String,juce::String> owners;
            if(original!=sourceProject.tracks.end())for(const auto& parent:original->clips)
            {
                if(parent.parts.empty())owners[parent.id]=track.id+":"+parent.id;
                else for(const auto& part:parent.parts)owners[parent.id+":"+part.id]=track.id+":"+parent.id+(parent.nativeAudioLinked?juce::String{}:":"+part.id); // explicit shared-warp parent is source-use proof
            }
            struct Bucket{std::vector<const ClipData*> clips;std::vector<backend::Mld5FileRenderRequest> requests;Mld5ContinuousSourcePlan plan;double end=0;Mld5ContinuousSourceAppendState append;};
            std::vector<Bucket> buckets;std::map<juce::String,double> rates;
            std::map<juce::String,juce::StringArray> rejectedCandidates;
            std::vector<const ClipData*> candidates;
            for(const auto* clip:orderedClips)
            {
                if (asyncBuildWasCancelled()) return;
                if(clip->muted||clip->notes.empty()||!clip->sourceFile.existsAsFile()||std::any_of(clip->notes.begin(),clip->notes.end(),[&](const auto& n){return virtualBindings.count(n.id)!=0;}))continue;
                const auto path=clip->sourceFile.getFullPathName();if(!rates.count(path)){std::unique_ptr<juce::AudioFormatReader> reader(formatManager.createReaderFor(clip->sourceFile));rates[path]=reader?reader->sampleRate:48000.;}
                auto request=makeRenderRequest(*clip,track,hifiganModelDirectory,inferenceConfiguration,false,false,&nativePitchLines,&nativeEnvelopes);request.exportComponent=renderComponent;
                candidates.push_back(clip);
                bool appended=false;
                // Clips arrive in start order, so a clip starting after a
                // bucket's end can only be refused as a target gap.  Checking
                // that first avoids copying and re-planning every earlier
                // bucket for every clip: O(N^2) full plans on the message
                // thread froze the editor for 15+ s on a 526-clip 人力 source.
                const auto reject=[&](const Bucket& bucket,const juce::String& why)
                {auto& list=rejectedCandidates[clip->id];if(list.size()<16)list.addIfNotAlreadyThere(bucket.clips.front()->id+" -> "+clip->id+": "+why);};
                for(auto bucket=buckets.rbegin();bucket!=buckets.rend();++bucket)
                {
                    if(bucket->clips.front()->sourceFile!=clip->sourceFile)continue;
                    if(clip->startSeconds>bucket->end+1.e-9){reject(*bucket,"Target gap");continue;}
                    // Reject common chronological incompatibilities cheaply;
                    // the append check below still verifies every overlapping
                    // or touching member, including non-adjacent clips.
                    {
                        const auto* previous=bucket->clips.back();
                        const auto ownerOf=[&](const ClipData& c){const auto found=owners.find(c.id);return found==owners.end()?c.id:found->second;};
                        const auto owner=ownerOf(*clip);
                        const bool sameOwner=owner.isNotEmpty()&&owner==ownerOf(*previous);
                        const bool sameUsage=clip->materialSourceUsageGroupId.isNotEmpty()&&clip->materialSourceUsageGroupId==previous->materialSourceUsageGroupId;
                        const bool touching=std::abs(clip->startSeconds-(previous->startSeconds+previous->durationSeconds))<=1.e-9; // exact split of one take; clock continuity is verified by the append check
                        if(!sameOwner&&!sameUsage&&!touching&&!(previous->glideConnectedToNext&&clip->glideConnectedFromPrevious)){reject(*bucket,"No physical-owner/source-use/bidirectional-glide identity");continue;}
                        if(request.sourceOffsetSeconds<=bucket->requests.back().sourceOffsetSeconds+1.e-9){reject(*bucket,"Source offset does not advance to a new physical slice");continue;}
                        if(clip->startSeconds+clip->durationSeconds<=bucket->end+1.e-9){reject(*bucket,"Contained or duplicated owner is a layer, not source continuation");continue;}
                    }
                    juce::String reason;
                    if(!tryAppendMld5ContinuousSource(bucket->clips,bucket->requests,*clip,request,owners,bucket->append,reason,rates[path]))
                    {reject(*bucket,reason);continue;}
                    bucket->end=bucket->append.endSeconds;appended=true;break;
                }
                if(!appended)
                {
                    buckets.push_back({{clip},{std::move(request)},{},clip->startSeconds+clip->durationSeconds,{}});
                    beginMld5ContinuousSourceAppend(buckets.back().append,*clip);
                }
            }
            bool needsLegacyFallback=false;
            for(auto& bucket:buckets)if(bucket.clips.size()>1)
            {
                bucket.plan=planMld5ContinuousSource(bucket.clips,bucket.requests,owners,
                    rates[bucket.clips.front()->sourceFile.getFullPathName()]);
                if(!bucket.plan.ready){needsLegacyFallback=true;break;}
            }
            if(needsLegacyFallback)
            {
                // Keep the previous full-planning assignment as a correctness
                // fallback if a future constraint is added without an append
                // check. This path is not used by a valid incremental plan.
                std::map<const ClipData*,backend::Mld5FileRenderRequest> requestsByClip;
                for(const auto& bucket:buckets)for(std::size_t i=0;i<bucket.clips.size();++i)
                    requestsByClip.emplace(bucket.clips[i],bucket.requests[i]);
                buckets.clear();rejectedCandidates.clear();
                for(const auto* clip:candidates)
                {
                    auto found=requestsByClip.find(clip);if(found==requestsByClip.end())continue;
                    auto request=found->second;const auto path=clip->sourceFile.getFullPathName();bool appended=false;
                    const auto reject=[&](const Bucket& bucket,const juce::String& why)
                    {auto& list=rejectedCandidates[clip->id];if(list.size()<16)list.addIfNotAlreadyThere(bucket.clips.front()->id+" -> "+clip->id+": "+why);};
                    for(auto bucket=buckets.rbegin();bucket!=buckets.rend();++bucket)
                    {
                        if(bucket->clips.front()->sourceFile!=clip->sourceFile)continue;
                        if(clip->startSeconds>bucket->end+1.e-9){reject(*bucket,"Target gap");continue;}
                        const auto* previous=bucket->clips.back();
                        const auto ownerOf=[&](const ClipData& c){const auto foundOwner=owners.find(c.id);return foundOwner==owners.end()?c.id:foundOwner->second;};
                        const auto owner=ownerOf(*clip);
                        const bool sameOwner=owner.isNotEmpty()&&owner==ownerOf(*previous);
                        const bool sameUsage=clip->materialSourceUsageGroupId.isNotEmpty()&&clip->materialSourceUsageGroupId==previous->materialSourceUsageGroupId;
                        const bool touching=std::abs(clip->startSeconds-(previous->startSeconds+previous->durationSeconds))<=1.e-9; // exact split of one take; clock continuity is verified by the append check
                        if(!sameOwner&&!sameUsage&&!touching&&!(previous->glideConnectedToNext&&clip->glideConnectedFromPrevious)){reject(*bucket,"No physical-owner/source-use/bidirectional-glide identity");continue;}
                        if(request.sourceOffsetSeconds<=bucket->requests.back().sourceOffsetSeconds+1.e-9){reject(*bucket,"Source offset does not advance to a new physical slice");continue;}
                        if(clip->startSeconds+clip->durationSeconds<=bucket->end+1.e-9){reject(*bucket,"Contained or duplicated owner is a layer, not source continuation");continue;}
                        bucket->clips.push_back(clip);bucket->requests.push_back(request);
                        auto plan=planMld5ContinuousSource(bucket->clips,bucket->requests,owners,rates[path]);
                        if(!plan.ready){bucket->clips.pop_back();bucket->requests.pop_back();reject(*bucket,plan.error);continue;}
                        bucket->plan=std::move(plan);bucket->end=std::max(bucket->end,clip->startSeconds+clip->durationSeconds);appended=true;break;
                    }
                    if(!appended)buckets.push_back({{clip},{std::move(request)},{},clip->startSeconds+clip->durationSeconds});
                }
            }
            for(const auto& bucket:buckets)for(const auto* member:bucket.clips)
            {
                auto* row=new juce::DynamicObject();row->setProperty("track",track.id);row->setProperty("clip",member->id);row->setProperty("file",member->sourceFile.getFullPathName());
                row->setProperty("physicalOwner",owners[member->id]);row->setProperty("sourceUse",member->materialSourceUsageGroupId);
                row->setProperty("session",track.id+":"+bucket.clips.front()->id);row->setProperty("continuous",bucket.plan.ready);row->setProperty("members",int(bucket.clips.size()));
                row->setProperty("assignment",bucket.plan.ready?"continuous-source-session":"standalone-source-request");
                row->setProperty("targetStart",member->startSeconds);row->setProperty("targetEnd",member->startSeconds+member->durationSeconds);
                row->setProperty("sourceStart",member->sourceOffsetSeconds);row->setProperty("sourceEnd",member->sourceOffsetSeconds+member->sourceDurationSeconds);
                row->setProperty("queueStateKnown",false);row->setProperty("componentIdentityOrigin","Hachi source-use; original Melodyne component queue not reconstructed");
                juce::Array<juce::var> rejected;for(const auto& why:rejectedCandidates[member->id])rejected.add(why);row->setProperty("rejectedCandidates",juce::var(rejected));
                juce::Array<juce::var> notes;for(const auto& note:member->notes)notes.add(note.id);row->setProperty("notes",juce::var(notes));
                if(member==bucket.clips.front())
                {
                    const auto& request=bucket.plan.ready?bucket.plan.merged:bucket.requests.front();auto* control=new juce::DynamicObject();
                    control->setProperty("sourceOffset",request.sourceOffsetSeconds);control->setProperty("sourceDuration",request.sourceDurationSeconds);control->setProperty("targetDuration",request.targetDurationSeconds);control->setProperty("framePeriodMs",request.framePeriodMs);
                    const auto lane=[](const std::vector<float>& values){juce::Array<juce::var> result;for(float value:values)result.add(value);return juce::var(result);};
                    control->setProperty("sourceMidi",lane(request.sourceMidi));control->setProperty("targetMidi",lane(request.targetMidi));control->setProperty("formant",lane(request.formantSemitones));control->setProperty("gain",lane(request.noteGain));control->setProperty("robust",lane(request.robustPitchCurve));control->setProperty("sourceMidiHint",lane(request.mld5SourceMidiHint));control->setProperty("targetMidiIntent",lane(request.mld5TargetMidiIntent));
                    juce::Array<juce::var> clock;for(const auto& p:request.timeMap){juce::Array<juce::var> pair;pair.add(p.targetSeconds);pair.add(p.sourceSeconds);clock.add(juce::var(pair));}control->setProperty("timeMap",juce::var(clock));row->setProperty("request",juce::var(control));
                }
                mld5SourceSessionTrace.add(juce::var(row));
            }
            // DIAGNOSTIC (off by default): dump the session assignment/rejections.
            if(const auto tracePath=juce::SystemStats::getEnvironmentVariable("HACHI_MLD5_SESSION_TRACE",{});tracePath.isNotEmpty())
                juce::File(tracePath).replaceWithText(juce::JSON::toString(juce::var(mld5SourceSessionTrace),true));
            for(auto& bucket:buckets)if(bucket.plan.ready)
            {
                PendingGroup group;group.clips=bucket.plan.clips;group.mld5Request=std::move(bucket.plan.merged);
                for(const auto* member:group.clips)for(std::size_t i=0;i<count;++i)if(orderedClips[i]==member)
                {inGlideGroup[i]=true;mld5InnerStart[i]=member->startSeconds>bucket.plan.startSeconds+1.e-9;mld5InnerEnd[i]=member->startSeconds+member->durationSeconds<bucket.plan.endSeconds-1.e-9;}
                for(std::size_t edge=1;edge<group.clips.size();++edge)
                {
                    const auto* left=group.clips[edge-1];const auto* right=group.clips[edge];
                    if(left->crossfadeOutSeconds<=1.e-9||right->crossfadeInSeconds<=1.e-9||std::abs(left->startSeconds+left->durationSeconds-right->startSeconds)>1.e-7)continue;
                    // The SAME rendered stream already owns this touching join.
                    // Applying two disjoint halves of a successive-join crossfade
                    // would fade to zero twice, not crossfade two overlapping voices.
                    // Only join weights are redundant; explicit author fades remain.
                    for(std::size_t i=0;i<count;++i){if(orderedClips[i]==left)mld5TouchOut[i]=true;if(orderedClips[i]==right)mld5TouchIn[i]=true;}
                }
                pendingGroups.push_back(std::move(group));
            }
        }
        for (std::size_t clipIndex = 0; clipIndex < count; ++clipIndex)
        {
            if (asyncBuildWasCancelled()) return;
            const auto& clip = *orderedClips[clipIndex];
            // A voicebank track drives synthesis from note labels + OTO rather
            // than a placed recording.  It may synthesise through the classic
            // resampler (PitchAlgorithm::utau) or natively through the one
            // NSF-HiFiGAN renderer (nsfHifigan + a voicebank directory).  Both
            // need the same note-driven request path; only the final render
            // call differs.
            const auto classicUtau = !track.accompaniment && track.pitchAlgorithm == PitchAlgorithm::utau;
            const auto nsfVoicebank = trackUsesVoicebankSynthesis(track) && !trackIsDiffSinger(track)
                && effectiveUtauOutputEngine(track, defaultUtauOutputEngine) == UtauOutputEngine::pcNsfHifigan;
            const auto utauTrack = classicUtau || nsfVoicebank;
            if (clip.muted || (!utauTrack && !clip.sourceFile.existsAsFile())) continue;
            std::shared_ptr<juce::AudioFormatReader> reader;
            if (!utauTrack)
            {
                const auto sourceKey = clip.sourceFile.getFullPathName().toStdString();
                reader = readers[sourceKey];
                if (reader == nullptr)
                {
                    reader.reset(formatManager.createReaderFor(clip.sourceFile));
                    if (reader == nullptr) continue;
                    readers[sourceKey] = reader;
                }
            }
            auto loaded = std::make_unique<LoadedClip>();
            loaded->clip = clip;
            for(const auto& note:clip.notes)if(const auto binding=virtualBindings.find(note.id);binding!=virtualBindings.end())
            {loaded->virtualBindings.push_back(binding->second);}
            bool virtualOnly=false;
            if(!loaded->virtualBindings.empty())
            {
                const auto commonPlan=loaded->virtualBindings.front().plan;
                std::vector<std::pair<double,double>> supports;
                bool oneGroup=true;
                for(const auto& binding:loaded->virtualBindings)
                {oneGroup&=binding.plan==commonPlan;const auto& m=binding.plan->members[binding.member];supports.push_back({m.from,m.to});}
                std::sort(supports.begin(),supports.end());double covered=clip.startSeconds;
                for(const auto& span:supports){if(span.first>covered+1.e-9)break;covered=std::max(covered,span.second);}
                virtualOnly=oneGroup&&covered>=clip.startSeconds+clip.durationSeconds-1.e-9;
            }
            loaded->nativeScoreMaterial=std::any_of(clip.notes.begin(),clip.notes.end(),[](const auto& note){return note.nativeScoreMaterialAligned;});
            if(loaded->nativeScoreMaterial&&clip.startSeconds<0)
                nativeScorePrerollStartSeconds.store(std::min(nativeScorePrerollStartSeconds.load(),clip.startSeconds));
            if(const auto found=sourceEdgeSpans.find(clip.id);found!=sourceEdgeSpans.end())loaded->sourceEdges=found->second;
            const bool profiledStart=sourceEdgeAt(*loaded,0.0)!=nullptr;
            const bool profiledEnd=sourceEdgeAt(*loaded,std::max(0.0,clip.durationSeconds-1.e-9))!=nullptr;

            loaded->trackId = track.id.toStdString();
            if(track.compose && !track.accompaniment && !trackUsesVoicebankSynthesis(track))
            {
                loaded->nativeWaveformHash = nativeClipWaveformHash(clip,track,&project.nativeVirtualGroups);
                for(const auto& note:clip.notes)if(const auto author=authorWaveformHashes.find(note.id);author!=authorWaveformHashes.end())
                {loaded->nativeWaveformHash=author->second;break;}
            }
            const bool explicitAssembly=explicitAssemblyClips.count(clip.id)!=0;
            loaded->smoothOverlaps = track.smoothOverlaps&&!explicitAssembly;
            const auto joinedStart = clipIndex > 0
                && clipsJoinAt(clip, *orderedClips[clipIndex - 1], false);
            const auto joinedEnd = clipIndex + 1 < orderedClips.size()
                && clipsJoinAt(clip, *orderedClips[clipIndex + 1], true);
            std::optional<backend::Mld5FileRenderRequest> nativeRequest;
            std::optional<std::string> nativeCacheKey;
            auto preservesSource = false;
            if (reader && trackShowsAllNativeRegions(track) && !inGlideGroup[clipIndex] && !virtualOnly)
            {
                if (!clip.notes.empty())
                    nativeCacheKey = renderKey(clip, pitchAuthority, hifiganModelDirectory, inferenceConfiguration,
                        utauResamplerFile, dsOptions, defaultUtauOutputEngine, utauWavtoolFile, &bankStamp, &project.nativeConnections)
                        + nativeVirtualPitchCacheSuffix(virtualPitchCurves,clip)
                        + (renderComponent == WavExportComponent::full ? std::string{}
                            : "|export-component=" + std::to_string(static_cast<int>(renderComponent)));
                const auto cached = nativeCacheKey ? renderCache.find(*nativeCacheKey) : renderCache.end();
                if (cached != renderCache.end() && cached->second)
                    preservesSource = cached->second->preservesNativeSource;
                else
                {
                    nativeRequest = makeRenderRequest(clip, track, hifiganModelDirectory,
                        inferenceConfiguration, joinedStart, joinedEnd, &nativePitchLines, &nativeEnvelopes);
                    nativeRequest->exportComponent = renderComponent;
                    const auto sourceStart = juce::jlimit<juce::int64>(0, reader->lengthInSamples - 1,
                        static_cast<juce::int64>(std::llround(clip.sourceOffsetSeconds * reader->sampleRate)));
                    const auto sourceSamples = static_cast<int>(std::max<juce::int64>(1,
                        std::min(static_cast<juce::int64>(std::llround(
                            std::max(0.001, nativeRequest->sourceDurationSeconds) * reader->sampleRate)),
                            reader->lengthInSamples - sourceStart)));
                    const auto targetSamples = std::max(1, static_cast<int>(std::llround(
                        std::max(0.001, clip.durationSeconds) * reader->sampleRate)));
                    preservesSource = backend::canPreserveNativeSource(*nativeRequest,
                        reader->sampleRate, sourceSamples, targetSamples);
                }
            }
            // A raw native recording already carries its original attack and
            // release. Only processed audio needs an implicit boundary guard;
            // explicitly authored clip fades still apply in either case.
            if (!preservesSource)
            {
                const auto compactDeclick = std::min(0.0025, loaded->clip.durationSeconds * 0.5);
                if(!mld5InnerStart[clipIndex]&&!profiledStart&&!(explicitAssembly&&clip.crossfadeInSeconds>1.e-6))loaded->clip.fadeInSeconds = std::max(loaded->clip.fadeInSeconds, compactDeclick);
                if(!mld5InnerEnd[clipIndex]&&!profiledEnd&&!(explicitAssembly&&clip.crossfadeOutSeconds>1.e-6))loaded->clip.fadeOutSeconds = std::max(loaded->clip.fadeOutSeconds, compactDeclick);
            }
            if(mld5TouchIn[clipIndex])loaded->clip.crossfadeInSeconds=0;
            if(mld5TouchOut[clipIndex])loaded->clip.crossfadeOutSeconds=0;
            // A seam inside a decoded phrase was never cut, so there is nothing
            // there to fade across; the mixer must lay these buffers down flat.
            if (inGlideGroup[clipIndex])
            {
                loaded->smoothOverlaps = false;
                if(track.pitchAlgorithm!=PitchAlgorithm::mld5&&loaded->sourceEdges.empty()&&!explicitAssemblyClips.count(clip.id)) // MLD5 keeps author fades; only its implicit declick was suppressed above
                {
                    loaded->clip.fadeInSeconds = 0.0;
                    loaded->clip.fadeOutSeconds = 0.0;
                    loaded->clip.crossfadeInSeconds = 0.0;
                    loaded->clip.crossfadeOutSeconds = 0.0;
                }
            }
            if (loaded->smoothOverlaps && !inGlideGroup[clipIndex] && !profiledStart && clipIndex > 0)
            {
                const auto& previous = *orderedClips[clipIndex - 1];
                const auto overlap = previous.startSeconds + previous.durationSeconds - clip.startSeconds;
                if (overlap > 1.0e-6)
                    loaded->clip.fadeInSeconds = std::max(loaded->clip.fadeInSeconds,
                        std::min({ overlap, 0.1, loaded->clip.durationSeconds }));
                else if (joinedStart && clip.crossfadeInSeconds <= 1.0e-6)
                    loaded->clip.fadeInSeconds = std::max(loaded->clip.fadeInSeconds,
                        std::min(0.006, loaded->clip.durationSeconds * 0.5));
            }
            if (loaded->smoothOverlaps && !inGlideGroup[clipIndex] && !profiledEnd
                && clipIndex + 1 < orderedClips.size())
            {
                const auto& next = *orderedClips[clipIndex + 1];
                const auto overlap = clip.startSeconds + clip.durationSeconds - next.startSeconds;
                if (overlap > 1.0e-6)
                    loaded->clip.fadeOutSeconds = std::max(loaded->clip.fadeOutSeconds,
                        std::min({ overlap, 0.1, loaded->clip.durationSeconds }));
                else if (joinedEnd && clip.crossfadeOutSeconds <= 1.0e-6)
                    loaded->clip.fadeOutSeconds = std::max(loaded->clip.fadeOutSeconds,
                        std::min(0.006, loaded->clip.durationSeconds * 0.5));
            }
            // Adjacent pieces of the same unprocessed recording already have
            // continuous samples. A fresh de-click on each cut would make a dip.
            const auto continuousRawSeam = [&](const ClipData& a, const ClipData& b)
            {
                if ((!track.accompaniment && track.compose) || a.muted || b.muted
                    || a.sourceFile != b.sourceFile || std::abs(a.gain - b.gain) > 1.0e-6f
                    || a.fadeOutSeconds > 0.0 || b.fadeInSeconds > 0.0
                    || a.crossfadeOutSeconds > 0.0 || b.crossfadeInSeconds > 0.0
                    || std::abs(a.startSeconds + a.durationSeconds - b.startSeconds) > 1.0e-8) return false;
                const auto rate = [&](const ClipData& c)
                {
                    return track.accompaniment || c.sourceDurationSeconds <= 1.0e-9 ? 1.0
                        : c.sourceDurationSeconds / std::max(0.001, c.durationSeconds);
                };
                return std::abs(rate(a) - rate(b)) < 1.0e-8
                    && std::abs(a.sourceOffsetSeconds + a.durationSeconds * rate(a) - b.sourceOffsetSeconds) < 1.0e-8;
            };
            if (clipIndex > 0 && continuousRawSeam(*orderedClips[clipIndex - 1], clip))
                loaded->clip.fadeInSeconds = 0.0;
            if (clipIndex + 1 < count && continuousRawSeam(clip, *orderedClips[clipIndex + 1]))
                loaded->clip.fadeOutSeconds = 0.0;
            loaded->trackGain = track.volume;
            loaded->trackPan = juce::jlimit(-1.0f, 1.0f, track.pan);
            loaded->diffSinger = trackIsDiffSinger(track);
            loaded->accompaniment = track.accompaniment;
            loaded->meter = meter;
            loaded->reader = reader;
            if (const auto fallback = playbackFallbackByClip.find(clip.id.toStdString());
                fallback != playbackFallbackByClip.end())
                // Do not audition an earlier backend's cached output while a
                // newly selected backend is pending or unavailable.
                loaded->fallbackRendered.reset();
            auto renderClip = clip;
            const auto hasUtauSelection = utauTrack && !utauRenderNoteSelection.empty();
            // UTAU rendering is explicitly selection-driven.  Rendering every
            // MIDI note while the selection is empty can occupy the worker with
            // a whole song before a subsequently marquee-selected phrase gets
            // a chance to render.  An empty selection therefore schedules no
            // new UTAU work; previously completed audio remains available via
            // fallbackRendered/playbackFallbackByClip.
            const auto dsContext = (trackIsDiffSinger(track)
                || (track.chineseCvvc && track.utauMode == UtauMode::classic)) && hasUtauSelection
                && std::any_of(clip.notes.begin(),clip.notes.end(),[this](const auto& note)
                    {return utauRenderNoteSelection.contains(note.id.toStdString());});
            if (dsContext)
            {
                // Keep phonemizer context identical to the timing editor;
                // unselected notes condition the model but their owned audio is muted.
                for (auto& note:renderClip.notes)
                    if (!utauRenderNoteSelection.contains(note.id.toStdString())) note.gain=0;
            }
            else if (utauTrack)
                std::erase_if(renderClip.notes, [this](const auto& note)
                {
                    return !utauRenderNoteSelection.contains(note.id.toStdString());
                });
            std::stable_sort(renderClip.notes.begin(), renderClip.notes.end(),
                [](const auto& left, const auto& right)
                {
                    if (left.startSeconds != right.startSeconds)
                        return left.startSeconds < right.startSeconds;
                    // On the same beat, the shorter note leads into the longer
                    // one: a note with no length of its own is nothing but a
                    // lead-in to the note beside it.  Deciding this by id, as
                    // the last resort below does, decides it by a uuid -- so
                    // which of the two crossfaded into the other came out
                    // differently from one note to the next.
                    if (left.durationSeconds != right.durationSeconds)
                        return left.durationSeconds < right.durationSeconds;
                    if (left.midiNote != right.midiNote) return left.midiNote < right.midiNote;
                    return left.id < right.id;
                });
            // A fallback belongs to an older selection.  It is valid only for
            // a clip that also contains at least one note in the current render
            // scope; otherwise an unrelated old phrase leaks into the mix.
            //
            // A scope of nothing but rests is that same case: there is nothing
            // to sound, so the render comes back silent, a silent render never
            // becomes ready, and playback falls back to the last one that was
            // -- which is the phrase these notes used to be.  Typing RR over a
            // note that had already been played went on playing it.
            const auto anythingSounds = std::any_of(
                renderClip.notes.begin(), renderClip.notes.end(),
                [this, dsContext](const auto& note) {
                    return (!dsContext || utauRenderNoteSelection.contains(note.id.toStdString()))
                        && !backend::isRestLyric(note.label);
                });
            if (utauTrack && !anythingSounds)
                loaded->fallbackRendered.reset();
            auto requestClip = renderClip;
            const auto renderTimelineOffset = hasUtauSelection
                ? startRequestAtSelection(requestClip, trackIsDiffSinger(track) || (track.chineseCvvc && track.utauMode == UtauMode::classic)) : 0.0;
            // Every compose path must use a duration-preserving, formant-preserving render.
            // Until a selected external engine is present, the native mld5 renderer is the
            // deterministic model-free fallback rather than device-rate resampling, which
            // shifts both F0 and formants and creates the "old/child voice" failure mode.
            if(virtualOnly)
            {
                // A waveform-only slice of the one group decode. No per-source
                // neural render is scheduled for a fully bound physical owner.
                loaded->rendered=std::make_shared<RenderedClip>();
            }
            else if (!track.accompaniment && track.compose && !renderClip.notes.empty() && inGlideGroup[clipIndex])
            {
                // Filled from the phrase once it is decoded, below.  It is not
                // a renderCache entry: the phrase is what the cache holds, and
                // this buffer is only ever a copy out of it.
                auto slice = std::make_shared<RenderedClip>();
                loaded->rendered = slice;
                for (auto& group : pendingGroups)
                    for (const auto* member : group.clips)
                        if (member == &clip)
                        {
                            group.rendered.push_back(std::move(slice));
                            if(group.mld5Request){auto window=std::make_shared<LoadedClip>();window->clip=loaded->clip;window->sourceEdges=loaded->sourceEdges;window->virtualBindings=loaded->virtualBindings;group.loaded.push_back(std::move(window));}
                            break;
                        }
            }
            else if (!track.accompaniment && track.compose && !renderClip.notes.empty())
            {
                auto cacheKey = nativeCacheKey ? *nativeCacheKey : renderKey(
                    renderClip, track, hifiganModelDirectory, inferenceConfiguration,
                    utauResamplerFile, dsOptions, defaultUtauOutputEngine, utauWavtoolFile, &bankStamp, &project.nativeConnections)
                    + nativeVirtualPitchCacheSuffix(virtualPitchCurves,renderClip)
                    + (renderComponent == WavExportComponent::full ? std::string{}
                        : "|export-component=" + std::to_string(static_cast<int>(renderComponent)));
                bool forceNative = false;
                if (nsfVoicebank) {
                    forceNative = backend::HifisamplerFlags::parse(track.utauGlobalFlags).force;
                    for (const auto& note : renderClip.notes) {
                        forceNative |= backend::HifisamplerFlags::parse(note.utauFlags).force;
                        if (note.utauFlagSplit) for (const auto& text : { note.utauRegionFlags1, note.utauRegionFlags2, note.utauRegionFlags3, note.utauRegionFlags4 })
                            forceNative |= backend::HifisamplerFlags::parse(text).force;
                    }
                }
                // G bypasses the phrase cache once per explicit selection/export.
                // Rebuilding the UI for the same request must not queue it again.
                if (forceNative) cacheKey += "|G-request="+std::to_string(utauRenderRequestGeneration);
                if (bankChanged || forceNative) {
                    loaded->fallbackRendered.reset();
                    playbackFallbackByClip.erase(clip.id.toStdString());
                }
                activeRenderKeys.insert(cacheKey);
                auto& state = renderCache[cacheKey];
                if (state == nullptr) state = std::make_shared<RenderedClip>();
                if (!utauTrack) state->preservesNativeSource = preservesSource;
                state->timelineOffsetSeconds = renderTimelineOffset;
                loaded->rendered = state;
                // A failed/empty render must not remain as a permanently silent
                // cache entry.  The next selection/project sync is allowed to
                // retry it after paths or voicebank contents have been fixed.
                if (state->finished.load(std::memory_order_acquire)
                    && !state->ready.load(std::memory_order_acquire))
                {
                    state->scheduled.store(false, std::memory_order_release);
                    state->finished.store(false, std::memory_order_release);
                    state->progress.store(0.0f, std::memory_order_release);
                }
                if (!state->scheduled.exchange(true))
                {
                    backend::RenderSchedule schedule;
                    schedule.key = cacheKey;
                    schedule.startSeconds = requestClip.startSeconds;
                    schedule.endSeconds = requestClip.startSeconds + requestClip.durationSeconds;
                    if (utauTrack)
                    {
                        auto first = std::numeric_limits<double>::infinity();
                        auto last = -std::numeric_limits<double>::infinity();
                        for (const auto& note : renderClip.notes)
                            if (!dsContext || utauRenderNoteSelection.contains(note.id.toStdString()))
                            {
                                first = std::min(first, clip.startSeconds + note.startSeconds);
                                last = std::max(last, clip.startSeconds + note.startSeconds + note.durationSeconds);
                            }
                        if (std::isfinite(first))
                        { schedule.startSeconds = first; schedule.endSeconds = last; }
                    }
                    schedule.discarded = [state] { state->scheduled.store(false, std::memory_order_release); };
                    const auto publish = [state, native=!utauTrack, generation=nativeWaveformGeneration](backend::RenderedAudio result) mutable
                    {
                         if (result.buffer.getNumSamples() <= 0 || result.sampleRate <= 0.0)
                         {
                             state->warning = result.warning.isNotEmpty() ? result.warning
                                 : "Selected backend returned no audio";
                             state->backend = result.backend;
                            state->progress.store(1.0f, std::memory_order_release);
                            state->finished.store(true, std::memory_order_release);
                            return;
                        }
                        auto firstAudible = result.buffer.getNumSamples();
                        auto lastAudible = -1;
                        constexpr auto audibleThreshold = 1.0e-5f;
                        for (int channel = 0; channel < result.buffer.getNumChannels(); ++channel)
                            for (int sample = 0; sample < result.buffer.getNumSamples(); ++sample)
                                if (std::abs(result.buffer.getSample(channel, sample))
                                    > audibleThreshold)
                                {
                                    firstAudible = std::min(firstAudible, sample);
                                    lastAudible = std::max(lastAudible, sample);
                                }
                        if (lastAudible < firstAudible && !result.backend.contains("+breath")
                            && !result.backend.contains("+non-breath"))
                        {
                            state->progress.store(1.0f, std::memory_order_release);
                            state->finished.store(true, std::memory_order_release);
                            return;
                        }
                        state->buffer = std::move(result.buffer);
                        state->sampleRate = result.sampleRate;
                        state->firstAudibleSample = firstAudible;
                        state->lastAudibleSample = lastAudible;
                        state->backend = std::move(result.backend);
                        state->warning = std::move(result.warning);
                        if(native) state->nativePeaks = measureNativeRenderedPeaks(state->buffer,state->sampleRate);
                        state->ready.store(true, std::memory_order_release);
                        state->progress.store(1.0f, std::memory_order_release);
                        state->finished.store(true, std::memory_order_release);
                        if(native) generation->fetch_add(1,std::memory_order_release);
                    };
                    if (utauTrack)
                    {
                        // What each note will occupy in the buffer that comes
                        // back, and what the note looked like when it was sent.
                        struct PendingNote
                        {
                            std::size_t requestIndex;
                            juce::String id;
                            std::uint64_t hash;
                            std::uint64_t audio;
                            double startInBuffer;
                            double durationSeconds;
                            double timelineStart;
                            std::uint64_t layout;
                        };
                        auto pending = std::make_shared<std::vector<PendingNote>>();
                        // The hash has to be of the note as the project holds
                        // it, which is renderClip's copy.  requestClip is the
                        // same notes with their starts shifted back to the
                        // beginning of the trimmed buffer, and hashing those
                        // would never match what the roll asks about -- so
                        // nothing would ever be drawn for a selection that
                        // begins more than a second into the song.
                        for (std::size_t index = 0; index < requestClip.notes.size()
                                                     && index < renderClip.notes.size(); ++index)
                        {
                            const auto& sent = requestClip.notes[index];
                            const auto& asHeld = renderClip.notes[index];
                            if (backend::isRestLyric(sent.label)
                                || (dsContext && !utauRenderNoteSelection.contains(asHeld.id.toStdString()))) continue;
                            pending->push_back({ index, asHeld.id, noteRenderHash(asHeld),
                                                 utauNoteAudioHash(asHeld),
                                                 sent.startSeconds, sent.durationSeconds,
                                                 clip.startSeconds + asHeld.startSeconds, utauNotePhonemeHash(asHeld) });
                        }
                        // Each note's own audio is measured as the renderer
                        // hands it over, one at a time and before any of it is
                        // mixed.  Measuring the finished mix instead read a
                        // stretch that holds two notes wherever they overlap,
                        // and put a note's consonant -- which sounds ahead of
                        // the beat -- in the row of the note before it.
                        auto pieces = std::make_shared<std::vector<UtauNoteWaveform>>();
                        auto pieceLock = std::make_shared<juce::CriticalSection>();
                        const auto measure = [state, pieces, pieceLock, engine = this]
                            (backend::RenderedAudio result)
                        {
                            juce::ignoreUnused(result);
                            std::vector<UtauNoteWaveform> measured;
                            {
                                const juce::ScopedLock pieceGuard(*pieceLock);
                                measured = *pieces;
                            }
                            {
                                const juce::ScopedLock sliceGuard(state->sliceLock);
                                state->utauWaveforms = std::move(measured);
                            }
                            engine->utauWaveformGeneration.fetch_add(
                                1, std::memory_order_release);
                        };
                        auto request = makeUtauRequest(requestClip, track,
                            effectiveUtauResampler(track, utauResamplerFile), project,
                            diagnosticUtauOwnPitch, diagnosticUtauNominalBridge);
                        request.wavtoolExecutable = effectiveUtauWavtool(track, utauWavtoolFile);
                        request.requireExternalResampler = track.outputResampler != juce::File{};
                        request.timelineStartSeconds = requestClip.startSeconds;
                        request.diffSingerInference = dsOptions;
                        request.exportComponent = renderComponent;
                        auto phonemes=std::make_shared<std::map<std::size_t,std::vector<backend::UtauPhonemeSpan>>>();
                        request.notePhonemes=[phonemes](std::size_t i,const auto& spans){(*phonemes)[i]=spans;};
                        auto parameters=std::make_shared<std::map<std::size_t,std::vector<FlagCurve>>>();
                        request.noteParameters=[parameters](std::size_t i,const juce::var& values) {
                            for (const auto& kind:diffSingerParameterKinds()) {
                                const auto code=juce::String(kind.flag).substring(7);
                                if (const auto* points=values[juce::Identifier(code)].getArray()) {
                                    FlagCurve curve{"DS:AUTO:"+code,{}};
                                    for (const auto& p:*points) if(p.isArray() && p.size()==2)
                                        curve.points.push_back({(double)p[0],(float)p[1]});
                                    if (!curve.points.empty()) (*parameters)[i].push_back(std::move(curve));
                                }
                            }
                        };
                        request.notePiece = [pending, pieces, pieceLock, phonemes, parameters,
                            mixContext = utauPhonemeMixContextHash(track)]
                            (std::size_t index, const juce::AudioBuffer<float>& piece,
                             double sampleRate, double leadInSeconds,
                             const std::function<float(double)>& gainAt,
                             const std::function<float(double)>& fadesAt)
                        {
                            for (const auto& note : *pending)
                            {
                                if (note.requestIndex != index) continue;
                                const auto seconds = sampleRate > 0.0
                                    ? piece.getNumSamples() / sampleRate : 0.0;
                                auto waveform = measureNoteWaveform(piece, sampleRate,
                                                                    0.0, seconds,
                                                                    gainAt, leadInSeconds,
                                                                    fadesAt);
                                waveform.noteId = note.id;
                                waveform.renderHash = note.hash;
                                waveform.audioHash = note.audio;
                                waveform.phonemeLayoutHash = note.layout;
                                waveform.phonemeMixContextHash = mixContext;
                                waveform.startSeconds = note.timelineStart;
                                waveform.leadInSeconds = leadInSeconds;
                                if (const auto found=phonemes->find(index);found!=phonemes->end()) waveform.phonemes=found->second;
                                if (const auto found=parameters->find(index);found!=parameters->end()) waveform.diffSingerParameters=found->second;
                                const juce::ScopedLock pieceGuard(*pieceLock);
                                pieces->push_back(std::move(waveform));
                                return;
                            }
                        };
                        std::weak_ptr<RenderedClip> weakState(state);
                        request.progress = [weakState](double value)
                        {
                            if (const auto current = weakState.lock())
                                current->progress.store(static_cast<float>(
                                    juce::jlimit(0.0, 1.0, value)),
                                    std::memory_order_release);
                        };
                        // publish is declared const, and a copy captured from a
                        // const variable stays const however mutable this is.
                        auto forwardMeasured = [forward = publish, measure]
                            (backend::RenderedAudio result) mutable
                        {
                            // Measured before publishing, so a roll that sees
                            // the audio become ready finds the peaks already
                            // there.
                            if (result.buffer.getNumSamples() > 0
                                && result.sampleRate > 0.0)
                                measure(result);
                            forward(std::move(result));
                        };
                        if ((!nsfVoicebank && !trackIsDiffSinger(track)) || !diagnosticUtauTimelinePitch)
                            for (auto& note : request.notes) note.timelinePitchCents = {};
                        if (nsfVoicebank) {
                            scheduledNsfUtauRenders.fetch_add(1, std::memory_order_relaxed);
                            // A voicebank track on NSF-HiFiGAN synthesises
                            // natively through the one NSF-HiFiGAN renderer,
                            // not the classic resampler.
                            renderService.renderNsfUtau(std::move(request),
                                hifiganModelDirectory, inferenceConfiguration,
                                std::move(forwardMeasured), std::move(schedule));
                        } else
                            renderService.renderUtau(std::move(request),
                                std::move(forwardMeasured), std::move(schedule));
                    }
                    else
                    {
                        auto request = nativeRequest ? std::move(*nativeRequest)
                            : makeRenderRequest(clip, track, hifiganModelDirectory,
                                inferenceConfiguration, joinedStart, joinedEnd, &nativePitchLines, &nativeEnvelopes);
                        request.exportComponent = renderComponent;
                        request.nsfIncrementalRender = diagnosticNsfIncrementalRender.value_or(request.nsfIncrementalRender);
                        renderService.renderMld5File(std::move(request), publish, std::move(schedule));
                    }
                }
            }
            // Playback only needs clip timing/gain after the render request is
            // created.  Drop duplicated contours here so large MPD projects do
            // not keep a second full copy of every analysis point per clip.
            loaded->clip.notes.clear();
            loaded->clip.notes.shrink_to_fit();
            loadedClips.push_back(std::move(loaded));
        }
        // Explicit virtual groups are one acoustic assembly and ONE decoded
        // output, not N pitch-aligned renders mixed afterwards. Author owners
        // remain intact; only their bound support is replaced in the mixer.
        for(const auto& group:virtualGroups)if(group.trackId==track.id&&!group.plan.members.empty())
        {
            const auto plan=virtualBindings.at(group.plan.members.front().noteId).plan;
            double from=std::numeric_limits<double>::infinity(),to=-from;
            for(const auto& member:plan->members){from=std::min(from,member.from);to=std::max(to,member.to);}
            juce::String issue;
            if((track.pitchAlgorithm!=PitchAlgorithm::nsfHifigan&&track.pitchAlgorithm!=PitchAlgorithm::world)||trackUsesVoicebankSynthesis(track)
                ||track.stretchAlgorithm==StretchAlgorithm::wcsNonLoop || static_cast<int>(track.stretchAlgorithm)==5
                ||renderComponent!=WavExportComponent::full)
                issue="Virtual source assembly is unsupported for this backend or export component";
            auto parts=std::make_shared<backend::NsfHifiganSourceAssembly>();
            backend::Mld5FileRenderRequest request;
            const bool worldAssembly=track.pitchAlgorithm==PitchAlgorithm::world;
            request.pitchBackend=worldAssembly?backend::PitchRenderBackend::world:backend::PitchRenderBackend::nsfHifigan;
            request.targetDurationSeconds=to-from;request.framePeriodMs=5.;request.stretchAlgorithm=worldAssembly?0:1;
            request.hifiganModelDirectory=hifiganModelDirectory;request.inference=inferenceConfiguration;
            request.nsfNoiseProtection=track.nsfNoiseProtection;request.nsfSmoothPitchTransitions=track.nsfSmoothPitchTransitions;
            request.nsfIncrementalRender=diagnosticNsfIncrementalRender.value_or(track.nsfNoiseProtection);
            request.neuralGuardStartSeconds=request.neuralGuardEndSeconds=0;
            std::string key="native-source-assembly-v1|"+group.id.toStdString();
            ProjectData authorProject;
            for(const auto& author:originalProject.tracks)if(author.id==track.id)authorProject.tracks.push_back(author);
            expandProjectClipParts(authorProject);
            for(std::size_t index=0;index<plan->members.size()&&issue.isEmpty();++index)
            {
                const auto& member=plan->members[index];
                const ClipData* owner=nullptr;
                for(const auto* candidate:orderedClips)
                    if(std::any_of(candidate->notes.begin(),candidate->notes.end(),[&](const auto& n){return n.id==member.noteId;})){owner=candidate;break;}
                if(!owner){issue="Virtual source assembly lost its expanded source owner";break;}
                auto memberRequest=makeRenderRequest(*owner,track,hifiganModelDirectory,inferenceConfiguration,false,false,&nativePitchLines,&nativeEnvelopes);
                const auto neutral=[&](const auto& values)
                {for(std::size_t i=0;i<values.size();++i)if(owner->startSeconds+i*.005>=member.from-1.e-9&&owner->startSeconds+i*.005<=member.to+1.e-9&&std::abs(values[i])>=1.e-6f)return false;return true;};
                if(std::any_of(memberRequest.robustPitchCurve.begin(),memberRequest.robustPitchCurve.end(),[](float v){return v>0.f;}))
                {issue="Virtual source assembly does not yet support robust pitch controls";break;}
                if(!neutral(memberRequest.tension)||!neutral(memberRequest.breath))
                {issue="Virtual source assembly does not yet support non-neutral tension or breath controls";break;}
                const auto sourceKey=owner->sourceFile.getFullPathName().toStdString(); auto readerIt=readers.find(sourceKey); if(readerIt==readers.end()||!readerIt->second){auto opened=std::shared_ptr<juce::AudioFormatReader>(formatManager.createReaderFor(owner->sourceFile));if(opened){readers[sourceKey]=opened;readerIt=readers.find(sourceKey);}}
                if(readerIt==readers.end()||!readerIt->second){issue="Virtual source recording is unavailable";break;}
                const auto& reader=*readerIt->second;
                const auto begin=juce::jlimit<juce::int64>(0,reader.lengthInSamples,
                    static_cast<juce::int64>(std::floor(member.sourceFromSeconds*reader.sampleRate)));
                const auto end=juce::jlimit<juce::int64>(begin,reader.lengthInSamples,
                    static_cast<juce::int64>(std::ceil(member.sourceToSeconds*reader.sampleRate)));
                const auto length=end-begin;
                if(length<=0||length>std::numeric_limits<int>::max())
                {issue="Virtual source assembly has invalid physical source coverage";break;}
                auto pcm=std::make_shared<juce::AudioBuffer<float>>(juce::jlimit(1,2,int(reader.numChannels)),int(length));
                pcm->clear();readerIt->second->read(pcm.get(),0,int(length),begin,true,pcm->getNumChannels()>1);
                auto author=std::make_shared<LoadedClip>();author->clip=*owner;
                // Recover AUTHOR fades/envelopes, not the projected internal
                // legacy-join suppression or newly added per-owner de-click.
                if(!authorProject.tracks.empty())for(const auto& original:authorProject.tracks.front().clips)
                    if(std::any_of(original.notes.begin(),original.notes.end(),[&](const auto& n){return n.id==member.noteId;}))
                    {
                        author->clip.gain=original.gain;author->clip.fadeInSeconds=original.fadeInSeconds;author->clip.fadeOutSeconds=original.fadeOutSeconds;
                        author->clip.crossfadeInSeconds=original.crossfadeInSeconds;author->clip.crossfadeOutSeconds=original.crossfadeOutSeconds;
                        author->clip.gainEnvelope=original.gainEnvelope;author->clip.inheritedGainEnvelopes=original.inheritedGainEnvelopes;
                        shiftClipGainEnvelopes(author->clip,original.startSeconds-owner->startSeconds);break;
                    }
                if(const auto spans=sourceEdgeSpans.find(owner->id);spans!=sourceEdgeSpans.end())author->sourceEdges=spans->second;
                author->clip.notes.clear();
                const auto origin=owner->startSeconds;
                auto gain=std::make_shared<const std::vector<float>>(std::move(memberRequest.noteGain));
                auto sourceMidi=std::make_shared<const std::vector<float>>(std::move(memberRequest.sourceMidi));
                auto formant=std::make_shared<const std::vector<float>>(std::move(memberRequest.formantSemitones));
                const bool mutedSource=owner->muted;
                // Same piecewise-linear frame-control sampling as RenderService.
                const auto sample=[](const std::vector<float>& values,double position,float fallback)
                {if(values.empty())return fallback;position=std::clamp(position,0.,double(values.size()-1));const auto i=std::size_t(position),j=std::min(i+1,values.size()-1);return values[i]+float(position-i)*(values[j]-values[i]);};
                backend::NsfHifiganSourcePart part;part.source=pcm;part.sampleRate=reader.sampleRate;
                part.supportFrom=member.from-from;part.supportTo=member.to-from;
                for(const auto& point:memberRequest.timeMap)part.timeMap.push_back({origin+point.targetSeconds-from,
                    owner->sourceOffsetSeconds+point.sourceSeconds-double(begin)/reader.sampleRate});
                part.gainAt=[author,plan,index,from,origin,gain,sample,mutedSource](double seconds)
                {
                    if(mutedSource)return 0.f;
                    const auto absolute=from+seconds,local=absolute-origin;
                    return author->clip.gain*clipGainEnvelopeAt(author->clip,local)*fadeEnvelope(*author,local,absolute)
                        *float(nativeVirtualMemberContribution(*plan,index,absolute))*sample(*gain,local/.005,1.f);
                };
                part.formantAt=[formant,from,origin](double seconds)
                {
                    if(formant->empty())return 0.f;
                    const auto pos=std::clamp((from+seconds-origin)/.005,0.,double(formant->size()-1));
                    const auto i=std::size_t(pos),j=std::min(i+1,formant->size()-1);
                    return (*formant)[i]+float(pos-i)*((*formant)[j]-(*formant)[i]);
                };
                part.sourceMidiAt=[sourceMidi,from,origin](double seconds)
                {
                    if(sourceMidi->empty())return 0.f;
                    const auto pos=std::clamp((from+seconds-origin)/.005,0.,double(sourceMidi->size()-1));
                    // Never interpolate a voiced frame through a source UV hole.
                    const auto i=std::size_t(pos),j=std::min(i+1,sourceMidi->size()-1);
                    if((*sourceMidi)[i]<=0||(*sourceMidi)[j]<=0)return 0.f;
                    return (*sourceMidi)[i]+float(pos-i)*((*sourceMidi)[j]-(*sourceMidi)[i]);
                };
                parts->push_back(std::move(part));
                key+="|"+renderKey(*owner,pitchAuthority,hifiganModelDirectory,inferenceConfiguration,utauResamplerFile,dsOptions,
                    defaultUtauOutputEngine,utauWavtoolFile,&bankStamp,&project.nativeConnections);
                if(const auto hash=authorWaveformHashes.find(member.noteId);hash!=authorWaveformHashes.end())key+="|author="+std::to_string(hash->second);
            }
            const auto* pitch=nativePitchLines.memberFor(plan->members.front().noteId);
            const bool hasGroupTarget=pitch&&pitch->line&&pitch->virtualSinglePitch;
             if(issue.isEmpty()&&!hasGroupTarget)
             {
                 bool voicedSource=false;for(const auto& part:*parts)for(double t=part.supportFrom;t<part.supportTo;t+=.005)if(part.sourceMidiAt&&part.sourceMidiAt(t)>0){voicedSource=true;break;}
                 if(voicedSource)issue="Virtual source assembly has no authoritative single target";
             }
            if(issue.isEmpty())
            {
                const auto frames=std::max(2,int(std::ceil((to-from)/.005))+1);
                request.targetMidi.reserve(std::size_t(frames));
                for(int i=0;i<frames;++i)request.targetMidi.push_back(hasGroupTarget?pitch->line->midiAt(std::min(to,from+i*.005)):0.f);
                request.sourceAssembly=parts;request.sourceBuffer=parts->front().source;request.sourceRate=parts->front().sampleRate;
                request.sourceDurationSeconds=request.sourceBuffer->getNumSamples()/request.sourceRate;
                juce::MemoryOutputStream targetStamp;for(float value:request.targetMidi)targetStamp.writeFloat(value);
                key+="|target="+juce::SHA256(targetStamp.getData(),targetStamp.getDataSize()).toHexString().toStdString();
            }
            if(issue.isNotEmpty())nativeSourceEdgeError+="Virtual group ["+group.id+"]: "+issue+"; ";
            activeRenderKeys.insert(key);auto& state=renderCache[key];if(!state)state=std::make_shared<RenderedClip>();
            if(issue.isEmpty())
            {
                const juce::ScopedLock sliceGuard(state->sliceLock);
                for(const auto& owner:loadedClips)if(owner->trackId==track.id.toStdString()&&!owner->virtualBindings.empty()
                    &&owner->virtualBindings.front().plan==plan&&owner->rendered&&!owner->rendered->scheduled.exchange(true))
                {
                    RenderedClip::SliceTarget target{owner->rendered,
                        int(std::llround((owner->clip.startSeconds-from)*request.sourceRate)),
                        std::max(1,int(std::llround(owner->clip.durationSeconds*request.sourceRate)))};
                    if(state->ready.load(std::memory_order_acquire))sliceInto(*state,target);
                    else state->pendingSlices.push_back(std::move(target));
                }
            }
            else for(const auto& owner:loadedClips)if(owner->trackId==track.id.toStdString()&&!owner->virtualBindings.empty()
                &&owner->virtualBindings.front().plan==plan&&owner->rendered&&!owner->rendered->scheduled.load())
                {owner->rendered->warning=issue;owner->rendered->finished.store(true,std::memory_order_release);}
            auto output=std::make_unique<LoadedClip>();
            output->clip.id="__virtual-source-assembly/"+plan->members.front().noteId;
            output->clip.startSeconds=from;output->clip.durationSeconds=to-from;output->clip.gain=1.f;
            output->trackId=track.id.toStdString();output->trackGain=track.volume;output->trackPan=juce::jlimit(-1.f,1.f,track.pan);output->meter=meter;output->rendered=state;
            loadedClips.push_back(std::move(output));
            if(issue.isNotEmpty()){state->warning=issue;state->finished.store(true,std::memory_order_release);continue;}
            if(state->finished.load(std::memory_order_acquire)&&!state->ready.load(std::memory_order_acquire))
            {state->finished.store(false);state->scheduled.store(false);}
            if(!state->scheduled.exchange(true))
                renderService.renderMld5File(std::move(request),[state,sliceInto,generation=nativeWaveformGeneration](backend::RenderedAudio result)
                {
                    if(result.buffer.getNumSamples()>0&&result.sampleRate>0)
                    {
                        state->buffer=std::move(result.buffer);state->sampleRate=result.sampleRate;
                        state->firstAudibleSample=0;state->lastAudibleSample=state->buffer.getNumSamples()-1;
                        state->nativePeaks=measureNativeRenderedPeaks(state->buffer,state->sampleRate);
                        state->backend=std::move(result.backend);state->warning=std::move(result.warning);state->ready.store(true,std::memory_order_release);
                    }
                    else state->warning=result.warning.isNotEmpty()?result.warning:"Virtual source assembly returned no audio";
                    {
                        const juce::ScopedLock sliceGuard(state->sliceLock);
                        for(const auto& target:state->pendingSlices)
                            if(state->ready.load(std::memory_order_acquire))sliceInto(*state,target);
                            else {target.clip->warning=state->warning;target.clip->finished.store(true,std::memory_order_release);}
                        state->pendingSlices.clear();
                    }
                    state->progress.store(1.f,std::memory_order_release);state->finished.store(true,std::memory_order_release);generation->fetch_add(1,std::memory_order_release);
                },{key,from,to,[state]{state->scheduled.store(false,std::memory_order_release);}});
        }
        for (auto& group : pendingGroups)
        {
            if (asyncBuildWasCancelled()) return;
            // A clip may have been dropped between grouping and loading (an
            // unreadable source), which would leave the slices misaligned.
            if (group.clips.size() < 2 || group.rendered.size() != group.clips.size()) continue;
            const auto mergedKey = mergedRenderKey(group.clips, pitchAuthority,
                hifiganModelDirectory, inferenceConfiguration, &project.nativeConnections);
            activeRenderKeys.insert(mergedKey);
            auto& phrase = renderCache[mergedKey];
            if (phrase == nullptr) phrase = std::make_shared<RenderedClip>();
            if (phrase->finished.load(std::memory_order_acquire)
                && !phrase->ready.load(std::memory_order_acquire))
            {
                phrase->scheduled.store(false, std::memory_order_release);
                phrase->finished.store(false, std::memory_order_release);
            }
            const auto sourceKey = group.clips.front()->sourceFile.getFullPathName().toStdString();
            const auto readerIt = readers.find(sourceKey);
            const auto fileRate = readerIt != readers.end() && readerIt->second != nullptr
                ? readerIt->second->sampleRate : outputSampleRate.load();
            std::vector<RenderedClip::SliceTarget> targets;
            targets.reserve(group.clips.size());
            auto targetOffset = 0.0;
            for (std::size_t index = 0; index < group.clips.size(); ++index)
            {
                if(group.mld5Request)
                {
                    const auto origin=group.clips.front()->startSeconds;const auto* clip=group.clips[index];
                    const auto start=int(std::llround((clip->startSeconds-origin)*fileRate));
                    RenderedClip::SliceTarget target{group.rendered[index],start,std::max(1,int(std::ceil(clip->durationSeconds*fileRate))+2)};
                    target.timelineOffsetSeconds=origin+start/fileRate-clip->startSeconds;
                    target.contributionNormalization=[members=group.loaded](double absolute)
                    {
                        float windows=0;
                        for(const auto& member:members){const auto t=absolute-member->clip.startSeconds;if(t>=0&&t<member->clip.durationSeconds)windows+=fadeEnvelope(*member,t,absolute);}
                        // One shared phase/audio may overlap itself in several
                        // retained owners. Never sum it twice; author gains and
                        // envelopes still apply exactly once in the mixer.
                        return 1.f/std::max(1.f,windows);
                    };
                    targets.push_back(std::move(target));
                }
                else
                {
                    const auto start = static_cast<int>(std::llround(targetOffset * fileRate));
                    targetOffset += group.clips[index]->durationSeconds;
                    const auto end = static_cast<int>(std::llround(targetOffset * fileRate));
                    targets.push_back({ group.rendered[index], start, std::max(1, end - start) });
                }
            }
            {
                const juce::ScopedLock sliceGuard(phrase->sliceLock);
                if (phrase->ready.load(std::memory_order_acquire))
                    for (const auto& target : targets)
                        sliceInto(*phrase, target);
                else
                    for (auto& target : targets)
                        phrase->pendingSlices.push_back(std::move(target));
            }
            if (!phrase->scheduled.exchange(true))
            {
                auto request = group.mld5Request?std::move(*group.mld5Request):mergedRequestFor(group.clips, track, hifiganModelDirectory,
                    inferenceConfiguration, diagnosticLegacyUvCarrier, diagnosticSkipSharedPitch.value_or(false), &nativePitchLines);
                request.nsfIncrementalRender = diagnosticNsfIncrementalRender.value_or(request.nsfIncrementalRender);
                renderService.renderMld5File(std::move(request),
                    [phrase, sliceInto](backend::RenderedAudio result) mutable
                    {
                        if (result.buffer.getNumSamples() <= 0 || result.sampleRate <= 0.0)
                        {
                            const juce::ScopedLock sliceGuard(phrase->sliceLock);
                            phrase->warning = result.warning.isNotEmpty() ? result.warning
                                : "Continuous native source render returned no audio";
                            for (const auto& target : phrase->pendingSlices)
                            {
                                target.clip->warning = phrase->warning;
                                target.clip->progress.store(1.0f, std::memory_order_release);
                                target.clip->finished.store(true, std::memory_order_release);
                            }
                            phrase->pendingSlices.clear();
                            phrase->finished.store(true, std::memory_order_release);
                            return;
                        }
                        phrase->buffer = std::move(result.buffer);
                        phrase->sampleRate = result.sampleRate;
                        phrase->backend = std::move(result.backend);
                        phrase->warning = std::move(result.warning);
                        const juce::ScopedLock sliceGuard(phrase->sliceLock);
                        phrase->ready.store(true, std::memory_order_release);
                        phrase->finished.store(true, std::memory_order_release);
                        for (const auto& target : phrase->pendingSlices)
                            sliceInto(*phrase, target);
                        phrase->pendingSlices.clear();
                    }, { mergedKey, group.clips.front()->startSeconds,
                         group.clips.back()->startSeconds + group.clips.back()->durationSeconds,
                         [phrase] { phrase->scheduled.store(false, std::memory_order_release); } });
            }
        }
    }
    std::erase_if(renderCache, [&](const auto& item)
    {
        return renderComponent == WavExportComponent::full && !activeRenderKeys.contains(item.first);
    });
    // Which entries are current has changed, so which notes have peaks has too.
    nativeWaveformGeneration->fetch_add(1, std::memory_order_release);
    utauWaveformGeneration.fetch_add(1, std::memory_order_release);
}

void AudioEngine::refreshUtauWaveforms()
{
    const DelegateReadGuard delegated(*this);
    if (delegated.get()) { delegated.get()->refreshUtauWaveforms(); return; }
    // Nothing has landed and no clip has moved: the snapshot in hand is still
    // the answer, and rebuilding it would copy every note's peaks for nothing.
    if (utauWaveformGeneration.load(std::memory_order_acquire)
        == utauWaveformSnapshotGeneration)
        return;
    utauWaveformSnapshotGeneration = utauWaveformGeneration.load(std::memory_order_acquire);
    refreshUtauWaveformSnapshot();
}

float AudioEngine::fadeEnvelope(const ClipData& clip, double localSeconds)
{
    auto gain = 1.0f;
    // Melodyne successive-join amplitude transitions are LINEAR complementary
    // fades (element amplitudeFadeIn/OutShapePow are always 1.0).  Each joined
    // element is back-to-back with its partner, so the fade-in of the following
    // element and the fade-out of the preceding element meet at the boundary
    // and together span the full MUSuccessiveJoin.amplitudeTransitionDuration.
    if (clip.crossfadeInSeconds > 1.0e-6)
    {
        const auto phase = static_cast<float>(juce::jlimit(0.0, 1.0,
            localSeconds / clip.crossfadeInSeconds));
        gain *= phase;
    }
    if (clip.crossfadeOutSeconds > 1.0e-6)
    {
        const auto phase = static_cast<float>(juce::jlimit(0.0, 1.0,
            (clip.durationSeconds - localSeconds) / clip.crossfadeOutSeconds));
        gain *= phase;
    }
    if (clip.fadeInSeconds > 1.0e-6)
    {
        const auto phase = static_cast<float>(juce::jlimit(0.0, 1.0,
            localSeconds / clip.fadeInSeconds));
        gain *= phase * phase * (3.0f - 2.0f * phase);
    }
    if (clip.fadeOutSeconds > 1.0e-6)
    {
        const auto phase = static_cast<float>(juce::jlimit(0.0, 1.0,
            (clip.durationSeconds - localSeconds) / clip.fadeOutSeconds));
        gain *= phase * phase * (3.0f - 2.0f * phase);
    }
    return gain;
}

const AudioEngine::NativeSourceEdgeSpan* AudioEngine::sourceEdgeAt(const LoadedClip& loaded,double local)
{
    const auto found=std::upper_bound(loaded.sourceEdges.begin(),loaded.sourceEdges.end(),local,[](double time,const auto& span){return time<span.begin;});
    if(found==loaded.sourceEdges.begin())return nullptr;
    const auto& span=*std::prev(found);return local>=span.begin&&local<span.end?&span:nullptr;
}
const AudioEngine::NativeVirtualBinding* AudioEngine::virtualBindingAt(const LoadedClip& loaded,double local,double absolute)
{
    const auto time=std::isfinite(absolute)?absolute:loaded.clip.startSeconds+local;
    for(const auto& binding:loaded.virtualBindings)
    {
        const auto& member=binding.plan->members[binding.member];
        if(time>=member.from&&time<member.to)return &binding;
    }
    return nullptr;
}
float AudioEngine::virtualContribution(const LoadedClip& loaded,double local,double absolute)
{
    // This owner's bound support is replaced by the ONE assembly output.
    // Outside that exact support (e.g. da in a da_re owner), retain its normal
    // independent rendering, fades, source clock and author gain unchanged.
    if(virtualBindingAt(loaded,local,absolute))return 0.f;
    return 1.f;
}
float AudioEngine::fadeEnvelope(const LoadedClip& loaded,double local,double absolute)
{
    auto gain=fadeEnvelope(loaded.clip,local)*virtualContribution(loaded,local,absolute); // author fades stay separately multiplicative
    const auto state=loaded.rendered&&loaded.rendered->ready.load(std::memory_order_acquire)?loaded.rendered:loaded.fallbackRendered;
    if(state&&state->contributionNormalization)gain*=state->contributionNormalization(std::isfinite(absolute)?absolute:loaded.clip.startSeconds+local);
    const auto* span=sourceEdgeAt(loaded,local);if(!span)return gain;
    const auto curve=[](double phase){const auto x=static_cast<float>(juce::jlimit(0.0,1.0,phase));return x*x*(3.0f-2.0f*x);};
    if(span->entryWindowActive)
        gain*=span->entryTo>span->entryFrom?curve((local-span->entryFrom)/(span->entryTo-span->entryFrom)):(local>=span->entryTo?1.0f:0.0f);
    if(span->exitWindowActive)
    {
        if(local>=span->termination)return 0.0f;
        gain*=span->exitTo>span->exitFrom?curve((span->exitTo-local)/(span->exitTo-span->exitFrom)):(local<span->exitTo?1.0f:0.0f);
    }
    return gain; // internal members stay flat: their termination metadata is not an exposed end
}
std::optional<float> AudioEngine::diagnosticNativeSourceEdgeGain(const juce::String& clipId,double local) const
{
    if (asyncBuildPending.load(std::memory_order_acquire)) return {};
    const DelegateReadGuard delegated(*this);
    if (delegated.get()) return delegated.get()->diagnosticNativeSourceEdgeGain(clipId,local);
    const juce::ScopedReadLock guard(renderLock);
    const auto found=std::find_if(loadedClips.begin(),loadedClips.end(),[&](const auto& loaded){return loaded->clip.id==clipId;});
    if(found==loadedClips.end())return {};return fadeEnvelope(**found,local);
}

void AudioEngine::getNextAudioBlock(const juce::AudioSourceChannelInfo& info)
{
    if (asyncCoordinator)
    {
        if (!auditionMode.load(std::memory_order_acquire)
            && asyncBuildPending.load(std::memory_order_acquire))
        {
            info.clearActiveBufferRegion();
            return;
        }
        if (!auditionMode.load(std::memory_order_acquire))
        {
            const DelegateReadGuard delegated(*this);
            if (delegated.get())
            {
                delegated.get()->outputSampleRate.store(outputSampleRate.load(std::memory_order_acquire),
                    std::memory_order_release);
                delegated.get()->getNextAudioBlock(info);
                return;
            }
        }
    }
    info.clearActiveBufferRegion();
    if (!playing.load() || info.buffer == nullptr || info.numSamples <= 0) return;

    const auto sampleRate = outputSampleRate.load();
    const auto blockStartSample = timelineSample.load();
    const auto blockStart = static_cast<double>(blockStartSample) / sampleRate;
    const auto blockEnd = static_cast<double>(blockStartSample + info.numSamples) / sampleRate;
    if (!auditionMode.load(std::memory_order_relaxed) && !offlineRendering.load(std::memory_order_relaxed))
        renderService.setPlaybackPosition(blockStart);
    const juce::ScopedReadLock guard(renderLock);
    // Export-only renders must never become the ordinary transport's voice.
    // The offline writer enables offlineRendering before requesting blocks.
    if (renderComponent != WavExportComponent::full && !offlineRendering.load()
        && !auditionMode.load()) return;

    for (const auto& [_, meter] : trackMeters)
        meter->store(meter->load(std::memory_order_relaxed) * 0.88f, std::memory_order_relaxed);

    if (auditionMode.load() && auditionReader != nullptr)
    {
        const auto readerRate = auditionReader->sampleRate;
        const auto firstSourcePosition = blockStart * readerRate;
        if (firstSourcePosition >= static_cast<double>(auditionReader->lengthInSamples))
        {
            playing.store(false);
            return;
        }
        // Raw source audition obeys the SAME transport endpoint as project
        // playback. This branch returns before the normal mix endpoint check.
        // Use the half-open output sample grid and leave the remaining block
        // zeroed (clearActiveBufferRegion above), never a timer-based overshoot.
        const auto physicalEnd = static_cast<double>(auditionReader->lengthInSamples) / readerRate;
        const auto requestedEnd = playUntilSeconds.load();
        const auto auditionEnd = requestedEnd > 0 ? std::min(physicalEnd, requestedEnd) : physicalEnd;
        const auto endSample = static_cast<juce::int64>(std::ceil(auditionEnd * sampleRate - 1.e-7));
        if (blockStartSample >= endSample) { timelineSample.store(endSample); playing.store(false); return; }
        const auto outputCount = static_cast<int>(std::min<juce::int64>(info.numSamples, endSample - blockStartSample));
        const auto lastSourcePosition = firstSourcePosition
            + static_cast<double>(std::max(0, outputCount - 1)) * readerRate / sampleRate;
        const auto sourceBase = static_cast<juce::int64>(std::floor(firstSourcePosition));
        const auto sourceCount = std::max(2, static_cast<int>(std::ceil(lastSourcePosition))
                                            - static_cast<int>(sourceBase) + 2);
        const auto sourceChannels = juce::jlimit(1, 2, static_cast<int>(auditionReader->numChannels));
        auditionScratch.setSize(sourceChannels, sourceCount, false, false, true);
        auditionScratch.clear();
        auditionReader->read(&auditionScratch, 0, sourceCount, sourceBase, true, sourceChannels > 1);
        for (int outputOffset = 0; outputOffset < outputCount; ++outputOffset)
        {
            const auto sourcePosition = firstSourcePosition
                + static_cast<double>(outputOffset) * readerRate / sampleRate - static_cast<double>(sourceBase);
            const auto leftIndex = juce::jlimit(0, sourceCount - 1, static_cast<int>(std::floor(sourcePosition)));
            const auto rightIndex = juce::jmin(sourceCount - 1, leftIndex + 1);
            const auto fraction = static_cast<float>(sourcePosition - std::floor(sourcePosition));
            const auto interpolate = [&, leftIndex, rightIndex, fraction](int channel)
            {
                const auto* samples = auditionScratch.getReadPointer(channel);
                return samples[leftIndex] + (samples[rightIndex] - samples[leftIndex]) * fraction;
            };
            const auto left = interpolate(0);
            const auto right = sourceChannels > 1 ? interpolate(1) : left;
            info.buffer->setSample(0, info.startSample + outputOffset, left);
            if (info.buffer->getNumChannels() > 1)
                info.buffer->setSample(1, info.startSample + outputOffset, right);
        }
        timelineSample.fetch_add(outputCount);
        if (blockStartSample + outputCount >= endSample) playing.store(false);
        if (!offlineRendering.load(std::memory_order_relaxed)) sendChangeMessage();
        return;
    }

    // A not-yet-rendered voice must not let the accompaniment run ahead. Keep
    // the common transport stationary, without waiting on this audio thread.
    if (!offlineRendering.load(std::memory_order_relaxed)
        && pendingAudioInRange(blockStart, blockEnd)) return;

    std::unordered_map<std::string, std::vector<float>> overlapEnvelopeSums;
    std::unordered_map<std::string, std::vector<unsigned short>> overlapCounts;
    // Both ends use the same half-open sample boundary. floor(start) and
    // ceil(end) otherwise count a shared seam twice, even at an exact sample
    // time when subtraction from blockStart introduces rounding error.
    const auto blockOffsetAt = [&](double seconds)
    {
        return static_cast<int>(juce::jlimit(0.0, static_cast<double>(info.numSamples),
            std::ceil(seconds * sampleRate - 1.0e-7) - static_cast<double>(blockStartSample)));
    };
    const auto edgeLocalTime = [&](const LoadedClip& loaded,double legacyLocal,int blockOffset)
    {
        if(loaded.sourceEdges.empty())return legacyLocal; // legacy arithmetic stays bit-identical
        auto origin=loaded.clip.startSeconds*sampleRate;
        const auto grid=std::round(origin);
        if(std::abs(origin-grid)<=1.e-7)origin=grid;
        // Use the same absolute sample grid as PCM reads. Adding two seconds
        // fractions can put the first child sample one ULP before its start,
        // miss its edge span and emit one full-volume sample at the seam.
        return (static_cast<double>(blockStartSample+blockOffset)-origin)/sampleRate;
    };
    for (const auto& loaded : loadedClips)
    {
        if (!exportTrackFilter.empty() && loaded->trackId != exportTrackFilter) continue;
        if (!loaded->smoothOverlaps) continue;
        const auto& clip = loaded->clip;
        const auto clipEnd = clip.startSeconds + clip.durationSeconds;
        const auto overlapStart = std::max(blockStart, clip.startSeconds);
        const auto overlapEnd = std::min(blockEnd, clipEnd);
        if (overlapEnd <= overlapStart) continue;
        auto& sums = overlapEnvelopeSums[loaded->trackId];
        auto& counts = overlapCounts[loaded->trackId];
        if (sums.empty()) sums.assign(static_cast<std::size_t>(info.numSamples), 0.0f);
        if (counts.empty()) counts.assign(static_cast<std::size_t>(info.numSamples), 0);
        const auto begin = blockOffsetAt(overlapStart);
        const auto end = blockOffsetAt(overlapEnd);
        for (auto output = begin; output < end; ++output)
        {
            const auto absoluteSeconds = blockStart + static_cast<double>(output) / sampleRate;
            const auto local = edgeLocalTime(*loaded,absoluteSeconds-clip.startSeconds,output);
            const auto virtualTime=static_cast<double>(blockStartSample+output)/sampleRate;
            if(sourceEdgeAt(*loaded,local)!=nullptr||virtualBindingAt(*loaded,local,virtualTime)!=nullptr)continue; // explicit source/group route is not an overlap-normalisation contributor
            sums[static_cast<std::size_t>(output)] += fadeEnvelope(*loaded,local,virtualTime);
            ++counts[static_cast<std::size_t>(output)];
        }
    }

    const auto smoothedGain = [&](const LoadedClip& loaded, double localSeconds,
                                  int blockOffset)
    {
        localSeconds=edgeLocalTime(loaded,localSeconds,blockOffset);
        const auto virtualTime=static_cast<double>(blockStartSample+blockOffset)/sampleRate;
        auto envelope = fadeEnvelope(loaded, localSeconds,virtualTime);
        if (loaded.smoothOverlaps && sourceEdgeAt(loaded,localSeconds)==nullptr && virtualBindingAt(loaded,localSeconds,virtualTime)==nullptr)
        {
            const auto sums = overlapEnvelopeSums.find(loaded.trackId);
            const auto counts = overlapCounts.find(loaded.trackId);
            if (sums != overlapEnvelopeSums.end() && counts != overlapCounts.end()
                && counts->second[static_cast<std::size_t>(blockOffset)] > 1)
            {
                const auto total = sums->second[static_cast<std::size_t>(blockOffset)];
                if (total > 1.0e-6f) envelope /= std::max(0.5f, total);
            }
        }
        return loaded.clip.gain * envelope
            * clipGainEnvelopeAt(loaded.clip,localSeconds);
    };

    for (auto& loaded : loadedClips)
    {
        // One file per track: everything else is passed over rather than
        // silenced, so the overlap sums above stay this track's own.
        if (!exportTrackFilter.empty() && loaded->trackId != exportTrackFilter) continue;
        const auto& clip = loaded->clip;
        auto renderedState = loaded->rendered != nullptr
                && loaded->rendered->ready.load(std::memory_order_acquire)
            ? loaded->rendered : loaded->fallbackRendered;
        const auto clipEnd = clip.startSeconds + clip.durationSeconds;
        const auto soundStart = loaded->diffSinger && renderedState != nullptr
            ? std::min(clip.startSeconds,clip.startSeconds+renderedState->timelineOffsetSeconds) : clip.startSeconds;
        const auto overlapStart = std::max(blockStart, soundStart);
        const auto overlapEnd = std::min(blockEnd, clipEnd);
        if (overlapEnd <= overlapStart) continue;

        const auto outputBegin = blockOffsetAt(overlapStart);
        const auto outputEnd = blockOffsetAt(overlapEnd);
        const auto outputCount = outputEnd - outputBegin;
        if (outputCount <= 0) continue;

        if (renderedState != nullptr
            && renderedState->ready.load(std::memory_order_acquire)
            && renderedState->buffer.getNumSamples() > 0)
        {
            const auto& rendered = renderedState->buffer;
            const auto renderedRate = renderedState->sampleRate;
            const auto renderedChannels = juce::jlimit(1, 2, rendered.getNumChannels());
            const auto sourceOrigin = (clip.startSeconds + renderedState->timelineOffsetSeconds) * sampleRate;
            const auto sourceIsOnGrid = std::abs(renderedRate - sampleRate) <= 1.0e-9
                && std::isfinite(sourceOrigin) && std::abs(sourceOrigin - std::round(sourceOrigin)) <= 1.0e-7;
            // Same-rate clips placed on the sample grid must read exact PCM.
            // Subtracting large seconds first otherwise creates tiny fractional
            // interpolation at exact zeros in repeated placements.
            const auto firstPosition = sourceIsOnGrid
                ? static_cast<double>(blockStartSample + outputBegin) - std::round(sourceOrigin)
                : (blockStart + static_cast<double>(outputBegin) / sampleRate
                    - clip.startSeconds - renderedState->timelineOffsetSeconds) * renderedRate;
            const auto [leftPan, rightPan] = panGains(loaded->trackPan, renderedChannels == 1);
            for (int outputOffset = 0; outputOffset < outputCount; ++outputOffset)
            {
                const auto position = firstPosition + (sourceIsOnGrid
                    ? static_cast<double>(outputOffset)
                    : static_cast<double>(outputOffset) * renderedRate / sampleRate);
                if (position < 0.0 || position >= static_cast<double>(rendered.getNumSamples()))
                    continue;
                const auto leftIndex = juce::jlimit(0, rendered.getNumSamples() - 1,
                                                     static_cast<int>(std::floor(position)));
                const auto rightIndex = std::min(rendered.getNumSamples() - 1, leftIndex + 1);
                const auto fraction = static_cast<float>(position - std::floor(position));
                const auto interpolate = [&](int channel)
                {
                    const auto* samples = rendered.getReadPointer(channel);
                    if (fraction == 0.0f) return samples[leftIndex];
                    return samples[leftIndex] + (samples[rightIndex] - samples[leftIndex]) * fraction;
                };
                const auto sourceLeft = interpolate(0);
                const auto sourceRight = renderedChannels > 1 ? interpolate(1) : sourceLeft;
                const auto absoluteSeconds = blockStart
                    + static_cast<double>(outputBegin + outputOffset) / sampleRate;
                const auto gain = smoothedGain(*loaded,
                    absoluteSeconds - clip.startSeconds, outputBegin + outputOffset)
                    * loaded->trackGain;
                const auto destination = info.startSample + outputBegin + outputOffset;
                const auto renderedLeft = sourceLeft * gain * leftPan;
                const auto renderedRight = sourceRight * gain * rightPan;
                info.buffer->addSample(0, destination, renderedLeft);
                if (info.buffer->getNumChannels() > 1)
                    info.buffer->addSample(1, destination, renderedRight);
                if (loaded->meter != nullptr)
                {
                    const auto peak = std::max(std::abs(renderedLeft), std::abs(renderedRight));
                    loaded->meter->store(std::max(loaded->meter->load(std::memory_order_relaxed), peak),
                                         std::memory_order_relaxed);
                }
            }
            continue;
        }

        // MIDI-backed UTAU clips have no AudioFormatReader.  Until their
        // asynchronous phrase render is ready they are intentionally silent.
        if (loaded->reader == nullptr) continue;

        const auto readerRate = loaded->reader->sampleRate;
        const auto sourceDuration = clip.sourceDurationSeconds > 1.0e-9
            ? clip.sourceDurationSeconds : clip.durationSeconds;
        const auto playbackRate = loaded->accompaniment ? 1.0
            : sourceDuration / std::max(0.001, clip.durationSeconds);
        const auto firstSourcePosition = clip.sourceOffsetSeconds * readerRate
            + (blockStart + static_cast<double>(outputBegin) / sampleRate - clip.startSeconds)
                * playbackRate * readerRate;
        const auto lastSourcePosition = firstSourcePosition
            + static_cast<double>(outputCount - 1) * playbackRate * readerRate / sampleRate;
        const auto sourceBase = static_cast<juce::int64>(std::floor(firstSourcePosition));
        const auto sourceCount = static_cast<int>(std::ceil(lastSourcePosition))
            - static_cast<int>(sourceBase) + 2;
        if (sourceBase < 0 || sourceCount <= 1) continue;

        const auto sourceChannels = juce::jlimit(1, 2, static_cast<int>(loaded->reader->numChannels));
        loaded->scratch.setSize(sourceChannels, sourceCount, false, false, true);
        loaded->scratch.clear();
        loaded->reader->read(&loaded->scratch, 0, sourceCount, sourceBase, true, sourceChannels > 1);

        const auto [leftPan, rightPan] = panGains(loaded->trackPan, sourceChannels == 1);
        for (int outputOffset = 0; outputOffset < outputCount; ++outputOffset)
        {
            const auto sourcePosition = firstSourcePosition
                + static_cast<double>(outputOffset) * playbackRate * readerRate / sampleRate
                - static_cast<double>(sourceBase);
            const auto leftIndex = juce::jlimit(0, sourceCount - 1, static_cast<int>(std::floor(sourcePosition)));
            const auto rightIndex = juce::jmin(sourceCount - 1, leftIndex + 1);
            const auto fraction = static_cast<float>(sourcePosition - std::floor(sourcePosition));
            const auto interpolate = [&, leftIndex, rightIndex, fraction](int channel)
            {
                const auto* samples = loaded->scratch.getReadPointer(channel);
                return samples[leftIndex] + (samples[rightIndex] - samples[leftIndex]) * fraction;
            };
            const auto sourceLeft = interpolate(0);
            const auto sourceRight = sourceChannels > 1 ? interpolate(1) : sourceLeft;
            const auto absoluteSeconds = blockStart + static_cast<double>(outputBegin + outputOffset) / sampleRate;
            const auto gain = smoothedGain(*loaded,
                absoluteSeconds - clip.startSeconds, outputBegin + outputOffset)
                * loaded->trackGain;
            const auto destination = info.startSample + outputBegin + outputOffset;
            const auto renderedLeft = sourceLeft * gain * leftPan;
            const auto renderedRight = sourceRight * gain * rightPan;
            info.buffer->addSample(0, destination, renderedLeft);
            if (info.buffer->getNumChannels() > 1)
                info.buffer->addSample(1, destination, renderedRight);
            if (loaded->meter != nullptr)
            {
                const auto peak = std::max(std::abs(renderedLeft), std::abs(renderedRight));
                loaded->meter->store(std::max(loaded->meter->load(std::memory_order_relaxed), peak),
                                     std::memory_order_relaxed);
            }
        }
    }

    // A Melodyne project may contain several overlapping elements whose
    // individual gains are valid but whose sum exceeds full scale.  Apply one
    // linked sample envelope (fast attack, slow release) after mixing so block
    // boundaries cannot become gain steps or digital crack/burst artefacts.
    auto limiterGain = masterLimiterGain.load(std::memory_order_relaxed);
    const auto attackMemory = std::exp(-1.0f / static_cast<float>(
        std::max(1.0, sampleRate) * 0.0005));
    const auto releaseMemory = std::exp(-1.0f / static_cast<float>(
        std::max(1.0, sampleRate) * 0.18));
    for (int index = 0; index < info.numSamples; ++index)
    {
        auto linkedPeak = 0.0f;
        for (int channel = 0; channel < info.buffer->getNumChannels(); ++channel)
            linkedPeak = std::max(linkedPeak, std::abs(info.buffer->getSample(
                channel, info.startSample + index)));
        const auto target = linkedPeak > 0.98f ? 0.98f / linkedPeak : 1.0f;
        const auto memory = target < limiterGain ? attackMemory : releaseMemory;
        limiterGain = target + (limiterGain - target) * memory;
        for (int channel = 0; channel < info.buffer->getNumChannels(); ++channel)
        {
            auto value = info.buffer->getSample(channel, info.startSample + index) * limiterGain;
            const auto magnitude = std::abs(value);
            if (magnitude > 0.98f)
                value = std::copysign(0.98f + 0.02f
                    * std::tanh((magnitude - 0.98f) / 0.02f), value);
            info.buffer->setSample(channel, info.startSample + index, value);
        }
    }
    masterLimiterGain.store(limiterGain, std::memory_order_relaxed);

    const auto nextSample = timelineSample.fetch_add(info.numSamples) + info.numSamples;
    const auto reached = static_cast<double>(nextSample) / sampleRate;
    const auto until = playUntilSeconds.load();
    if (reached >= projectDurationSeconds.load() || (until > 0.0 && reached >= until))
        playing.store(false);
    if (!offlineRendering.load(std::memory_order_relaxed)) sendChangeMessage();
}

void AudioEngine::play()
{
    if (!auditionMode.load(std::memory_order_acquire))
    {
        const std::lock_guard<std::mutex> ownerGuard(delegatedOwnerMutex);
        const DelegateReadGuard delegated(*this);
        if (delegated.get())
        {
            delegated.get()->play();
            playing.store(true, std::memory_order_release);
            return;
        }
    }
    auto duration = projectDurationSeconds.load();
    {
        const juce::ScopedReadLock guard(renderLock);
        if (auditionMode.load() && auditionReader != nullptr)
            duration = static_cast<double>(auditionReader->lengthInSamples) / auditionReader->sampleRate;
    }
    if (duration > 0.0 && position() >= duration)
        setPosition(0.0);
    if(!auditionMode.load()&&nativeScorePrerollStartSeconds.load()<0&&std::abs(position())<.5/outputSampleRate.load())
        setPosition(nativeScorePrerollStartSeconds.load());
    playing.store(true);
    sendChangeMessage();
}

void AudioEngine::setPlayUntil(double seconds)
{
    const auto value = std::isfinite(seconds) ? std::max(0.0, seconds) : 0.0;
    playUntilSeconds.store(value);
    const std::lock_guard<std::mutex> ownerGuard(delegatedOwnerMutex);
    const DelegateReadGuard delegated(*this);
    if (delegated.get()) delegated.get()->setPlayUntil(value);
}

void AudioEngine::stop()
{
    playing.store(false);
    masterLimiterGain.store(1.0f, std::memory_order_relaxed);
    {
        const std::lock_guard<std::mutex> ownerGuard(delegatedOwnerMutex);
        const DelegateReadGuard delegated(*this);
        if (delegated.get()) delegated.get()->stop();
    }
    {
        const juce::ScopedReadLock guard(renderLock);
        for (const auto& [_, meter] : trackMeters)
            meter->store(0.0f, std::memory_order_relaxed);
    }
    sendChangeMessage();
}

void AudioEngine::setPosition(double seconds)
{
    const auto minimum=auditionMode.load()?0.0:nativeScorePrerollStartSeconds.load();
    const auto value=std::max(minimum,std::isfinite(seconds)?seconds:0.0);
    timelineSample.store(static_cast<juce::int64>(value * outputSampleRate.load()));
    if (!auditionMode.load(std::memory_order_acquire))
    {
        const std::lock_guard<std::mutex> ownerGuard(delegatedOwnerMutex);
        const DelegateReadGuard delegated(*this);
        if (delegated.get()) delegated.get()->setPosition(value);
    }
    if (!auditionMode.load()) renderService.setPlaybackPosition(position());
    sendChangeMessage();
}

double AudioEngine::position() const
{
    if (auditionMode.load(std::memory_order_acquire))
        return static_cast<double>(timelineSample.load()) / outputSampleRate.load();
    const DelegateReadGuard delegated(*this);
    if (delegated.get()) return delegated.get()->position();
    return static_cast<double>(timelineSample.load()) / outputSampleRate.load();
}

bool AudioEngine::isPlaying() const
{
    if (auditionMode.load(std::memory_order_acquire)) return playing.load(std::memory_order_acquire);
    const DelegateReadGuard delegated(*this);
    return delegated.get() ? delegated.get()->isPlaying() : playing.load(std::memory_order_acquire);
}

double AudioEngine::playbackSampleRate() const
{
    const DelegateReadGuard delegated(*this);
    return delegated.get() ? delegated.get()->playbackSampleRate() : outputSampleRate.load();
}

double AudioEngine::nativeScorePrerollStart() const
{
    const DelegateReadGuard delegated(*this);
    return delegated.get() ? delegated.get()->nativeScorePrerollStart() : nativeScorePrerollStartSeconds.load();
}

float AudioEngine::trackPeak(const juce::String& trackId) const
{
    if (asyncBuildPending.load(std::memory_order_acquire)) return 0.0f;
    const DelegateReadGuard delegated(*this);
    if (delegated.get()) return delegated.get()->trackPeak(trackId);
    const juce::ScopedReadLock guard(renderLock);
    if (const auto found = trackMeters.find(trackId.toStdString()); found != trackMeters.end())
        return found->second->load(std::memory_order_relaxed);
    return 0.0f;
}

bool AudioEngine::pendingAudioInRange(double start, double end) const
{
    const auto until = playUntilSeconds.load(std::memory_order_relaxed);
    if (until > start) end = std::min(end, until);
    for (const auto& loaded : loadedClips)
    {
        const auto& state = loaded->rendered;
        if (loaded->clip.muted || state == nullptr
            || state->ready.load(std::memory_order_acquire)
            || state->finished.load(std::memory_order_acquire)) continue;
        const auto from = loaded->clip.startSeconds + state->timelineOffsetSeconds;
        const auto to = loaded->clip.startSeconds + loaded->clip.durationSeconds;
        if (from < end && to > start) return true;
    }
    return false;
}

bool AudioEngine::playbackNeedsRender(double lookAheadSeconds) const
{
    const DelegateReadGuard delegated(*this);
    if (asyncBuildPending.load(std::memory_order_acquire)) return true;
    if (delegated.get()) return delegated.get()->playbackNeedsRender(lookAheadSeconds);
    const juce::ScopedReadLock guard(renderLock);
    if (auditionMode.load()) return false;
    return pendingAudioInRange(position(), position() + std::max(0.001, lookAheadSeconds));
}

std::optional<double> AudioEngine::renderProgress() const
{
    if (asyncBuildPending.load(std::memory_order_acquire)) return 0.0;
    const DelegateReadGuard delegated(*this);
    if (delegated.get()) return delegated.get()->renderProgress();
    const juce::ScopedReadLock guard(renderLock);
    int total = 0;
    auto completed = 0.0;
    auto anyUnfinished = false;
    for (const auto& loaded : loadedClips)
        if (loaded->rendered != nullptr)
        {
            ++total;
            const auto done = loaded->rendered->finished.load(std::memory_order_acquire);
            if (!done) anyUnfinished = true;
            completed += done ? 1.0 : static_cast<double>(loaded->rendered->progress.load(
                std::memory_order_acquire));
        }
    // Reporting no progress means finished, so a clip whose progress reached
    // 1.0 before its result was published must not count: callers that wait
    // for this and then export were told to go ahead too early and failed
    // with "pre-render is still running".
    if (total == 0 || (!anyUnfinished && completed >= static_cast<double>(total)))
        return std::nullopt;
    return juce::jlimit(0.0, 0.999, completed / static_cast<double>(total));
}

bool AudioEngine::hasPlayableRenderedAudio() const
{
    if (asyncBuildPending.load(std::memory_order_acquire)) return false;
    const DelegateReadGuard delegated(*this);
    if (delegated.get()) return delegated.get()->hasPlayableRenderedAudio();
    const juce::ScopedReadLock guard(renderLock);
    for (const auto& loaded : loadedClips)
        for (const auto& rendered : { loaded->rendered, loaded->fallbackRendered })
            if (rendered != nullptr
                && rendered->ready.load(std::memory_order_acquire)
                && rendered->buffer.getNumSamples() > 0)
                return true;
    return false;
}

bool AudioEngine::hasCurrentRenderedAudio() const
{
    if (asyncBuildPending.load(std::memory_order_acquire)) return false;
    const DelegateReadGuard delegated(*this);
    if (delegated.get()) return delegated.get()->hasCurrentRenderedAudio();
    const juce::ScopedReadLock guard(renderLock);
    for (const auto& loaded : loadedClips)
        if (loaded->rendered != nullptr
            && loaded->rendered->ready.load(std::memory_order_acquire)
            && loaded->rendered->buffer.getNumSamples() > 0
            && loaded->rendered->lastAudibleSample >= loaded->rendered->firstAudibleSample)
            return true;
    return false;
}

bool AudioEngine::rewindToFirstPlayableRenderedAudio(double leadInSeconds)
{
    if (asyncBuildPending.load(std::memory_order_acquire)) return false;
    const DelegateReadGuard delegated(*this);
    if (delegated.get()) return delegated.get()->rewindToFirstPlayableRenderedAudio(leadInSeconds);
    std::optional<double> firstAudibleSeconds;
    {
        const juce::ScopedReadLock guard(renderLock);
        for (const auto& loaded : loadedClips)
        {
            const auto rendered = loaded->rendered != nullptr
                    && loaded->rendered->ready.load(std::memory_order_acquire)
                ? loaded->rendered : loaded->fallbackRendered;
            if (rendered == nullptr
                || !rendered->ready.load(std::memory_order_acquire)
                || rendered->sampleRate <= 0.0
                || rendered->lastAudibleSample < rendered->firstAudibleSample)
                continue;
            const auto absolute = loaded->clip.startSeconds
                + rendered->timelineOffsetSeconds
                + static_cast<double>(rendered->firstAudibleSample) / rendered->sampleRate;
            firstAudibleSeconds = firstAudibleSeconds
                ? std::min(*firstAudibleSeconds, absolute) : absolute;
        }
    }
    if (!firstAudibleSeconds) return false;
    setPosition(std::max(0.0, *firstAudibleSeconds - std::max(0.0, leadInSeconds)));
    return true;
}

juce::String AudioEngine::activeRenderBackends() const
{
    if (asyncBuildPending.load(std::memory_order_acquire)) return {};
    const DelegateReadGuard delegated(*this);
    if (delegated.get()) return delegated.get()->activeRenderBackends();
    const juce::ScopedReadLock guard(renderLock);
    juce::StringArray names;
    for (const auto& loaded : loadedClips)
        if (loaded->rendered != nullptr
            && loaded->rendered->ready.load(std::memory_order_acquire)
            && loaded->rendered->backend.isNotEmpty())
            names.addIfNotAlreadyThere(loaded->rendered->backend);
    names.sort(true);
    return names.joinIntoString(" + ");
}

juce::String AudioEngine::activeRenderWarnings() const
{
    if (asyncBuildPending.load(std::memory_order_acquire)) return {};
    if (asyncBuildFailed.load(std::memory_order_acquire)) return "Project audio rebuild failed";
    const DelegateReadGuard delegated(*this);
    if (delegated.get()) return delegated.get()->activeRenderWarnings();
    const juce::ScopedReadLock guard(renderLock);
    juce::StringArray warnings;
    if(nativeSourceEdgeError.isNotEmpty())warnings.add(nativeSourceEdgeError);
    for (const auto& loaded : loadedClips)
        if (loaded->rendered != nullptr
            && loaded->rendered->finished.load(std::memory_order_acquire)
            && loaded->rendered->warning.isNotEmpty())
            warnings.addIfNotAlreadyThere(loaded->rendered->warning);
    return warnings.joinIntoString("; ");
}

juce::StringArray AudioEngine::renderCapabilityWarnings(const ProjectData& project, UtauOutputEngine defaultEngine)
{
    // Native NSF voicebank synthesis shares OTO timing, velocity and STP.
    // HiFisampler implements its own FLAG catalogue; WCSNDM-only names warn.
    // Audio-source backends keep their common pitch/amplitude parameters.
    juce::StringArray warnings;
    for (const auto& track : project.tracks)
    {
        const auto nativeOto = trackUsesVoicebankSynthesis(track) && !trackIsDiffSinger(track)
            && effectiveUtauOutputEngine(track, defaultEngine) == UtauOutputEngine::pcNsfHifigan;
        if (track.accompaniment || (track.pitchAlgorithm == PitchAlgorithm::utau && !nativeOto)) continue;
        auto usesFlags = track.utauGlobalFlags.trim().isNotEmpty();
        auto usesFlagCurve = false;
        auto usesConsonantVelocity = false;
        auto usesTimingOverride = false;
        auto usesStp = false;
        auto usesRegionFlags = false;
        for (const auto& clip : track.clips)
            for (const auto& note : clip.notes)
            {
                usesFlags = usesFlags || note.utauFlags.trim().isNotEmpty();
                usesFlagCurve = usesFlagCurve || note.utauFlagCurveEnabled;
                usesConsonantVelocity = usesConsonantVelocity
                    || (note.utauConsonantVelocity != inheritedUtauConsonantVelocity
                        && note.utauConsonantVelocity != 100);
                // Material P/overlap snapshots are also the canonical native
                // source geometry, not an unsupported UTAU-only override. Only
                // suppress a warning when the stored source markers AGREE;
                // independently edited protocol values still need a warning.
                // GUI198: in-memory Melodyne conversions carry the same native
                // source snapshot without a published material binding; other
                // unbound protocol overrides are still reported.
                const auto boundTiming = ((note.materialAudioId.isNotEmpty() && note.materialRegionId.isNotEmpty())
                        || note.nativeProvenance == "melodyne")
                    && note.nativeSourceStartSeconds >= 0 && note.nativeSourceEndSeconds > note.nativeSourceStartSeconds
                    && !note.nativeSegments.empty();
                const auto sourceOrigin = note.materialSourceStartSeconds >= 0
                    ? note.materialSourceStartSeconds : note.nativeSourceStartSeconds;
                const auto sourceLength = std::max(0.0, note.nativeSourceEndSeconds - note.nativeSourceStartSeconds);
                const auto projectedP = juce::jlimit(0.0, sourceLength,
                    sourceOrigin + note.utauPreutteranceSeconds - note.nativeSourceStartSeconds);
                const auto pIsSnapshot = boundTiming && std::all_of(note.nativeSegments.begin(),note.nativeSegments.end(),
                    [&](const auto& segment){return std::abs(segment.alignmentSeconds-projectedP)<=1.0e-6;});
                const auto overlapIsSnapshot = boundTiming && std::all_of(note.nativeSegments.begin(),note.nativeSegments.end(),
                    [&](const auto& segment){return std::abs(segment.overlapSeconds-note.utauOverlapSeconds)<=1.0e-6;});
                usesTimingOverride = usesTimingOverride
                    || (note.utauPreutteranceOverrideEnabled && std::abs(note.utauPreutteranceSeconds) > 1.0e-6 && !pIsSnapshot)
                    || (note.utauOverlapOverrideEnabled && std::abs(note.utauOverlapSeconds) > 1.0e-6 && !overlapIsSnapshot);
                usesStp = usesStp || std::abs(note.utauStpSeconds) > 1.0e-6;
                usesRegionFlags = usesRegionFlags || note.utauFlagSplit
                    || note.utauRegionFlags1.isNotEmpty()
                    || note.utauRegionFlags2.isNotEmpty()
                    || note.utauRegionFlags3.isNotEmpty()
                    || note.utauRegionFlags4.isNotEmpty();
            }
        const auto note = [&](const juce::String& feature)
        {
            warnings.addIfNotAlreadyThere("[" + track.name + "] " + feature);
        };
        if (nativeOto) {
            juce::StringArray ignored;
            const auto inspect = [&](const juce::String& text) {
                ignored.addArray(backend::HifisamplerFlags::parse(text).unsupported);
            };
            inspect(track.utauGlobalFlags);
            for (const auto& clip : track.clips) for (const auto& n : clip.notes) {
                inspect(n.utauFlags);
                if (n.utauFlagSplit) for (const auto* value : { &n.utauRegionFlags1, &n.utauRegionFlags2, &n.utauRegionFlags3, &n.utauRegionFlags4 }) inspect(*value);
                if (n.utauFlagCurveEnabled) for (const auto& c : n.utauFlagCurves) {
                    const auto name = c.flag.startsWith("HIFI:") ? c.flag.substring(5) : c.flag;
                    if (!backend::hifiDefinition(name)) ignored.addIfNotAlreadyThere(c.flag);
                }
            }
            ignored.removeDuplicates(false);
            if (!ignored.isEmpty()) note(I18n::uiText("engine.hifiUnsupportedFlags") + ignored.joinIntoString(", "));
        }
        else if (usesFlags || usesFlagCurve)
            note(I18n::uiText("engine.flagsUtauOnly"));

        if (usesConsonantVelocity && !nativeOto)
            note(I18n::uiText("engine.velocityUtauOnly"));
        if (usesTimingOverride && !nativeOto)
            note(I18n::uiText("engine.timingOverrideUtauOnly"));
        if (usesStp && !nativeOto)
            note(I18n::uiText("engine.stpUtauOnly"));
        if (usesRegionFlags && !nativeOto)
            note(I18n::uiText("engine.regionFlagsUtauOnly"));
    }
    return warnings;
}

juce::String AudioEngine::componentExportIssue(const ProjectData& project,
    const juce::File& engine, const juce::String& trackId,
    const std::vector<juce::String>& noteIds, juce::Range<double> range,
    const juce::String& auditionTrack, UtauOutputEngine defaultEngine)
{
    const auto anySolo = std::any_of(project.tracks.begin(), project.tracks.end(),
        [](const auto& track) { return track.solo; });
    bool hasSound = false;
    for (const auto& track : project.tracks)
    {
        if (trackId.isNotEmpty() && track.id != trackId) continue;
        if (!trackIsAudible(track.muted, track.solo, anySolo, track.referenceOnly, track.id == auditionTrack)) continue;
        for (const auto& clip : track.clips)
        {
            if (clip.muted || (range.getLength() > 0 &&
                (clip.startSeconds >= range.getEnd() || clip.startSeconds + clip.durationSeconds <= range.getStart()))) continue;
            if (track.accompaniment && clip.sourceFile.existsAsFile())
                return track.name + ": 伴奏轨道直接播放原音，不提供气声 / 非气声合成分量。";
            if (track.pitchAlgorithm == PitchAlgorithm::utau)
            {
                for (const auto& note : clip.notes)
                {
                    if (!noteIds.empty() && std::find(noteIds.begin(), noteIds.end(), note.id) == noteIds.end()) continue;
                    if (backend::isRestLyric(note.label)) continue;
                    hasSound = true;
                    if (!track.compose || backend::DiffSingerRenderer::isVoicebank(track.voicebankDirectory) || note.label.trim().isEmpty()
                        || effectiveUtauOutputEngine(track, defaultEngine) == UtauOutputEngine::pcNsfHifigan
                        || !backend::UtauRenderer::supportsComponentExport(effectiveUtauResampler(track, engine), note.utauFlags + track.utauGlobalFlags))
                        return track.name + ": UTAU 分量导出需要 WCSNDM 的纯 K2 内核（无 u / Mm 混合）；DS 暂不支持。";
                }
            }
            else
            {
                if (!clip.sourceFile.existsAsFile()) continue;
                hasSound = true;
                if (!track.compose || clip.notes.empty() ||
                    (track.pitchAlgorithm != PitchAlgorithm::llsm2 && track.pitchAlgorithm != PitchAlgorithm::world))
                    return track.name + ": 当前调音方式不提供气声 / 非气声分量（支持 LLSM、WORLD）。";
            }
        }
    }
    return hasSound ? juce::String{} : juce::String("当前导出范围没有可分离的人声。");
}

bool AudioEngine::exportWav(const juce::File& file, juce::String& error,
                            const juce::String& trackId,
                            double fromSeconds, double toSeconds, WavExportOptions options,
                            const std::atomic<bool>* cancel)
{
    if (asyncBuildPending.load(std::memory_order_acquire))
    {
        error = "Project audio rebuild is still in progress";
        return false;
    }
    const DelegateReadGuard delegated(*this);
    if (delegated.get())
    {
        deviceManager.removeAudioCallback(&sourcePlayer);
        try
        {
            const auto result = delegated.get()->exportWav(file,error,trackId,fromSeconds,toSeconds,options,cancel);
            deviceManager.addAudioCallback(&sourcePlayer);
            return result;
        }
        catch (...)
        {
            deviceManager.addAudioCallback(&sourcePlayer);
            throw;
        }
    }
    error.clear();
    if (!options.isValid())
    {
        error = "Invalid WAV export settings";
        return false;
    }
    if (options.component != renderComponent || componentExportError.isNotEmpty())
    {
        error = componentExportError.isNotEmpty() ? componentExportError
            : "Export component does not match the prepared audio";
        return false;
    }
    const auto failure = activeRenderWarnings();
    if (failure.isNotEmpty())
    {
        error = failure;
        return false;
    }
    {
        const juce::ScopedReadLock guard(renderLock);
        for (const auto& loaded : loadedClips)
        {
            if (trackId.isNotEmpty() && loaded->trackId != trackId.toStdString()) continue;
            if (options.component != WavExportComponent::full
                && (loaded->rendered == nullptr || !loaded->rendered->ready.load(std::memory_order_acquire)))
            {
                // Empty UTAU selection/rest-only clips have no reader or sound.
                if (loaded->reader == nullptr && loaded->rendered == nullptr) continue;
                error = "Separated audio is unavailable; complete voice cannot be substituted";
                return false;
            }
            if (loaded->rendered != nullptr
                && !loaded->rendered->finished.load(std::memory_order_acquire))
            {
                error = "Pre-render is still running";
                return false;
            }
        }
    }

    // Replace an existing export only after its replacement was fully written.
    juce::TemporaryFile temporary(file);
    auto stream = temporary.getFile().createOutputStream();
    if (stream == nullptr || !stream->openedOk())
    {
        error = "Could not create " + file.getFullPathName();
        return false;
    }
    const auto sampleRate = options.sampleRate > 0 ? static_cast<double>(options.sampleRate)
        : juce::jlimit(8'000.0, 192'000.0, outputSampleRate.load());
    juce::WavAudioFormat format;
    auto writer = std::unique_ptr<juce::AudioFormatWriter>(format.createWriterFor(
        stream.get(), sampleRate, static_cast<unsigned int>(options.channels), options.bitDepth, {}, 0));
    if (writer == nullptr)
    {
        error = "Could not create WAV writer";
        return false;
    }
    auto* outputStream = stream.release(); // The writer now owns the stream.

    stop();
    {
        const juce::ScopedWriteLock guard(renderLock);
        exportTrackFilter = trackId.toStdString();
    }
    deviceManager.removeAudioCallback(&sourcePlayer);
    const auto previousPosition = timelineSample.load();
    // The mixer resamples source audio using this rate, not just the WAV header.
    const auto previousSampleRate = outputSampleRate.exchange(sampleRate);
    const auto previousAudition = auditionMode.exchange(false);
    // Playing a selection leaves a stop-here mark behind, and the offline pass
    // runs through the same block callback that honours it: past that moment
    // the transport switched itself off and every remaining block came out
    // empty, so the file was full length with only its opening filled in.
    // An export is not playback and has no business stopping early.
    const auto previousPlayUntil = playUntilSeconds.exchange(0.0);
    offlineRendering.store(true, std::memory_order_release);
    const auto songSeconds = projectDurationSeconds.load();
    double scoreOrigin=0.0;
    if(nativeScorePrerollStartSeconds.load()<0)
    {
        const juce::ScopedReadLock guard(renderLock);
        for(const auto& loaded:loadedClips)
            if(loaded->nativeScoreMaterial&&(trackId.isEmpty()||loaded->trackId==trackId.toStdString()))
                scoreOrigin=std::min(scoreOrigin,loaded->clip.startSeconds);
    }
    // Full/default export keeps explicit native pre-P audio before beat zero.
    // The file gains a preroll; the imported musical score is never shifted.
    const auto requestedFrom=fromSeconds==0.0&&scoreOrigin<0?scoreOrigin:fromSeconds;
    const auto fromClamped = juce::jlimit(scoreOrigin, std::max(0.0, songSeconds), requestedFrom);
    // An explicit end is judged against the caller's own range, not the derived
    // preroll start: the default (0,0) must still export to the end of the song.
    const auto rangeReference=scoreOrigin<0?fromSeconds:fromClamped; // preserve legacy clamped-range semantics
    const auto toClamped = toSeconds > rangeReference
        ? std::min(toSeconds, songSeconds) : songSeconds;
    timelineSample.store(static_cast<juce::int64>(std::llround(fromClamped * sampleRate)));
    masterLimiterGain.store(1.0f, std::memory_order_relaxed);
    playing.store(true);

    constexpr int blockSize = 2048;
    // Always mix in stereo, then average both channels for mono export.
    // Reading only the left channel would lose right-panned instruments.
    juce::AudioBuffer<float> block(2, blockSize);
    const auto totalSamples = static_cast<juce::int64>(std::ceil(
        std::max(0.0, toClamped - fromClamped) * sampleRate));
    auto written = juce::int64(0);
    auto ok = true;
    while (written < totalSamples)
    {
        if (cancel != nullptr && cancel->load(std::memory_order_acquire))
        {
            ok = false;
            error = "WAV export cancelled";
            break;
        }
        const auto count = static_cast<int>(std::min<juce::int64>(blockSize, totalSamples - written));
        block.clear();
        juce::AudioSourceChannelInfo info(&block, 0, count);
        getNextAudioBlock(info);
        if (options.channels == 1)
        {
            block.applyGain(0, 0, count, 0.5f);
            block.addFrom(0, 0, block, 1, 0, count, 0.5f);
        }
        if (!writer->writeFromAudioSampleBuffer(block, 0, count))
        {
            ok = false;
            error = "WAV write failed";
            break;
        }
        written += count;
    }

    ok = writer->flush() && ok;
    outputStream->flush();
    ok = outputStream->getStatus().wasOk() && ok;
    if (!ok && error.isEmpty()) error = "WAV flush failed";
    writer.reset();
    playing.store(false);
    {
        const juce::ScopedWriteLock guard(renderLock);
        exportTrackFilter.clear();
    }
    outputSampleRate.store(previousSampleRate);
    timelineSample.store(previousPosition);
    playUntilSeconds.store(previousPlayUntil);
    auditionMode.store(previousAudition);
    offlineRendering.store(false, std::memory_order_release);
    deviceManager.addAudioCallback(&sourcePlayer);
    if (ok && !temporary.overwriteTargetFileWithTemporary())
    {
        ok = false;
        error = "Could not replace " + file.getFullPathName();
    }
    sendChangeMessage();
    return ok;
}
}
