#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <vector>
#include <functional>
#include <span>
#include <memory>

namespace hachi::backend
{
// Project-level source/target time anchor.  Defined here (the lowest-level
// renderer header) so every renderer that needs a custom time warp shares the
// same value type instead of declaring its own private alias.

struct TimeMapPoint
{
    double targetSeconds = 0.0;
    double sourceSeconds = 0.0;
};

// Independent renderer request for the Melodyne-5 MULSS component engine.
// The fields here are the ones the M5 path consumes on its own: pitch-formant
// curves, formant offset, per-frame amplitude, time warp and target length.
// Tension and breath remain RenderService-level expression controls applied
// after the algorithm output (kept identical across all backends).

struct Mld5PiecewisePitch;

struct Mld5RenderRequest
{
    const juce::AudioBuffer<float>* input = nullptr;
    // Rate of both the supplied PCM and the returned PCM. targetSamples is on
    // this grid; F0/gesture lanes remain spaced by framePeriodMs (seconds map).
    double sampleRate = 48'000.0;
    double framePeriodMs = 5.0;
    // Marks a host-routed owner pre-render, not the export stage. AudioEngine
    // sets it unconditionally in the shared owner request builder
    // (AudioEngine.cpp, nativeRequest->offlineExportMix = true), so playback and
    // export both carry it and the renderer must treat the two identically.
    // Direct renderer calls leave it false and keep the exact sample-for-sample
    // mix their identity tests require. Do not read the name as "export only".
    bool exportMix = false;
    std::shared_ptr<const Mld5PiecewisePitch> diagnosticPiecewisePitch;
    std::vector<float> sourceMidi;
    std::vector<float> targetMidi;
    std::vector<float> formantSemitones;
    std::vector<float> noteGain;
    std::vector<float> sourceMidiHint,targetMidiIntent;
    std::function<void(int)> sourceRecoveryObserver;
    // Actual periodic path eligibility, after PCM-backed recovery. The span
    // is borrowed only for this call and uses the request's target frame grid.
    std::function<void(std::span<const unsigned char>)> periodicFrameObserver;
    std::vector<TimeMapPoint> timeMap;        // empty -> no time warp
    int targetSamples = 0;                     // 0 -> output length = input length
    // Scheduler facts only. Reader/file EOF does not establish an empty queue.
    bool terminalComponentKnown = false;
    bool pendingQueueEmpty = false;
    bool allowZeroRemainder = false;
    // Explicit, persisted per-track opt-in. Unstamped requests/old projects
    // retain the v5 48 kHz working grid and v5 voiced-identity semantics.
    bool mld5UseNativeGrid = false;
    // A pre-assembled (splice) buffer carries an identity clock that is still a
    // resampling clock for unvoiced material; keep the grain read in that case.
    bool forceUvClock = false;
    // Merged same-source session: keep the decoded PCM bit-identical.
    bool diagnosticContinuousSession = false;
    double referencePitchHz = 440.0;
};

// Explicit sampled functions for a single verified full source. PCM and both
// function origins are caller-proved zero. A supplied clock covers the complete
// source and output; cached R requires identity in seconds, even when the
// source and output sample rates differ.
// Never infer these preconditions from incomplete MPD metadata.
struct Mld5SampledElementRequest
{
    enum class RateControl { targetTime, cachedSourceTime };
    const juce::AudioBuffer<float>* principal = nullptr;
    double sampleRate = 0.;
    std::span<const float> periods, playbackRatios;
    double periodResolution = 0., ratioResolution = 0.;
    RateControl rateControl = RateControl::targetTime;
    // Optional, already positioned on the OUTPUT grid. Never route this lane
    // through periodic synthesis or infer it from the principal's UV mask.
    std::span<const float> outputAlignedSibilant{};
    float overallGain = 1.f;
    std::span<const TimeMapPoint> timeMap{};
    float formantSemitones = 0.f;
    bool terminalAndQueueEmpty = false;
    // Both zero preserves the full-length same-rate contract. Otherwise
    // supply an output grid explicitly; periods are still in input samples.
    double outputSampleRate = 0.;
    int outputSampleCount = 0;
};

class Mld5Renderer final
{
public:
    // Recovered period/rolling/FFT/OLA DSP supplied in G:/mld5. The Hachi host
    // adapts analysed F0, target curves and time maps; it is not a reconstruction
    // of Melodyne's source separator or all original project/control modes.
    static constexpr const char* implementationId = "mld5-recovered-period-v6-native-grid-ref1ms-tail-384k";
    static constexpr const char* legacyImplementationId = "mld5-recovered-period-v5-voicing-join";
    static constexpr const char* implementationIdFor(bool useNativeGrid) noexcept
    { return useNativeGrid ? implementationId : legacyImplementationId; }
    struct ControlSnapshot { double pitchRatio=1; float probeRatio=1,voicingGain=0; };
    [[nodiscard]] static ControlSnapshot diagnosticControlAt(const Mld5RenderRequest&,double seconds);
    [[nodiscard]] juce::AudioBuffer<float> renderSampledElement(const Mld5SampledElementRequest&,
                                                               juce::String* error=nullptr) const;
    [[nodiscard]] juce::AudioBuffer<float> render(const Mld5RenderRequest& request,
                                                 juce::String* error=nullptr) const;
};
}
