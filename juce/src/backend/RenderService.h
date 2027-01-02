#pragma once

#include "Mld5Renderer.h"
#include "WcsTone.h"
#include "NsfHifiganRenderer.h"
#include "UtauRenderer.h"
#include "OrtExecution.h"
#include "PlaybackRenderQueue.h"
#include <juce_events/juce_events.h>
#include <functional>
#include <memory>
#include <optional>

namespace hachi { struct Mld5OriginalAnalysis; }
namespace hachi::backend
{
struct Mld5SampledJoinPlan;
enum class PitchRenderBackend
{
    mld5 = 0,
    mld3 = 1,
    nsfHifigan = 2,
    world = 3,
    vslib = 4,
    wcsK2 = 5, llsm2=wcsK2,
    mld3Smooth = 6, wcsPK=7, wcsK0=8, wcsK1=9, wcsV1=10, wcsV2=11, wcsHF=12, wcsHN=13,
    psola = 14, speech = 15
};
inline constexpr auto speechRendererId = "speech-time-only-v1";
inline bool usesWcsK1(PitchRenderBackend b){return b==PitchRenderBackend::wcsK1||b==PitchRenderBackend::wcsV1||b==PitchRenderBackend::wcsV2;}
inline bool isWcsNeural(PitchRenderBackend b){return b==PitchRenderBackend::wcsHF||b==PitchRenderBackend::wcsHN;}
inline bool isWcsBackend(PitchRenderBackend b){return b==PitchRenderBackend::wcsK2||b==PitchRenderBackend::wcsPK||b==PitchRenderBackend::wcsK0||usesWcsK1(b)||isWcsNeural(b);}
inline bool wcsHasComponents(PitchRenderBackend b){return isWcsBackend(b)&&b!=PitchRenderBackend::wcsK0&&!isWcsNeural(b);}
struct WcsKernelSpan {double from,to;PitchRenderBackend kernel;};

// Explicit qualification supplied by a caller with original element evidence.
// Retaining an MPD analysis record alone never enables this request.
struct Mld5VerifiedElementRender
{
    juce::File sourceFile;
    std::shared_ptr<const Mld5OriginalAnalysis> analysis;
    std::optional<float> sourceCentreCents, elementCentreCents;
    float modulation=1.f, drift=1.f;
    Mld5SampledElementRequest::RateControl rateControl=Mld5SampledElementRequest::RateControl::targetTime;
    bool zeroOriginsVerified=false;
    // Immutable mono samples supplied on the verified element's output grid.
    std::shared_ptr<const std::vector<float>> outputAlignedSibilant;
    float overallGain=1.f;
};

// All values apply to the complete joined output, not to either source item.
struct Mld5SampledJoinMix
{
    bool terminalAndQueueEmpty=false;
    std::shared_ptr<const std::vector<float>> outputAlignedSibilant;
    float overallGain=1.f;
};

struct Mld5FileRenderRequest
{
    juce::File sourceFile;
    // Optional immutable in-memory source on its ORIGINAL sample clock. This is
    // not target-time stretched PCM. When present it is authoritative: invalid
    // memory input must fail, never reopen sourceFile or bake a temporary WAV.
    std::shared_ptr<const juce::AudioBuffer<float>> sourceBuffer;
    double sourceRate = 0.0;
    std::shared_ptr<const NsfHifiganSourceAssembly> sourceAssembly;
    std::shared_ptr<const juce::AudioBuffer<float>> mldAssemblyDry;
    double sourceOffsetSeconds = 0.0;
    double sourceDurationSeconds = 0.0;
    double targetDurationSeconds = 0.0;
    // True for a merged same-source session whose slices must stay bit-identical
    // to one-shot decoding; boundary diagnostics are not applied to it.
    bool diagnosticContinuousSession = false;
    // Offline export mix: the wet/dry lanes are phase-aligned here only.
    bool offlineExportMix = false;
    double framePeriodMs = 5.0;
    std::vector<float> sourceMidi;
    std::vector<float> targetMidi;
    std::vector<float> formantSemitones;
    std::vector<float> noteGain;
    std::vector<float> tension;
    std::vector<float> breath;
    // Zero disables Robust Pitch Curve.  A positive value selects it and also
    // identifies the owning note, preventing filtering across note boundaries.
    // External callers may use 1.0 for one continuous robust region.
    // Positive entries explicitly opt in to overriding a backend's own voicing gate.
    std::vector<float> repairedSourceMidi;
    std::vector<float> robustPitchCurve;
    std::vector<TimeMapPoint> timeMap;
    juce::File hifiganModelDirectory;
    OrtExecutionConfig inference;
    PitchRenderBackend pitchBackend = PitchRenderBackend::wcsK2;
    std::vector<WcsValues> wcsTone;
    std::vector<std::function<WcsValues(double)>> wcsPartTone;
    std::vector<WcsKernelSpan> wcsSpans;
    std::vector<PitchRenderBackend> wcsPartKernels;
    int stretchAlgorithm = 0;
    bool normalizeVolume = false;
    bool nsfSmoothPitchTransitions = true;
    bool nsfNoiseProtection = true;
    bool nsfHnsepEnabled = false; // Explicit experimental inference; not UV/decoder policy.
    bool matchNsfSourceLevel = false;
    // Source F0 is measured rather than a hand-created absolute target.
    // An identity request can play PCM directly, without vocoder coloration.
    bool preserveUneditedSource = false;
    // Per-edge neural guard overrides for the nsf-hifigan backend.  A negative
    // value keeps the renderer default (3 ms both sides).  A connected seam
    // sets the matching edge to 0 so the mixer crossfade owns the hand-off
    // instead of a baked-in 3 ms level dip at every splice point.
    float neuralGuardStartSeconds = -1.0f;
    float neuralGuardEndSeconds = -1.0f;
    // Neighbor F0 at boundary edges for same-source pitch-split transitions.
    // When 0.0f the edge context uses normal reflection; a positive value
    // interpolates from/to the neighbor's actual F0 at that seam.
    float neighborEdgeF0Start = 0.0f;
    float neighborEdgeF0End = 0.0f;
    bool isGlideMerged = false;
    // Separate musical intent from an incomplete acoustic voicing sample.
    // Only MLD5 may recover a missing frame after strong source-PCM evidence.
    std::vector<float> mld5SourceMidiHint, mld5TargetMidiIntent;
    bool mld5SpliceBeforePitch = false; // order2 graph-first scheduling; time stretch stays inside native S/dS
    bool mld5UseNativeGrid = false; // explicit track policy, never inferred from source rate
    bool observeMld5PeriodicFrames = false; // processed virtual owners only
    std::shared_ptr<const Mld5PiecewisePitch> diagnosticPiecewisePitch;
    double referencePitchHz = 440.0;
    WavExportComponent exportComponent = WavExportComponent::full;
    // Transient per-render diagnostic switch, never a project preference.
    // True preserves current native incremental decoding; false uses legacy
    // 4096-frame inference when noise protection is also disabled.
    bool nsfIncrementalRender = true;
};

struct RenderedAudio
{
    juce::AudioBuffer<float> buffer;
    double sampleRate = 0.0;
    juce::String backend;
    juce::String warning;
    std::vector<unsigned char> mld5PeriodicFrames;
    double mld5PeriodicFrameSeconds = 0.;
};

// Shared with the mixer so preserving source PCM also preserves its edges.
[[nodiscard]] bool canPreserveNativeSource(const Mld5FileRenderRequest& request,
                                          double sampleRate, int sourceSamples,
                                          int targetSamples);

class RenderService final
{
public:
    using Completion = std::function<void(juce::AudioBuffer<float>)>;
    using FileCompletion = std::function<void(RenderedAudio)>;

