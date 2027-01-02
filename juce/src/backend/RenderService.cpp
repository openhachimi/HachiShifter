#include "RenderService.h"
#include "AudioFileReader.h"
#include "PsolaRenderer.h"
#include "Mld5SampledJoin.h"
#include "../Mld5OriginalAnalysis.h"
#include "pitch_cache.hpp"
#include "NativeExpression.h"
#include "Mld3Renderer.h"
#include "MldSourceAssemblyTrial.h"
#include "NsfHifiganRenderer.h"
#include "WcsNativeRenderer.h"
#include "WorldRenderer.h"
#include "DiffSingerRenderer.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <signalsmith-stretch.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <limits>
#include <new>
#include <numeric>
#include <optional>
#include <mutex>
#include <utility>

namespace hachi::backend
{
bool canPreserveNativeSource(const Mld5FileRenderRequest& request,
                             double sampleRate, int sourceSamples, int targetSamples)
{
    if (!(sampleRate > 0.0) || !request.preserveUneditedSource
        || (request.exportComponent != WavExportComponent::full && request.pitchBackend != PitchRenderBackend::psola)
        || request.normalizeVolume)
        return false;
    const auto neutral = [](const auto& values, float expected)
    {
        return std::all_of(values.begin(), values.end(), [&](float value)
        { return std::isfinite(value) && std::abs(value - expected) <= 1.0e-4f; });
    };
    if(isWcsBackend(request.pitchBackend)&&(!request.wcsSpans.empty()||isWcsNeural(request.pitchBackend)||!request.wcsTone.empty()||request.pitchBackend==PitchRenderBackend::wcsPK||request.sourceAssembly))return false;
    if ((request.pitchBackend == PitchRenderBackend::world || request.pitchBackend == PitchRenderBackend::nsfHifigan || isWcsBackend(request.pitchBackend))
        && request.referencePitchHz != 440.0
        && std::any_of(request.targetMidi.begin(), request.targetMidi.end(), [](float midi) { return midi > 0.f; })) return false;
    const auto pitchUnchanged = request.sourceMidi.size() == request.targetMidi.size()
        && std::equal(request.sourceMidi.begin(), request.sourceMidi.end(), request.targetMidi.begin(),
            [](float sourcePitch, float targetPitch)
            { return std::isfinite(sourcePitch) && std::isfinite(targetPitch)
                && std::abs(sourcePitch - targetPitch) <= 1.0e-4f; });
    // Independently rounded source offset and duration can differ by one
    // sample at EOF after a free crop. That is not a time-stretch edit.
    const auto timeUnchanged = std::abs(sourceSamples - targetSamples) <= 1
        && std::abs(request.sourceDurationSeconds - request.targetDurationSeconds) <= .5 / sampleRate
        && std::all_of(request.timeMap.begin(), request.timeMap.end(), [&](const auto& point)
            { return std::isfinite(point.sourceSeconds) && std::isfinite(point.targetSeconds)
                && std::abs(point.sourceSeconds - point.targetSeconds) <= .5 / sampleRate; });
    if (request.pitchBackend == PitchRenderBackend::speech) return timeUnchanged;
    return timeUnchanged && pitchUnchanged && neutral(request.formantSemitones, 0)
        && neutral(request.tension, 0) && neutral(request.robustPitchCurve, 0);
}

namespace
{
std::timed_mutex llsmRenderMutex;

std::optional<std::pair<float, float>> pitchAt(const std::vector<float>& sourceMidi,
                                                const std::vector<float>& targetMidi,
                                                double position)
{
    if (sourceMidi.empty() || targetMidi.empty() || !std::isfinite(position) || position < 0.0)
        return std::nullopt;
    const auto left = static_cast<std::size_t>(std::floor(position));
    if (left >= sourceMidi.size() || left >= targetMidi.size()) return std::nullopt;
    const auto right = std::min({ left + 1, sourceMidi.size() - 1, targetMidi.size() - 1 });
    const auto amount = static_cast<float>(position - static_cast<double>(left));
    const auto source = sourceMidi[left] + (sourceMidi[right] - sourceMidi[left]) * amount;
    const auto target = targetMidi[left] + (targetMidi[right] - targetMidi[left]) * amount;
    if (!(std::isfinite(source) && std::isfinite(target) && source > 0.0f && target > 0.0f))
        return std::nullopt;
    return std::pair { source, target };
}

float valueAt(const std::vector<float>& curve, double position, float fallback)
{
    if (curve.empty() || !std::isfinite(position) || position < 0.0) return fallback;
    const auto left = static_cast<std::size_t>(std::floor(position));
    if (left >= curve.size()) return fallback;
    const auto right = std::min(left + 1, curve.size() - 1);
    const auto amount = static_cast<float>(position - static_cast<double>(left));
    const auto a = curve[left];
    const auto b = curve[right];
    return std::isfinite(a) && std::isfinite(b) ? a + (b - a) * amount : fallback;
}

float median(std::vector<float>& values)
{
    if (values.empty()) return 0.0f;
    const auto middle = values.begin() + static_cast<std::ptrdiff_t>(values.size() / 2);
    std::nth_element(values.begin(), middle, values.end());
    auto result = *middle;
    if ((values.size() & 1u) == 0u)
    {
        const auto lower = std::max_element(values.begin(), middle);
        result = (result + *lower) * 0.5f;
    }
    return result;
}

double activeRms(const juce::AudioBuffer<float>& audio)
{
    auto peak = 0.0f;
    for (int channel = 0; channel < audio.getNumChannels(); ++channel)
        for (int sample = 0; sample < audio.getNumSamples(); ++sample)
            peak = std::max(peak, std::abs(audio.getSample(channel, sample)));
    if (peak <= 1.0e-7f) return 0.0;
    const auto gate = std::max(1.0e-5f, peak * 0.01f);
    auto power = 0.0;
    auto count = std::size_t{};
    for (int channel = 0; channel < audio.getNumChannels(); ++channel)
        for (int sample = 0; sample < audio.getNumSamples(); ++sample)
        {
            const auto value = audio.getSample(channel, sample);
            if (!std::isfinite(value) || std::abs(value) < gate) continue;
            power += static_cast<double>(value) * value;
            ++count;
        }
    return count > 0 ? std::sqrt(power / static_cast<double>(count)) : 0.0;
}

void matchActiveRms(juce::AudioBuffer<float>& rendered,
                    const juce::AudioBuffer<float>& source,
                    juce::AudioBuffer<float>* noise = nullptr)
{
    const auto sourceRms = activeRms(source);
    const auto renderedRms = activeRms(rendered);
    if (!(sourceRms > 1.0e-8 && renderedRms > 1.0e-8)) return;
    auto gain = static_cast<float>(std::clamp(sourceRms / renderedRms, 0.25, 4.0));
    auto peak = 0.0f;
    for (int channel = 0; channel < rendered.getNumChannels(); ++channel)
        for (int sample = 0; sample < rendered.getNumSamples(); ++sample)
            peak = std::max(peak, std::abs(rendered.getSample(channel, sample)));
    if (peak * gain > 0.98f) gain = 0.98f / peak;
    rendered.applyGain(gain);
    if (noise != nullptr) noise->applyGain(gain);
}

void raiseActiveRmsFloor(juce::AudioBuffer<float>& rendered,
                         const juce::AudioBuffer<float>& source)
{
    const auto sourceRms = activeRms(source);
    const auto renderedRms = activeRms(rendered);
    if (!(sourceRms > 1.0e-8 && renderedRms > 1.0e-8) || renderedRms >= sourceRms) return;
    auto gain = static_cast<float>(std::clamp(sourceRms / renderedRms, 1.0, 4.0));
    auto peak = 0.0f;
    for (int channel = 0; channel < rendered.getNumChannels(); ++channel)
        for (int sample = 0; sample < rendered.getNumSamples(); ++sample)
            peak = std::max(peak, std::abs(rendered.getSample(channel, sample)));
    if (peak * gain > 0.98f) gain = 0.98f / peak;
    if (gain > 1.0f) rendered.applyGain(gain);
}

// Reconstructed Robust Pitch Curve stage.  The binary handler changes a flag
// on the detection audio source (boolean at source+0x1ac), before note edits
// are rendered.  Robustify source F0, then reapply the original target-source
// edit exactly.  Filtering the edit delta instead would leave an octave error
// present in both curves untouched and would alter saved tuning decisions.
void applyRobustPitchCurve(std::vector<float>& sourceMidi,
                           std::vector<float>& targetMidi,
                           const std::vector<float>& enabled)
{
    const auto count = std::min({ sourceMidi.size(), targetMidi.size(), enabled.size() });
    if (count < 3) return;
    std::vector<float> originalDelta(count, 0.0f);
    std::vector<float> filteredSource(sourceMidi.begin(), sourceMidi.begin()
                                      + static_cast<std::ptrdiff_t>(count));
    for (std::size_t index = 0; index < count; ++index)
        if (sourceMidi[index] > 0.0f && targetMidi[index] > 0.0f)
            originalDelta[index] = targetMidi[index] - sourceMidi[index];

    const auto sameRegion = [&](std::size_t left, std::size_t right)
    {
        return enabled[left] >= 0.5f && enabled[right] >= 0.5f
            && std::abs(enabled[left] - enabled[right]) < 0.25f
            && sourceMidi[left] > 0.0f && sourceMidi[right] > 0.0f
            && targetMidi[left] > 0.0f && targetMidi[right] > 0.0f;
    };

    constexpr std::ptrdiff_t radius = 4; // 45 ms at the native 5 ms frame grid
    for (std::size_t index = 0; index < count; ++index)
    {
        if (enabled[index] < 0.5f || sourceMidi[index] <= 0.0f || targetMidi[index] <= 0.0f)
            continue;
        std::vector<float> neighbours;
        const auto first = std::max<std::ptrdiff_t>(0,
            static_cast<std::ptrdiff_t>(index) - radius);
        const auto last = std::min<std::ptrdiff_t>(static_cast<std::ptrdiff_t>(count) - 1,
            static_cast<std::ptrdiff_t>(index) + radius);
        for (auto cursor = first; cursor <= last; ++cursor)
            if (sameRegion(index, static_cast<std::size_t>(cursor)))
                neighbours.push_back(sourceMidi[static_cast<std::size_t>(cursor)]);
        if (neighbours.size() < 3) continue;
        auto centreValues = neighbours;
        const auto centre = median(centreValues);
        for (auto& value : neighbours) value = std::abs(value - centre);
        const auto deviation = median(neighbours);
        const auto residual = sourceMidi[index] - centre;
        // Harmonic tracking mistakes usually land near an integer octave.
        // Fold only a convincing octave candidate; preserve ordinary vibrato,
        // bends and portamento instead of median-filtering the entire note.
        const auto octave = std::round(residual / 12.0f);
        const auto folded = residual - octave * 12.0f;
        if (std::abs(octave) >= 1.0f && std::abs(folded) <= std::max(0.45f, deviation * 4.0f))
            filteredSource[index] = centre + folded;
        else
        {
            const auto limit = std::max(1.35f, deviation * 6.0f);
            if (std::abs(residual) > limit)
                filteredSource[index] = centre + juce::jlimit(-limit, limit, residual);
        }
    }

    // Repair a non-harmonic one-frame spike only when both neighbours agree.
    // A global slope limit would also reshape legitimate glissando/vibrato.
    for (std::size_t index = 1; index + 1 < count; ++index)
        if (sameRegion(index, index - 1) && sameRegion(index, index + 1)
            && std::abs(filteredSource[index - 1] - filteredSource[index + 1]) < 0.7f)
        {
            const auto expected = (filteredSource[index - 1] + filteredSource[index + 1]) * 0.5f;
            if (std::abs(filteredSource[index] - expected) > 1.35f)
                filteredSource[index] = expected;
        }
    for (std::size_t index = 0; index < count; ++index)
        if (enabled[index] >= 0.5f && sourceMidi[index] > 0.0f && targetMidi[index] > 0.0f)
        {
            sourceMidi[index] = filteredSource[index];
            targetMidi[index] = filteredSource[index] + originalDelta[index];
        }
}

void applyExpressionAndTension(juce::AudioBuffer<float>& audio, double sampleRate,
                               double framePeriodMs,
                               const std::vector<float>& targetMidi,
                               const std::vector<float>& noteGain,
                               const std::vector<float>& tension,
                               const std::vector<float>& breath,
                               juce::AudioBuffer<float>* noise = nullptr)
{
    applyNativeExpression(audio, sampleRate, framePeriodMs, targetMidi,
                          noteGain, tension, breath, noise);
}

juce::AudioBuffer<float> renderFormantPreserved(const juce::AudioBuffer<float>& source,
                                                 int targetSamples,
                                                 double sampleRate,
                                                 double framePeriodMs,
                                                 const std::vector<float>& sourceMidi,
                                                 const std::vector<float>& targetMidi,
                                                 const std::vector<float>& formantSemitones,
                                                 const std::vector<float>& noteGain,
                                                 const std::vector<float>& tension,
                                                 const std::vector<float>& breath,
                                                 const std::vector<TimeMapPoint>& timeMap,
                                                 PitchRenderBackend pitchBackend,
                                                 int stretchAlgorithm,
                                                 double referencePitchHz)
{
    const auto sourceSamples = source.getNumSamples();
    const auto channels = source.getNumChannels();
    if (sourceSamples <= 0 || channels <= 0 || targetSamples <= 0 || sampleRate <= 0.0) return {};

    auto hasPitchEdit = false;
    const auto curveSize = std::min(sourceMidi.size(), targetMidi.size());
    for (std::size_t index = 0; index < curveSize; ++index)
        if (sourceMidi[index] > 0.0f && targetMidi[index] > 0.0f
            && std::abs(targetMidi[index] - sourceMidi[index]) > 1.0e-4f)
        {
            hasPitchEdit = true;
            break;
        }
    auto hasTimeWarp = sourceSamples != targetSamples;
    for (const auto& point : timeMap)
        if (targetSamples > 0 && sourceSamples > 0
            && std::abs(point.sourceSeconds * sampleRate / sourceSamples
                        - point.targetSeconds * sampleRate / targetSamples) > 1.0e-6)
        {
            hasTimeWarp = true;
            break;
        }
    auto hasFormantEdit = false;
    auto hasLevelEdit = false;
    for (const auto value : formantSemitones)
        hasFormantEdit = hasFormantEdit || std::abs(value) > 1.0e-4f;
    for (const auto value : noteGain)
        hasLevelEdit = hasLevelEdit || std::abs(value - 1.0f) > 1.0e-4f;
    for (const auto value : tension)
        hasLevelEdit = hasLevelEdit || std::abs(value) > 1.0e-4f;
    for (const auto value : breath)
        hasLevelEdit = hasLevelEdit || value > 1.0e-4f;
    if (!hasTimeWarp && !hasPitchEdit && !hasFormantEdit && !hasLevelEdit) return source;

    // Gain and breath are amplitude/spectral expression controls.  Sending an
    // otherwise untouched note through an identity phase vocoder created the
    // audible doubled/echoed voice reported on the native rewrite.  Keep that
    // path sample-exact and apply expression below without a phase transform.
    const auto needsSpectralRender = hasTimeWarp || hasPitchEdit || hasFormantEdit;
    juce::AudioBuffer<float> result;
    if (!needsSpectralRender)
    {
        result = source;
        applyExpressionAndTension(result, sampleRate, framePeriodMs, targetMidi,
                                  noteGain, tension, breath);
        return result;
    }

    // Signalsmith's phase-coherent stretcher is used as the native model-free
    // component stage.  Formant compensation is explicitly enabled: pitch and
    // duration move independently while the vocal-tract envelope remains at
    // the source frequencies.  A fixed seed makes cache renders repeatable.
    signalsmith::stretch::SignalsmithStretch<float> stretch(0x48414348L);
    // Keep both mld5 and the model-free nsf-hifigan fallback on the same proven
    // single-pass, low-latency phase clock.  The former presetDefault route had
    // a much longer analysis window and audibly pre/post-rang short vocal
    // elements, which was perceived as an echo.  mld5-specific treatment is
    // deliberately applied only once after this common render below.
    const auto stableVocalClock = pitchBackend == PitchRenderBackend::mld5
        || pitchBackend == PitchRenderBackend::speech
        || pitchBackend == PitchRenderBackend::nsfHifigan;
    // The stretch selector changes the actual analysis clock, not only the
    // process-call chunk size.  This makes project/MPD algorithm overrides
    // audible and keeps each model-free route deterministic.
    if (stretchAlgorithm == 1) // variable Mel-hop: dense target-time updates
        stretch.configure(channels,
            std::max(512, static_cast<int>(std::llround(sampleRate * 0.046))),
            std::max(64, static_cast<int>(std::llround(sampleRate * 0.005))), false);
    else if (stretchAlgorithm == 2) // loop: long periodic window for stable vowels
        stretch.configure(channels,
            std::max(1'024, static_cast<int>(std::llround(sampleRate * 0.140))),
            std::max(128, static_cast<int>(std::llround(sampleRate * 0.020))), false);
    else if (stretchAlgorithm == 3) // SoundTouch-style shorter sequence/overlap clock
        stretch.configure(channels,
            std::max(512, static_cast<int>(std::llround(sampleRate * 0.055))),
            std::max(96, static_cast<int>(std::llround(sampleRate * 0.012))), false);
    else if (stableVocalClock)
        stretch.presetCheaper(channels, static_cast<float>(sampleRate), false);
    else
        stretch.presetDefault(channels, static_cast<float>(sampleRate), false);
    const auto initialFormant = valueAt(formantSemitones, 0.0, 0.0f);
    stretch.setFormantSemitones(initialFormant, true);
    stretch.setFormantBase(200.0f / static_cast<float>(sampleRate));

    const auto inputLatency = stretch.inputLatency();
    const auto outputLatency = stretch.outputLatency();
    struct StretchChunk { int sourceStart; int sourceFrames; int targetStart; int targetFrames; };
    std::vector<StretchChunk> chunks;
    auto previousSource = 0;
    auto previousTarget = 0;
    for (std::size_t index = 1; index < timeMap.size(); ++index)
    {
        const auto nextSource = juce::jlimit(previousSource, sourceSamples,
            static_cast<int>(std::llround(timeMap[index].sourceSeconds * sampleRate)));
        const auto nextTarget = juce::jlimit(previousTarget, targetSamples,
            static_cast<int>(std::llround(timeMap[index].targetSeconds * sampleRate)));
        if (nextSource > previousSource && nextTarget > previousTarget)
            chunks.push_back({ previousSource, nextSource - previousSource,
                               previousTarget, nextTarget - previousTarget });
        previousSource = nextSource;
        previousTarget = nextTarget;
    }
    if (previousSource < sourceSamples && previousTarget < targetSamples)
        chunks.push_back({ previousSource, sourceSamples - previousSource,
                           previousTarget, targetSamples - previousTarget });
    if (chunks.empty())
        chunks.push_back({ 0, sourceSamples, 0, targetSamples });
    else
    {
        auto& last = chunks.back();
        last.sourceFrames += sourceSamples - (last.sourceStart + last.sourceFrames);
        last.targetFrames += targetSamples - (last.targetStart + last.targetFrames);
    }
    std::vector<std::vector<float>> paddedInput(static_cast<std::size_t>(channels));
    std::vector<std::vector<float>> allOutput(static_cast<std::size_t>(channels));
    for (int channel = 0; channel < channels; ++channel)
    {
        auto& input = paddedInput[static_cast<std::size_t>(channel)];
        input.resize(static_cast<std::size_t>(sourceSamples + inputLatency), 0.0f);
        std::copy_n(source.getReadPointer(channel), sourceSamples, input.begin());
        allOutput[static_cast<std::size_t>(channel)].reserve(
            static_cast<std::size_t>(targetSamples + outputLatency));
    }

    // Signalsmith reads inputLatency samples ahead of its processing clock.
    // Seed that look-ahead once, then process a stream shifted by exactly that
    // amount and discard only outputLatency.  Including both latencies in the
    // stretch ratio (the previous implementation) made short notes approach
    // 1x and displaced attacks/F0 relative to the requested duration.
    if (const auto initialPitch = pitchAt(sourceMidi, targetMidi, 0.0))
    {
        const auto semitones = juce::jlimit(-24.0f, 24.0f,
            initialPitch->second - initialPitch->first);
        stretch.setTransposeSemitones(semitones, 8'000.0f / static_cast<float>(sampleRate));
        const auto sourceHz = referencePitchHz * std::pow(2.0f, (initialPitch->first - 69.0f) / 12.0f);
        stretch.setFormantBase(juce::jlimit(45.0, 1'200.0, sourceHz)
                               / static_cast<float>(sampleRate));
    }
    // Prime Signalsmith once with the analysis look-ahead, then advance the
    // input stream by exactly that amount.  This mirrors the proven JS/Rust
    // wrapper.  Feeding sample zero again after priming creates two phase
    // histories for the same vowel (heard as a short echo), while cropping an
    // additional input-latency interval moves the waveform away from its F0.
    if (inputLatency > 0)
    {
        std::vector<const float*> seekPointers(static_cast<std::size_t>(channels));
        for (int channel = 0; channel < channels; ++channel)
            seekPointers[static_cast<std::size_t>(channel)] =
                paddedInput[static_cast<std::size_t>(channel)].data();
        const auto& firstChunk = chunks.front();
        const auto playbackRate = static_cast<double>(firstChunk.sourceFrames)
            / std::max(1, firstChunk.targetFrames);
        stretch.seek(seekPointers.data(), inputLatency, playbackRate);
    }
    // These are separate render clocks, rather than four UI aliases for the
    // same block scheduler.  Variable-mel follows edits more densely; the loop
    // path favours stable repeated vowels; SoundTouch-style operation updates
    // in longer grains.  Melodyne Hybrid stays at the proven vocal setting.
    const auto blockSize = stretchAlgorithm == 1 ? 64
        : stretchAlgorithm == 2 ? 256
        : stretchAlgorithm == 3 ? 512 : 128;
    auto outputProduced = 0;
    const auto framePeriod = std::max(0.1, framePeriodMs);
    for (const auto& chunk : chunks)
    {
      auto chunkInput = 0;
      auto chunkOutput = 0;
      while (chunkInput < chunk.sourceFrames && chunkOutput < chunk.targetFrames)
      {
        const auto blockInput = std::min(blockSize, chunk.sourceFrames - chunkInput);
        const auto expectedNextOutput = static_cast<int>(std::llround(
            static_cast<double>(chunkInput + blockInput) * chunk.targetFrames / chunk.sourceFrames));
        const auto blockOutput = std::min(chunk.targetFrames - chunkOutput,
            std::max(1, expectedNextOutput - chunkOutput));
        const auto audibleCentre = juce::jlimit(0.0, static_cast<double>(targetSamples),
            static_cast<double>(outputProduced + blockOutput / 2 - outputLatency));
        const auto curvePosition = audibleCentre / sampleRate * 1000.0 / framePeriod;
        const auto pitch = pitchAt(sourceMidi, targetMidi, curvePosition);
        if (pitch)
        {
            const auto semitones = juce::jlimit(-24.0f, 24.0f, pitch->second - pitch->first);
            stretch.setTransposeSemitones(semitones, 8'000.0f / static_cast<float>(sampleRate));
            const auto sourceHz = referencePitchHz * std::pow(2.0f, (pitch->first - 69.0f) / 12.0f);
            stretch.setFormantBase(juce::jlimit(45.0, 1'200.0, sourceHz)
                                   / static_cast<float>(sampleRate));
        }
        else
        {
            // Unvoiced, breath and sibilant regions keep their original spectrum.
            stretch.setTransposeSemitones(0.0f);
        }
        const auto formant = valueAt(formantSemitones, curvePosition, 0.0f);
        stretch.setFormantSemitones(formant, true);

        std::vector<const float*> inputPointers(static_cast<std::size_t>(channels));
        std::vector<std::vector<float>> blockBuffers(static_cast<std::size_t>(channels));
        std::vector<float*> outputPointers(static_cast<std::size_t>(channels));
        for (int channel = 0; channel < channels; ++channel)
        {
            inputPointers[static_cast<std::size_t>(channel)] =
                paddedInput[static_cast<std::size_t>(channel)].data()
                    + inputLatency + chunk.sourceStart + chunkInput;
            auto& block = blockBuffers[static_cast<std::size_t>(channel)];
            block.resize(static_cast<std::size_t>(blockOutput), 0.0f);
            outputPointers[static_cast<std::size_t>(channel)] = block.data();
        }
        stretch.process(inputPointers.data(), blockInput, outputPointers.data(), blockOutput);
        for (int channel = 0; channel < channels; ++channel)
        {
            auto& output = allOutput[static_cast<std::size_t>(channel)];
            const auto& block = blockBuffers[static_cast<std::size_t>(channel)];
            output.insert(output.end(), block.begin(), block.end());
        }
        chunkInput += blockInput;
        chunkOutput += blockOutput;
        outputProduced += blockOutput;
      }
    }

    if (outputLatency > 0)
    {
        std::vector<std::vector<float>> flushBuffers(static_cast<std::size_t>(channels));
        std::vector<float*> flushPointers(static_cast<std::size_t>(channels));
        for (int channel = 0; channel < channels; ++channel)
        {
            flushBuffers[static_cast<std::size_t>(channel)].resize(
                static_cast<std::size_t>(outputLatency), 0.0f);
            flushPointers[static_cast<std::size_t>(channel)] =
                flushBuffers[static_cast<std::size_t>(channel)].data();
        }
        stretch.flush(flushPointers.data(), outputLatency);
        for (int channel = 0; channel < channels; ++channel)
        {
            auto& output = allOutput[static_cast<std::size_t>(channel)];
            const auto& flush = flushBuffers[static_cast<std::size_t>(channel)];
            output.insert(output.end(), flush.begin(), flush.end());
        }
    }

    if (needsSpectralRender)
    {
        result.setSize(channels, targetSamples);
        result.clear();
        for (int channel = 0; channel < channels; ++channel)
        {
            auto* destination = result.getWritePointer(channel);
            const auto& output = allOutput[static_cast<std::size_t>(channel)];
            for (int sample = 0; sample < targetSamples; ++sample)
            {
                const auto sourceIndex = static_cast<std::size_t>(outputLatency + sample);
                destination[sample] = sourceIndex < output.size() && std::isfinite(output[sourceIndex])
                    ? output[sourceIndex] : 0.0f;
            }
        }
    }

    // The component stage is energy preserving.  Bound the correction so a
    // quiet consonant or a clipped source does not create a gain jump.
    double sourcePower = 0.0;
    double outputPower = 0.0;
    for (int channel = 0; channel < channels; ++channel)
    {
        for (int sample = 0; sample < sourceSamples; ++sample)
        {
            const auto value = source.getSample(channel, sample);
            sourcePower += static_cast<double>(value) * value;
        }
        for (int sample = 0; sample < targetSamples; ++sample)
        {
            const auto value = result.getSample(channel, sample);
            outputPower += static_cast<double>(value) * value;
        }
    }
    const auto sourceRms = std::sqrt(sourcePower / std::max(1, channels * sourceSamples));
    const auto outputRms = std::sqrt(outputPower / std::max(1, channels * targetSamples));
    if (needsSpectralRender && sourceRms > 1.0e-7 && outputRms > 1.0e-7)
        result.applyGain(static_cast<float>(juce::jlimit(0.55, 1.8, sourceRms / outputRms)));

    applyExpressionAndTension(result, sampleRate, framePeriodMs, targetMidi,
                              noteGain, tension, breath);

    // Component clips are cut at analysis element boundaries, which are not
    // guaranteed zero crossings.  Melodyne applies a compact amplitude/phase
    // hand-off there even when no user fade is visible.  Keep this de-click
    // shorter than a consonant so it removes the impulse without smearing it.
    const auto edgeSamples = std::min(targetSamples / 2,
        std::max(1, static_cast<int>(std::llround(sampleRate * 0.0025))));
    for (int channel = 0; channel < channels; ++channel)
    {
        auto* samples = result.getWritePointer(channel);
        for (int index = 0; index < edgeSamples; ++index)
        {
            const auto phase = static_cast<float>(index + 1)
                / static_cast<float>(edgeSamples + 1);
            const auto gain = std::sin(juce::MathConstants<float>::halfPi * phase);
            samples[index] *= gain;
            samples[targetSamples - 1 - index] *= gain;
        }
    }
    return result;
}
}

class RenderService::RenderJob final : public juce::ThreadPoolJob
{
public:
    RenderJob(Mld5RenderRequest requestToUse, Completion completionToUse)
        : ThreadPoolJob("mld5-render"), request(std::move(requestToUse)), completion(std::move(completionToUse))
    {
        if (request.input != nullptr)
        {
            ownedInput = *request.input;
            request.input = &ownedInput;
        }
    }

    JobStatus runJob() override
    {
        if (shouldExit()) return jobHasFinished;
        auto output = renderer.render(request);
        if (shouldExit()) return jobHasFinished;
        juce::MessageManager::callAsync([callback = std::move(completion), result = std::move(output)]() mutable
        {
            if (callback) callback(std::move(result));
        });
        return jobHasFinished;
    }

private:
    juce::AudioBuffer<float> ownedInput;
    Mld5RenderRequest request;
    Completion completion;
    Mld5Renderer renderer;
};

class RenderService::VerifiedElementJob final : public juce::ThreadPoolJob
{
public:
    VerifiedElementJob(Mld5VerifiedElementRender r,FileCompletion done)
        : ThreadPoolJob("mld5-verified-element"), request(std::move(r)), completion(std::move(done)) {}

    JobStatus runJob() override
    {
        if(!shouldExit())
        {
            auto result=render();
            if(!shouldExit()&&completion)completion(std::move(result));
        }
        return jobHasFinished;
    }

private:
    RenderedAudio render() const
    {
        RenderedAudio result;
        result.backend="mld5-reference-sampled-element-v1";
        const auto fail=[&](juce::String reason){result.warning=std::move(reason);return std::move(result);};
        const auto& a=request.analysis;
        if(!request.zeroOriginsVerified||!a||!validMld5OriginalAnalysis(*a)
            ||a->sourceItemStartSample!=0||a->resolvedMediaSha256.isEmpty()
            ||a->periods.rawStart.value_or(0.)!=0.||a->amplitudeEnvelope.rawStart.value_or(0.)!=0.
            ||a->periods.resolution!=a->amplitudeEnvelope.resolution
            ||!request.sourceCentreCents||!request.elementCentreCents
            ||a->sourceItemSampleCount>100000000||a->sourceSampleRate<8000.||a->sourceSampleRate>384000.)
            return fail("Missing or incompatible verified MLD5 element inputs");

        // Pin the exact hashed bytes through decode instead of validating a
        // path and then reopening it. Bounded, offline only, on the render job.
        constexpr juce::int64 byteLimit=256*1024*1024;
        auto stream=request.sourceFile.createInputStream();
        if(!stream||!stream->openedOk())return fail("Cannot open verified MLD5 source");
        const auto bytes=stream->getTotalLength();
        if(bytes<=0||bytes>byteLimit)return fail("Verified MLD5 source exceeds byte budget or is empty");
        juce::MemoryBlock immutable(std::size_t(bytes),false);
        if(stream->read(immutable.getData(),int(bytes))!=bytes || juce::SHA256(immutable).toHexString()!=a->resolvedMediaSha256)
            return fail("Verified MLD5 source hash does not match imported evidence");
        juce::AudioFormatManager formats;formats.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(
            std::make_unique<juce::MemoryInputStream>(immutable,false)));
        if(!reader||reader->sampleRate!=a->sourceSampleRate||reader->numChannels!=1||reader->lengthInSamples!=a->sourceItemSampleCount)
            return fail("Verified MLD5 source does not match the full mono source item");
        const auto count=int(reader->lengthInSamples);
        juce::AudioBuffer<float> pcm(1,count);
        if(!reader->read(&pcm,0,count,0,true,false))return fail("Cannot decode verified MLD5 principal PCM");

        melodyne_re::PitchCacheParameters params;
        params.source_sample_rate=a->sourceSampleRate;params.control_resolution=a->periods.resolution;
        params.source_duration=count/a->sourceSampleRate;
        params.source_pitch_center=*request.sourceCentreCents;params.element_pitch_center=*request.elementCentreCents;
        params.modulation_factor=request.modulation;params.drift_factor=request.drift;
        const auto cache=melodyne_re::build_pitch_cache_reference_unjoined(a->periods.values,a->amplitudeEnvelope.values,params);
        if(!cache.ok)return fail("Cannot derive verified MLD5 cache: "+juce::String(cache.error));
        result.sampleRate=a->sourceSampleRate;
        const auto sibilant=request.outputAlignedSibilant
            ? std::span<const float>(*request.outputAlignedSibilant) : std::span<const float>{};
        result.buffer=Mld5Renderer{}.renderSampledElement({&pcm,result.sampleRate,a->periods.values,cache.playback_ratio,
            a->periods.resolution,cache.resolution,request.rateControl,sibilant,request.overallGain},&result.warning);
        return result;
    }

    Mld5VerifiedElementRender request;
    FileCompletion completion;
};

class RenderService::SampledJoinJob final : public juce::ThreadPoolJob
{
public:
    SampledJoinJob(std::shared_ptr<const juce::AudioBuffer<float>> audio,Mld5SampledJoinPlan joined,
                   Mld5SampledJoinMix settings,FileCompletion done)
        : ThreadPoolJob("mld5-sampled-join"), principal(std::move(audio)), plan(std::move(joined)),
          mix(std::move(settings)), completion(std::move(done)) {}

    JobStatus runJob() override
    {
        if(shouldExit())return jobHasFinished;
        RenderedAudio output;
        output.backend="mld5-reference-sampled-join-v1";
        if(!plan)output.warning=plan.error;
        else if(!principal||principal->getNumChannels()!=1||principal->getNumSamples()!=plan.outputSamples)
            output.warning="Joined MLD5 request requires its complete mono source";
        else
        {
            Mld5SampledElementRequest request;
            request.principal=principal.get();request.sampleRate=plan.sampleRate;
            request.periods=plan.periods;request.playbackRatios=plan.playbackRatios;
            request.periodResolution=plan.periodResolution;request.ratioResolution=plan.ratioResolution;
            request.timeMap=plan.timeMap;request.formantSemitones=plan.formantSemitones;
            request.terminalAndQueueEmpty=mix.terminalAndQueueEmpty;
            request.outputAlignedSibilant=mix.outputAlignedSibilant
                ? std::span<const float>(*mix.outputAlignedSibilant) : std::span<const float>{};
            request.overallGain=mix.overallGain;
            output.sampleRate=plan.sampleRate;
            output.buffer=Mld5Renderer{}.renderSampledElement(request,&output.warning);
        }
        if(!shouldExit()&&completion)completion(std::move(output));
        return jobHasFinished;
    }

private:
    std::shared_ptr<const juce::AudioBuffer<float>> principal;
    Mld5SampledJoinPlan plan;
    Mld5SampledJoinMix mix;
    FileCompletion completion;
};

class RenderService::FileRenderJob final : public juce::ThreadPoolJob
{
public:
    FileRenderJob(Mld5FileRenderRequest requestToUse, FileCompletion completionToUse)
        : ThreadPoolJob("mld5-file-render"), request(std::move(requestToUse)),
          completion(std::move(completionToUse))
    {
    }

    JobStatus runJob() override
    {
        if (shouldExit()) return jobHasFinished;
        juce::AudioFormatManager formats;
        const auto separate = request.exportComponent != WavExportComponent::full;
        const bool psola = request.pitchBackend == PitchRenderBackend::psola;
        const bool speech = request.pitchBackend == PitchRenderBackend::speech;
        if (separate && !psola && request.pitchBackend != PitchRenderBackend::world
            && !wcsHasComponents(request.pitchBackend))
        {
            RenderedAudio failure;
            failure.warning = "Selected backend cannot export voice components";
            if (completion) completion(std::move(failure));
            return jobHasFinished;
        }
        // Preserve the local MLD5 renderer for existing projects. This is an
        // independent experimental renderer, never the official Melodyne provider.
        if (request.pitchBackend == PitchRenderBackend::vslib)
        {
            RenderedAudio failure;
            failure.warning = "Selected backend is disabled or has no native implementation";
            if (completion) completion(std::move(failure));
            return jobHasFinished;
        }
        if (request.sourceAssembly && (request.sourceAssembly->empty()
            || (!isWcsBackend(request.pitchBackend)&&request.pitchBackend != PitchRenderBackend::nsfHifigan && request.pitchBackend != PitchRenderBackend::world
                 && !((request.pitchBackend==PitchRenderBackend::mld3||request.pitchBackend==PitchRenderBackend::mld3Smooth||request.pitchBackend==PitchRenderBackend::mld5)
                      &&request.sourceBuffer&&request.mld5SpliceBeforePitch))
            || (separate&&!wcsHasComponents(request.pitchBackend)) || request.stretchAlgorithm == 5 || request.stretchAlgorithm == 6))
        {
            RenderedAudio failure;
            failure.warning = "Virtual source assembly is unsupported for this backend or export component";
            if (completion) completion(std::move(failure));
            return jobHasFinished;
        }
        if(request.sourceAssembly&&request.mld5SpliceBeforePitch)
        {
            if(!prepareMldSourceAssemblyTrial(*request.sourceAssembly,request,[this]{return shouldExit();}))
            {
                RenderedAudio failure;failure.warning="Could not prepare native splice-first audio";
                if(!shouldExit()&&completion)completion(std::move(failure));return jobHasFinished;
            }
            if(shouldExit())return jobHasFinished;
        }
        formats.registerBasicFormats();
        // Keep file crops on the same sample clock as analysis and thumbnails.
        // Seeking an independent compressed decoder can return another syllable.
        auto reader = request.sourceBuffer ? std::unique_ptr<juce::AudioFormatReader>{}
                                           : openProjectReader(formats, request.sourceFile);
        const auto sourceRate = request.sourceBuffer ? request.sourceRate : reader ? reader->sampleRate : 0.0;
        const auto sourceLength = request.sourceBuffer
            ? static_cast<juce::int64>(request.sourceBuffer->getNumSamples()) : reader ? reader->lengthInSamples : 0;
        const auto sourceChannels = request.sourceBuffer ? request.sourceBuffer->getNumChannels()
            : reader ? static_cast<int>(reader->numChannels) : 0;
        if (!std::isfinite(sourceRate) || sourceRate <= 0.0 || sourceLength <= 0 || sourceChannels <= 0)
        {
            RenderedAudio failure;
            if (request.sourceBuffer) failure.warning = "Invalid immutable in-memory native source";
            else failure.warning = "Cannot open native source audio";
            if (completion) completion(std::move(failure));
            return jobHasFinished;
        }
        const auto readSource = [&](juce::AudioBuffer<float>& destination, int count, juce::int64 start)
        {
            if (reader)
                return reader->read(&destination, 0, count, start, true, destination.getNumChannels() > 1);
            destination.clear();
            const auto from = std::max<juce::int64>(0, start);
            const auto offset = static_cast<int>(std::min<juce::int64>(count, from - start));
            const auto copied = static_cast<int>(std::max<juce::int64>(0,
                std::min<juce::int64>(count - offset, sourceLength - from)));
            if (copied <= 0) return true;
            for (int ch = 0; ch < destination.getNumChannels(); ++ch)
                destination.copyFrom(ch, offset, *request.sourceBuffer, std::min(ch, sourceChannels - 1),
                                     static_cast<int>(from), copied);
            return true;
        };
        const auto decodeFailed = [&]
        {
            RenderedAudio failure;
            failure.warning = "Cannot decode native source audio";
            if (!shouldExit() && completion) completion(std::move(failure));
            return jobHasFinished;
        };
        const auto sourceStart = juce::jlimit<juce::int64>(0, sourceLength,
            static_cast<juce::int64>(std::llround(request.sourceOffsetSeconds * sourceRate)));
        const auto requestedSourceSamples = static_cast<juce::int64>(std::llround(
            std::max(0.0, request.sourceDurationSeconds) * sourceRate));
        const auto sourceSamples64 = std::max<juce::int64>(1,
            std::min(requestedSourceSamples, sourceLength - sourceStart));
        const auto sourceSamples = static_cast<int>(std::min<juce::int64>(sourceSamples64,
                                                                          std::numeric_limits<int>::max()));
        const auto channels = juce::jlimit(1, 2, sourceChannels);
        juce::AudioBuffer<float> source(channels, sourceSamples);
        source.clear();
        if (!readSource(source, sourceSamples, sourceStart)) return decodeFailed();
        if (shouldExit()) return jobHasFinished;
        // Read-only context around an owner crop. The emitted range, time map and
        // author controls stay exactly as authored; only the decoder sees the real
        // neighbouring source samples instead of a zero-padded edge. Opt-in only.
        double sourceTimeShift = 0.0;
        if (request.pitchBackend == PitchRenderBackend::mld5 && !request.sourceAssembly)
        {
            const auto contextMs = juce::SystemStats::getEnvironmentVariable(
                "HACHI_MLD5_TEST_SOURCE_CONTEXT_MS", {}).getDoubleValue();
            // Separate head/tail budgets: the dropout lives at the owner's end,
            // while a head pre-roll changes the starting phase.
            const auto headText = juce::SystemStats::getEnvironmentVariable(
                "HACHI_MLD5_TEST_SOURCE_HEAD_MS", {});
            const auto tailText = juce::SystemStats::getEnvironmentVariable(
                "HACHI_MLD5_TEST_SOURCE_TAIL_MS", {});
            const auto headMs = headText.isNotEmpty() ? headText.getDoubleValue() : contextMs;
            const auto tailMs = tailText.isNotEmpty() ? tailText.getDoubleValue() : contextMs;
            if ((headMs > 0.0 || tailMs > 0.0) && std::isfinite(headMs) && std::isfinite(tailMs))
            {
                const auto padHead = juce::jlimit<juce::int64>(0,
                    static_cast<juce::int64>(sourceRate * 0.05),
                    static_cast<juce::int64>(std::llround(sourceRate * juce::jmax(0.0, headMs) / 1000.0)));
                const auto padTail = juce::jlimit<juce::int64>(0,
                    static_cast<juce::int64>(sourceRate * 0.08),
                    static_cast<juce::int64>(std::llround(sourceRate * juce::jmax(0.0, tailMs) / 1000.0)));
                if (padHead > 0 || padTail > 0)
                {
                    const auto newStart = std::max<juce::int64>(0, sourceStart - padHead);
                    const auto leading = static_cast<int>(sourceStart - newStart);
                    const auto trailing = static_cast<int>(std::max<juce::int64>(0,
                        std::min<juce::int64>(padTail, sourceLength - (sourceStart + sourceSamples))));
                    if (leading > 0 || trailing > 0)
                    {
                        juce::AudioBuffer<float> padded(channels, sourceSamples + leading + trailing);
                        padded.clear();
                        if (!readSource(padded, padded.getNumSamples(), newStart)) return decodeFailed();
                        source = std::move(padded);
                        sourceTimeShift = double(leading) / sourceRate;
                    }
                }
            }
        }

        const auto targetSamples = std::max(1, static_cast<int>(std::llround(
            std::max(0.0, request.targetDurationSeconds) * sourceRate)));
        const auto neutral = [](const auto& values, float expected)
        {return std::all_of(values.begin(),values.end(),[&](float value)
            {return std::isfinite(value)&&std::abs(value-expected)<=1.0e-4f;});};
        const bool preserve = !request.sourceAssembly
            && canPreserveNativeSource(request, sourceRate, sourceSamples, targetSamples);
        if (preserve)
        {
            // Keep fractional source offset aligned with the timeline mixer.
            // Rounding only the source side otherwise shifts a free crop by
            // up to half a sample even when its time map is the identity.
            const auto exactStart = std::max(0.0, request.sourceOffsetSeconds * sourceRate);
            const auto floorStart = static_cast<juce::int64>(std::floor(exactStart));
            const auto fraction = static_cast<float>(exactStart - std::floor(exactStart));
            if (fraction > 1.e-7f)
            {
                juce::AudioBuffer<float> aligned(channels, targetSamples + 1);
                aligned.clear();
                if (!readSource(aligned, targetSamples + 1, floorStart)) return decodeFailed();
                const auto available = static_cast<int>(std::max<juce::int64>(1,
                    std::min<juce::int64>(targetSamples+1,sourceLength-floorStart)));
                source.setSize(channels,targetSamples);
                for(int ch=0;ch<channels;++ch)for(int i=0;i<targetSamples;++i)
                {
                    const auto a=aligned.getSample(ch,std::min(i,available-1));
                    const auto b=aligned.getSample(ch,std::min(i+1,available-1));
                    source.setSample(ch,i,a+(b-a)*fraction);
                }
            }
            if (source.getNumSamples() != targetSamples)
            {
                const auto last = source.getNumSamples() - 1;
                std::vector<float> edge(static_cast<std::size_t>(channels));
                for (int ch=0;ch<channels;++ch) edge[static_cast<std::size_t>(ch)]=source.getSample(ch,last);
                source.setSize(channels,targetSamples,true,true);
                for(int ch=0;ch<channels;++ch)for(int i=last+1;i<targetSamples;++i)
                    source.setSample(ch,i,edge[static_cast<std::size_t>(ch)]);
            }
            // Detection and display do not edit audio. Gain/breath edits alone
            // can be applied to PCM without rebuilding its spectrum or phase.
            // Component exports still need PSOLA's voicing mask on untouched PCM.
            if (!(psola && separate))
            {
                if (!neutral(request.noteGain,1) || !neutral(request.breath,0))
                    applyExpressionAndTension(source,sourceRate,request.framePeriodMs,
                        request.targetMidi,request.noteGain,{},request.breath);
                if (shouldExit()) return jobHasFinished;
                if (completion) completion({std::move(source),sourceRate,"native-source-preserved"});
                return jobHasFinished;
            }
        }
        // Robust pitch curve is a native analysis stabilizer, not a UTAU flag.
        // NSF has no source-MIDI input tensor, so apply the same corrected
        // target curve before its F0 conversion instead of silently dropping
        // the feature on the neural backend.
        if (psola || request.pitchBackend == PitchRenderBackend::mld5
            || request.pitchBackend == PitchRenderBackend::nsfHifigan)
            applyRobustPitchCurve(request.sourceMidi, request.targetMidi,
                                  request.robustPitchCurve);
        juce::AudioBuffer<float> rendered, noise;
        int mld5RecoveredSourceFrames=0;
        std::vector<unsigned char> mld5PeriodicFrames;
        auto* noiseOutput = separate ? &noise : nullptr;
        auto usedNsfModel = false;
        juce::String nsfInference,wcsRoute;
        if (speech)
        {
            // Never send pitch, vibrato, spectral colouring or concert pitch
            // to the stretcher, even for requests restored from a tuned track.
            rendered = renderFormantPreserved(source, targetSamples, sourceRate, request.framePeriodMs,
                {}, {}, {}, request.noteGain, {}, {}, request.timeMap, request.pitchBackend, 0, 440.);
        }
        else if (psola)
        {
            rendered = PsolaRenderer::render(source, sourceRate, targetSamples, request,
                noiseOutput, preserve, [this] { return shouldExit(); });
            if (shouldExit()) return jobHasFinished;
            if (rendered.getNumSamples() != targetSamples)
            {
                RenderedAudio failure;
                failure.backend = PsolaRenderer::implementationId;
                failure.warning = "PSOLA rejected invalid source, time map or controls";
                if (completion) completion(std::move(failure));
                return jobHasFinished;
            }
            applyExpressionAndTension(rendered, sourceRate, request.framePeriodMs, request.targetMidi,
                request.noteGain, request.tension, request.breath, noiseOutput);
        }
        else if (request.pitchBackend == PitchRenderBackend::world)
        {
            std::vector<WorldTimeMapPoint> worldTimeMap;
            worldTimeMap.reserve(request.timeMap.size());
            for (const auto& point : request.timeMap)
                worldTimeMap.push_back({ point.targetSeconds, point.sourceSeconds });
            if(request.sourceAssembly)
                rendered = WorldRenderer::renderAssembly(*request.sourceAssembly,targetSamples,sourceRate,
                    request.framePeriodMs,request.targetMidi,request.formantSemitones,noiseOutput,request.referencePitchHz);
            else
                rendered = WorldRenderer::render(source, targetSamples, sourceRate,
                    request.framePeriodMs, request.sourceMidi, request.targetMidi,
                    request.formantSemitones, worldTimeMap, noiseOutput, request.referencePitchHz, request.repairedSourceMidi);
            // A malformed or exceptionally constrained source still remains
            // playable through the established model-free route.
            if (rendered.getNumSamples() != targetSamples)
            {
                RenderedAudio failure;
                failure.warning = "WORLD render failed; backend substitution is prohibited";
                if (completion) completion(std::move(failure));
                return jobHasFinished;
            }
            else
                applyExpressionAndTension(rendered, sourceRate, request.framePeriodMs,
                                          request.targetMidi, request.noteGain, request.tension,
                                          request.breath, noiseOutput);
        }
        else if (request.pitchBackend == PitchRenderBackend::mld5)
        {
            // Independent recovered period/rolling/FFT/OLA DSP, with Hachi's
            // explicit F0/UV/source-clock adapter. No old spectral-remap fallback.
            Mld5RenderRequest mld5Request;
            mld5Request.input = &source;
            mld5Request.sampleRate = sourceRate;
            mld5Request.mld5UseNativeGrid = request.mld5UseNativeGrid;
            mld5Request.forceUvClock = request.sourceAssembly!=nullptr;
            mld5Request.diagnosticContinuousSession = request.diagnosticContinuousSession;
            mld5Request.exportMix = request.offlineExportMix;
             mld5Request.referencePitchHz = request.referencePitchHz;
            mld5Request.framePeriodMs = request.framePeriodMs;
            mld5Request.diagnosticPiecewisePitch=request.diagnosticPiecewisePitch;
            mld5Request.sourceMidi = request.sourceMidi;
            // Diagnostic: the source-pitch track should describe the recording's
            // own trend, not frame-to-frame analysis jitter. Smooth it only for
            // the period table; the target curve and every authored control stay
            // exactly as authored.
            {
                const auto smoothMs = juce::SystemStats::getEnvironmentVariable(
                    "HACHI_MLD5_TEST_SOURCE_SMOOTH_MS", {}).getDoubleValue();
                if (std::isfinite(smoothMs) && smoothMs > 0.0 && !mld5Request.sourceMidi.empty())
                {
                    const auto half = std::clamp(int(std::llround(smoothMs / 5.0)) / 2, 1, 12);
                    const auto& in = request.sourceMidi;
                    std::vector<float> out(in.size(), 0.f);
                    for (std::size_t i = 0; i < in.size(); ++i)
                    {
                        double sum = 0.0; int count = 0;
                        for (int k = -half; k <= half; ++k)
                        {
                            const auto j = int(i) + k;
                            if (j < 0 || j >= int(in.size())) continue;
                            if (in[std::size_t(j)] <= 0.f) continue;
                            sum += in[std::size_t(j)]; ++count;
                        }
                        // Unvoiced frames keep their exact 0 so UV gating is unchanged.
                        out[i] = in[i] > 0.f && count > 0 ? float(sum / count) : in[i];
                    }
                    mld5Request.sourceMidi = std::move(out);
                }
            }
            mld5Request.targetMidi = request.targetMidi;
            mld5Request.formantSemitones = request.formantSemitones;
            mld5Request.noteGain = request.noteGain;
            mld5Request.sourceMidiHint=request.mld5SourceMidiHint;mld5Request.targetMidiIntent=request.mld5TargetMidiIntent;
            mld5Request.sourceRecoveryObserver=[&](int count){mld5RecoveredSourceFrames=count;};
             if(request.observeMld5PeriodicFrames)
                 mld5Request.periodicFrameObserver=[&](std::span<const unsigned char> frames)
                 {mld5PeriodicFrames.assign(frames.begin(),frames.end());};
            for (const auto& point : request.timeMap)
                mld5Request.timeMap.push_back({ point.targetSeconds, point.sourceSeconds });
            mld5Request.targetSamples = targetSamples;
            // Native ordinary608 time stretch changes S/dS, not an upstream
            // spectral stretcher. Order2/3 may coincide for one compatible
            // source component; don't manufacture a second phase history.
            // File EOF is ONLY a reader boundary. It proves neither the end of
            // the source-use component nor an empty component queue; leave the
            // explicit terminal facts unknown unless a scheduler supplies them.
            Mld5Renderer mld5;
            juce::String mld5Error;
            rendered = mld5.render(mld5Request,&mld5Error);
            if(rendered.getNumSamples()!=targetSamples)
            {
                RenderedAudio failure;failure.backend=Mld5Renderer::implementationIdFor(request.mld5UseNativeGrid);
                failure.warning="MLD5 recovered DSP failed: "+mld5Error;
                if(completion)completion(std::move(failure));return jobHasFinished;
            }
            applyExpressionAndTension(rendered, sourceRate, request.framePeriodMs,
                request.targetMidi, {}, request.tension, request.breath);
        }
        else if (request.pitchBackend == PitchRenderBackend::mld3 || request.pitchBackend == PitchRenderBackend::mld3Smooth)
        {
            Mld3RenderRequest m3;
            m3.input=&source; m3.sampleRate=sourceRate; m3.targetSamples=targetSamples;
            m3.framePeriodMs=request.framePeriodMs; m3.referencePitchHz=request.referencePitchHz;
            m3.sourceMidi=request.sourceMidi; m3.targetMidi=request.targetMidi;
            m3.formantSemitones=request.formantSemitones; m3.noteGain=request.noteGain; m3.timeMap=request.timeMap;
            m3.mode=request.pitchBackend==PitchRenderBackend::mld3Smooth?Mld3Mode::smooth:Mld3Mode::crisp;
            m3.forceUvClock=request.sourceAssembly!=nullptr;
            m3.exportMix=request.offlineExportMix;
            rendered=Mld3Renderer{}.render(m3);
            if(rendered.getNumSamples()!=targetSamples)
            {
                RenderedAudio failed;failed.warning="MLD3 melodic renderer rejected PCM or controls";
                if(completion)completion(std::move(failed));return jobHasFinished;
            }
            applyExpressionAndTension(rendered,sourceRate,request.framePeriodMs,request.targetMidi,{},request.tension,request.breath);
        }
        else if (isWcsBackend(request.pitchBackend))
        {
            // Native WCS works entirely on PCM, analysis frames and host clocks.
            // Serialize the in-process stochastic synthesis libraries.
            std::unique_lock llsmLock(llsmRenderMutex, std::defer_lock);
            while (!llsmLock.try_lock_for(std::chrono::milliseconds(50)))
                if (shouldExit()) return jobHasFinished;
            if (shouldExit()) return jobHasFinished;
            try
            {
                rendered=WcsNativeRenderer::render(source,targetSamples,sourceRate,request,noiseOutput,[this]{return shouldExit();},nullptr,&wcsRoute);
            }
            catch (const std::exception& e)
            {
                llsmLock.unlock();RenderedAudio failure;failure.warning="WCSNDM: "+juce::String(e.what());
                if(!shouldExit()&&completion)completion(std::move(failure));return jobHasFinished;
            }
            llsmLock.unlock();
            if(shouldExit())return jobHasFinished;
            if(rendered.getNumSamples()!=targetSamples){RenderedAudio failure;failure.warning="Native WCSNDM render failed; no backend substitution";
                if(completion)completion(std::move(failure));return jobHasFinished;}
            if(!request.sourceAssembly)applyExpressionAndTension(rendered,sourceRate,request.framePeriodMs,request.targetMidi,request.noteGain,{}, {},noiseOutput);
        }
        else if (request.pitchBackend == PitchRenderBackend::nsfHifigan)
        {
            if (!NsfHifiganRenderer::modelAvailable(request.hifiganModelDirectory))
            {
                RenderedAudio disabled;
                disabled.warning = "NSF-HiFiGAN is selected but its model pack is unavailable";
                if (completion) completion(std::move(disabled));
                return jobHasFinished;
            }
            // WCSNDM non-looping stretch interpolates LLSM parameters before
            // physical Mel reconstruction. The other neural routes extract from
            // original PCM.  This avoids a preliminary time-domain stretch
            // changing the vocal tract before the vocoder sees it.  Standard
            // mode maps fixed-hop Mel frames; the NSF-exclusive modes extract
            // per-segment variable-hop Mel and join it before decoding once.
            // splice-first (variableMelHop) joins then shifts the formants,
            // shift-first (nsfShiftThenSplice) applies the formant curve to
            // every source-time segment before the join (Melodyne5's order).
            const auto stretchOrder = request.stretchAlgorithm == 6
                ? NsfHifiganStretchOrder::wcsNonLoop
                : request.stretchAlgorithm == 5
                ? NsfHifiganStretchOrder::hifiShifterMel
                : request.stretchAlgorithm == 4
                ? NsfHifiganStretchOrder::shiftThenSplice
                : request.stretchAlgorithm == 1
                    ? NsfHifiganStretchOrder::spliceThenShift
                    : NsfHifiganStretchOrder::fixedHop;
            std::vector<NsfHifiganTimeMapPoint> neuralTimeMap;
            neuralTimeMap.reserve(request.timeMap.size());
            for (const auto& point : request.timeMap)
                neuralTimeMap.push_back({ point.targetSeconds, point.sourceSeconds });
            NsfHifiganEdgeGuard edgeGuard;
            if (request.neuralGuardStartSeconds >= 0.0f)
                edgeGuard.startSeconds = request.neuralGuardStartSeconds;
            if (request.neuralGuardEndSeconds >= 0.0f)
                edgeGuard.endSeconds = request.neuralGuardEndSeconds;
            edgeGuard.neighborStartF0 = request.neighborEdgeF0Start;
            edgeGuard.neighborEndF0 = request.neighborEdgeF0End;
            auto neural = NsfHifiganRenderer::render(source, sourceRate,
                targetSamples, request.framePeriodMs, request.targetMidi,
                request.formantSemitones, neuralTimeMap, request.hifiganModelDirectory,
                request.inference, stretchOrder, request.normalizeVolume, edgeGuard,
                [this] { return shouldExit(); }, request.nsfNoiseProtection, request.nsfSmoothPitchTransitions, request.nsfIncrementalRender, request.sourceMidi, request.sourceAssembly.get(), request.nsfHnsepEnabled, request.referencePitchHz, request.repairedSourceMidi);
            if (shouldExit()) return jobHasFinished;
            if (neural.usedModel && neural.buffer.getNumSamples() == targetSamples)
            {
                rendered = std::move(neural.buffer);
                usedNsfModel = true;
                nsfInference = neural.activeInference;
                if (neural.usedWcsParameters) nsfInference += "+wcs-nonloop";
                if (neural.usedHarmonicNoise) nsfInference += "+hnsep";
                if (request.nsfNoiseProtection) nsfInference += "+source-uv";
                if (neural.usedRawUnvoicedCarrier) nsfInference += "+legacy-raw-carrier";
                if (request.matchNsfSourceLevel
                    && (request.stretchAlgorithm == 1 || request.stretchAlgorithm == 4))
                    raiseActiveRmsFloor(rendered, source);
                applyExpressionAndTension(rendered, sourceRate,
                    request.framePeriodMs, request.targetMidi, request.noteGain,
                    request.tension, request.breath);
            }
            else
            {
                RenderedAudio disabled;
                disabled.warning = neural.error.isNotEmpty() ? neural.error
                    : "NSF-HiFiGAN render failed";
                if (completion) completion(std::move(disabled));
                return jobHasFinished;
            }
        }
        else if (request.pitchBackend == PitchRenderBackend::vslib)
        {
            // vslib is not available to the Linux build. Do not silently
            // substitute another backend there. Windows keeps its native
            // implementation path.
#if !JUCE_WINDOWS
            RenderedAudio disabled;
            disabled.warning = "vslib backend is unavailable on this platform";
            if (completion) completion(std::move(disabled));
            return jobHasFinished;
#else
            rendered = renderFormantPreserved(source, targetSamples, sourceRate,
                request.framePeriodMs, request.sourceMidi, request.targetMidi,
                request.formantSemitones, request.noteGain, request.tension, request.breath,
                request.timeMap, request.pitchBackend, request.stretchAlgorithm,
                 request.referencePitchHz);
#endif
        }
        else
        {
            RenderedAudio disabled;
            disabled.warning = "requested pitch backend is disabled";
            if (completion) completion(std::move(disabled));
            return jobHasFinished;
        }
        if(request.mldAssemblyDry)
        {
            const auto& dry=*request.mldAssemblyDry;
            if(dry.getNumChannels()!=rendered.getNumChannels()||dry.getNumSamples()!=rendered.getNumSamples())
            {RenderedAudio failure;failure.warning="MLD assembly dry grid mismatch";if(completion)completion(std::move(failure));return jobHasFinished;}
            for(int c=0;c<rendered.getNumChannels();++c)rendered.addFrom(c,0,dry,c,0,rendered.getNumSamples());
        }
        if (request.normalizeVolume && !usedNsfModel)
            matchActiveRms(rendered, source, noiseOutput);
        auto backend = request.pitchBackend == PitchRenderBackend::mld5
            ? juce::String(Mld5Renderer::implementationIdFor(request.mld5UseNativeGrid))+(request.mld5SpliceBeforePitch?"-graph-first":"-source-first")+"-source-recovered:"+juce::String(mld5RecoveredSourceFrames)
            : request.pitchBackend == PitchRenderBackend::mld3
                ? juce::String("mld3-melodic-crisp-case5-v1")
             : request.pitchBackend == PitchRenderBackend::mld3Smooth
                 ? juce::String("mld3-melodic-smooth-case6-v1")
            : request.pitchBackend == PitchRenderBackend::nsfHifigan
                ? (usedNsfModel ? juce::String("nsf-hifigan-onnx")
                                : juce::String("nsf-hifigan-fallback"))
            : isWcsBackend(request.pitchBackend) ? wcsRoute
            : psola ? juce::String(PsolaRenderer::implementationId)
            : speech ? juce::String(speechRendererId)
            : request.pitchBackend == PitchRenderBackend::world ? juce::String("WORLD")
            : juce::String("vslib");
        if (usedNsfModel && nsfInference.isNotEmpty()) backend << "[" << nsfInference << "]";
        if (request.sourceAssembly) backend << "+source-assembly-v" << nativeSourceAssemblyVersion;
        if (request.normalizeVolume) backend << "+normalized";
        backend += (psola || speech) ? "+native-time-map" : request.stretchAlgorithm == 5 ? "+hifishifter-mel"
            : request.stretchAlgorithm == 1 ? "+variable-mel-hop-splice-first"
            : request.stretchAlgorithm == 4 ? "+nsf-shift-then-splice"
            : request.stretchAlgorithm == 2 ? "+loop"
            : request.stretchAlgorithm == 3 ? "+soundtouch"
            : "+melodyne-hybrid";
        if (separate)
        {
            if (noise.getNumSamples() != rendered.getNumSamples()
                || noise.getNumChannels() != rendered.getNumChannels())
            {
                RenderedAudio failure;
                failure.warning = "Selected backend returned no separated component";
                if (completion) completion(std::move(failure));
                return jobHasFinished;
            }
            if (request.exportComponent == WavExportComponent::breath)
                rendered = std::move(noise);
            else
                for (int channel = 0; channel < rendered.getNumChannels(); ++channel)
                    rendered.addFrom(channel, 0, noise, channel, 0, rendered.getNumSamples(), -1.0f);
            backend += request.exportComponent == WavExportComponent::breath ? "+breath" : "+non-breath";
        }
        RenderedAudio result { std::move(rendered), sourceRate, backend };
        if (!mld5PeriodicFrames.empty())
        {
            result.mld5PeriodicFrames = std::move(mld5PeriodicFrames);
            result.mld5PeriodicFrameSeconds = request.framePeriodMs * .001;
        }
        if (shouldExit()) return jobHasFinished;
        // AudioEngine publishes the completed buffer through release/acquire
        // atomics, so this completion is thread-safe and does not need the GUI
        // message queue.  Calling it here also lets headless MCP/CLI rendering
        // finish while their stdin loop occupies the JUCE message thread.
        if (completion) completion(std::move(result));
        return jobHasFinished;
    }

private:
    Mld5FileRenderRequest request;
    FileCompletion completion;
};

class RenderService::UtauRenderJob final : public juce::ThreadPoolJob
{
public:
    UtauRenderJob(UtauRenderRequest requestToUse, FileCompletion completionToUse)
        : ThreadPoolJob("utau-phrase-render"), request(std::move(requestToUse)),
          completion(std::move(completionToUse))
    {
    }

    JobStatus runJob() override
    {
        if (shouldExit()) return jobHasFinished;
        const auto cancelled = request.cancelled;
        request.cancelled = [this, cancelled] { return shouldExit() || (cancelled && cancelled()); };
        auto rendered = UtauRenderer::render(request);
        if (shouldExit()) return jobHasFinished;
        if (rendered.warning.isNotEmpty())
            juce::Logger::writeToLog("UTAU: " + rendered.warning);
        if (completion)
            completion({ std::move(rendered.buffer), rendered.sampleRate,
                         std::move(rendered.backend), std::move(rendered.warning) });
        return jobHasFinished;
    }

private:
    UtauRenderRequest request;
    FileCompletion completion;
};

class RenderService::NsfUtauRenderJob final : public juce::ThreadPoolJob
{
public:
    NsfUtauRenderJob(UtauRenderRequest requestToUse, juce::File modelDirectoryToUse,
                     OrtExecutionConfig executionToUse, FileCompletion completionToUse)
        : ThreadPoolJob("nsf-utau-phrase-render"), request(std::move(requestToUse)),
          modelDirectory(std::move(modelDirectoryToUse)),
          execution(std::move(executionToUse)),
          completion(std::move(completionToUse))
    {
    }

    JobStatus runJob() override
    {
        if (shouldExit()) return jobHasFinished;
        const auto cancelled = request.cancelled;
        request.cancelled = [this, cancelled] { return shouldExit() || (cancelled && cancelled()); };
        auto rendered = renderNsfUtauPhrase(request, modelDirectory, execution);
        if (shouldExit()) return jobHasFinished;
        if (rendered.warning.isNotEmpty())
            juce::Logger::writeToLog("NSF-UTAU: " + rendered.warning);
        if (completion)
            completion({ std::move(rendered.buffer), rendered.sampleRate,
                         std::move(rendered.backend), std::move(rendered.warning) });
        return jobHasFinished;
    }

private:
    UtauRenderRequest request;
    juce::File modelDirectory;
    OrtExecutionConfig execution;
    FileCompletion completion;
};

RenderService::RenderService()
    // Prefer physical cores to oversubscribed SMT siblings. A user override
    // still leaves one hardware thread for the audio and message callbacks.
    : queue([]{const int cap=std::clamp(juce::SystemStats::getNumCpus()-1,1,32);
        const int requested=juce::SystemStats::getEnvironmentVariable("HACHI_RENDER_WORKERS",{}).getIntValue();
        return requested>0?std::min(requested,cap):std::clamp(juce::SystemStats::getNumPhysicalCpus(),1,cap);}())
{
}

RenderService::~RenderService()
{
    cancelAll();
}

void RenderService::renderMld5(Mld5RenderRequest request, Completion completion)
{
    queue.add(std::make_unique<RenderJob>(std::move(request), std::move(completion)));
}

void RenderService::renderMld5VerifiedElement(Mld5VerifiedElementRender request, FileCompletion completion)
{
    // Explicit evidence requests are uncached. Ordinary source requests are
    // neither promoted nor reused for this path.
    queue.add(std::make_unique<VerifiedElementJob>(std::move(request),std::move(completion)));
}

void RenderService::renderMld5SampledJoin(std::shared_ptr<const juce::AudioBuffer<float>> principal,
                                           Mld5SampledJoinPlan plan, Mld5SampledJoinMix mix,
                                           FileCompletion completion)
{
    queue.add(std::make_unique<SampledJoinJob>(std::move(principal),std::move(plan),std::move(mix),std::move(completion)));
}

void RenderService::renderMld5File(Mld5FileRenderRequest request, FileCompletion completion,
                                 RenderSchedule schedule)
{
    const auto lane = isWcsBackend(request.pitchBackend) ? RenderLane::llsm
        : request.pitchBackend == PitchRenderBackend::nsfHifigan ? RenderLane::nativeNsf : RenderLane::parallel;
    queue.add(std::make_unique<FileRenderJob>(std::move(request), std::move(completion)),
              std::move(schedule), lane);
}

void RenderService::renderUtau(UtauRenderRequest request, FileCompletion completion,
                              RenderSchedule schedule)
{
    const auto family = resolveRequestedVoicebankFamily(request);
    const auto ds = family.family == RequestedVoicebankFamily::diffSinger;
    if (std::isfinite(schedule.startSeconds))
        request.priorityPosition = [clock = queue.positionClock()]
        { return clock->load(std::memory_order_relaxed); };
    const auto lane = ds ? RenderLane::diffSinger
        : request.resamplerExecutable.existsAsFile() ? RenderLane::classicUtau : RenderLane::parallel;
    queue.add(std::make_unique<UtauRenderJob>(std::move(request), std::move(completion)),
              std::move(schedule), lane);
}

void RenderService::renderNsfUtau(UtauRenderRequest request, juce::File modelDirectory,
                                  OrtExecutionConfig execution, FileCompletion completion,
                                  RenderSchedule schedule)
{
    queue.add(std::make_unique<NsfUtauRenderJob>(std::move(request), std::move(modelDirectory),
                                     std::move(execution), std::move(completion)),
              std::move(schedule), RenderLane::neural);
}

void RenderService::cancelAll()
{
    queue.cancelAll();
}
}