    RenderService();
    ~RenderService();
    void renderMld5(Mld5RenderRequest request, Completion completion);
    void renderMld5VerifiedElement(Mld5VerifiedElementRender request, FileCompletion completion);
    // Explicit independent request. The supplied immutable PCM must be the
    // same full mono source used to qualify the plan; no import/UI inference.
    void renderMld5SampledJoin(std::shared_ptr<const juce::AudioBuffer<float>> principal,
                               Mld5SampledJoinPlan plan, Mld5SampledJoinMix mix,
                               FileCompletion completion);
    void renderMld5File(Mld5FileRenderRequest request, FileCompletion completion,
                       RenderSchedule schedule = {});
    void renderUtau(UtauRenderRequest request, FileCompletion completion,
                    RenderSchedule schedule = {});
    // Native NSF-HiFiGAN voicebank synthesis of a whole UTAU phrase.  Same
    // request the classic UTAU path uses; the one NSF-HiFiGAN renderer does the
    // synthesis (renderNsfUtauPhrase), so a voicebank track on NSF-HiFiGAN is a
    // native render, not the classic resampler.
    void renderNsfUtau(UtauRenderRequest request, juce::File modelDirectory,
                       OrtExecutionConfig execution, FileCompletion completion,
                       RenderSchedule schedule = {});
    void cancelAll();
    [[nodiscard]] bool hasActiveJobs() { return queue.hasActiveJobs(); }
    void setPlaybackPosition(double seconds) noexcept { queue.setPosition(seconds); }
    void beginUpdate() { queue.beginUpdate(); }
    void endUpdate(const std::unordered_set<std::string>& keys,PlaybackRenderQueue::Placements spans={}) { queue.endUpdate(keys,std::move(spans)); }
    [[nodiscard]] double playbackPriorityPosition() const
    { return queue.positionClock()->load(std::memory_order_relaxed); }

private:
    class RenderJob;
    class FileRenderJob;
    class VerifiedElementJob;
    class SampledJoinJob;
    class UtauRenderJob;
    class NsfUtauRenderJob;
    PlaybackRenderQueue queue;
};
}
