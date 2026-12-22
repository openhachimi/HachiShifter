#pragma once
#include "NativeVirtualConnectionPlan.h"
#include "NativeCrossfade.h"

#include "ProjectModel.h"
#include "RenderedWaveformPeaks.h"
#include "WavExportOptions.h"
#include "backend/RenderService.h"
#include <juce_audio_utils/juce_audio_utils.h>
#include <atomic>
#include <memory>
#include <optional>
#include <unordered_map>
#include <unordered_set>

namespace hachi
{
// One rendered UTAU note, summarised for drawing.
//
// A UTAU note has no source file to take a thumbnail of: what there is to
// show is what came back from the resampler.  So the peaks are measured once,
// when the render lands, and the note carries the hash it had at that moment
// -- edit the note and the hash no longer matches, which is how a waveform
// stops being shown for a note that is no longer the one that produced it.
struct UtauNoteWaveform
{
    juce::String noteId;
    std::uint64_t renderHash = 0;
    // The same note without its amplitude envelope.  An envelope only decides
    // how loud the audio is, never what was sung, so a note whose envelope
    // alone has changed still has this audio -- and the picture can be
    // reshaped from it instead of disappearing until a render catches up.
    std::uint64_t audioHash = 0;
    std::uint64_t phonemeLayoutHash = 0;
    std::uint64_t phonemeMixContextHash = 0;
    double startSeconds = 0.0;      // on the timeline
    // What the piece covers, which is not what the note covers: it begins one
    // preutterance before the note -- the consonant is sung ahead of the beat
    // -- and lasts as long as the engine made it, which may reach past the
    // note's end into the crossfade with the next one.
    double leadInSeconds = 0.0;
    std::vector<backend::UtauPhonemeSpan> phonemes;
    std::vector<FlagCurve> diffSingerParameters;
    double durationSeconds = 0.0;
    // One bucket per millisecond: the extremes of the samples inside it.
    // As it is heard, with the note's own amplitude envelope in it.
    std::vector<float> minima;
    std::vector<float> maxima;
    // The same buckets before the envelope is applied.  The loudness lane
    // draws these: the envelope is the line being drawn there, so the audio
    // under it has to be the audio the line is being drawn over -- shaped, a
    // point pulled to silence would hide the very sound it silences.
    std::vector<float> unshapedMinima;
    std::vector<float> unshapedMaxima;

    // Only a zero-length spelling prefix and its same-pitch vowel share
    // these post-mix peaks. Per-note envelopes keep their own measurements.
    struct PrefixMix
    {
        double from = 0, duration = 0; // relative to their shared beat
        std::vector<float> minima, maxima;
    };
    std::shared_ptr<const PrefixMix> prefixMix;
};

struct NativeSeamTrace;
class AudioEngine final : public juce::AudioSource, public juce::ChangeBroadcaster
{
public:
    // Offline callers can render/export without opening an OS audio device.
    explicit AudioEngine(bool initialiseOutputDevice = true);
    ~AudioEngine() override;

    void prepareToPlay(int samplesPerBlockExpected, double sampleRate) override;
    void releaseResources() override;
    void getNextAudioBlock(const juce::AudioSourceChannelInfo& bufferToFill) override;

    // Export preparation also silences empty UTAU lyrics; preview is the default.
    void syncProject(const ProjectData& project, bool forExport = false,
                     WavExportComponent component = WavExportComponent::full);
    [[nodiscard]] static juce::String componentExportIssue(const ProjectData& project,
        const juce::File& engine, const juce::String& trackId = {},
        const std::vector<juce::String>& noteIds = {}, juce::Range<double> range = {},
        const juce::String& auditionTrack = {},
        UtauOutputEngine defaultEngine = UtauOutputEngine::resampler);
    // Stop at this point in the piece rather than at its end.  Zero clears it.
    // Re-armed on every start, so it cannot outlive the run it was set for.
    void setPlayUntil(double seconds);
    void setUtauRenderNoteSelection(const std::vector<juce::String>& noteIds);
    // The track being worked on.  A material track is heard only while it is
    // this one; stored here and read when the mix is built, so it takes
    // effect at the next syncProject like every other change.
    void setAuditionTrack(const juce::String& trackId);
    // Whether a track is heard at all.  Pure, and public so a check reads the
    // same rule the mixer applies.
    [[nodiscard]] static bool trackIsAudible(bool muted, bool solo, bool anySolo,
                                             bool referenceOnly, bool beingWorkedOn);
    // Widen the audition scope to every UTAU note in the song, which is what
    // an export needs: rendering is selection-driven, so exporting whatever
    // was last selected would write one phrase and silence elsewhere.
    // Returns how many notes are now in scope.
    int selectEveryUtauNote(const ProjectData& project);
    bool selectAllRenderedUtauNotes(const ProjectData& project);
    void setHifiganModelDirectory(const juce::File& directory);
    // The bundled file remains available to explicit resampler tracks. Inherited
    // tracks need a valid configured file or use HiFisampler.
    [[nodiscard]] static juce::File configuredUtauResampler(const juce::String& path);
    void applyUtauOutputPreferences(const juce::PropertySet& settings);
    [[nodiscard]] bool utauResamplerDisappeared() const;
    void setUtauResamplerFile(const juce::File& executable);
    void setUtauOutputDefaults(UtauOutputEngine engine, const juce::File& wavtool);
    [[nodiscard]] UtauOutputEngine currentUtauOutputEngine() const { return defaultUtauOutputEngine; }
    [[nodiscard]] juce::File currentUtauWavtoolFile() const { return utauWavtoolFile; }
    [[nodiscard]] juce::String outputEngineDisplayName(const TrackData& track) const;

    // Candidate for explicit external tracks with no per-track executable.
    [[nodiscard]] static juce::File bundledUtauResampler(
        const juce::File& executableDirectory);
    // Which of the two a caller's choice resolves to.
    [[nodiscard]] static juce::File resolveUtauResampler(
        const juce::String& configured, const juce::File& executableDirectory);

    // External candidate only. Check currentUtauOutputEngine for the active default.
    [[nodiscard]] juce::File diagnosticUtauResamplerFile() const
    {
        return utauResamplerFile;
    }
    [[nodiscard]] juce::File currentUtauResamplerFile() const
    {
        return utauResamplerFile;
    }
    void setInferenceConfiguration(backend::InferenceBackend inference, int deviceIndex);
    [[nodiscard]] std::optional<double> probeDuration(const juce::File& file);
    bool setAuditionFile(const juce::File& file);
    void clearAuditionFile();

    void play();
    void stop();
    void setPosition(double seconds);
    [[nodiscard]] double position() const;
    [[nodiscard]] float trackPeak(const juce::String& trackId) const;
    [[nodiscard]] std::optional<double> renderProgress() const;
    // Playback only waits for current audio near the transport. Export still
    // waits for renderProgress() to finish over the complete requested scope.
    [[nodiscard]] bool playbackNeedsRender(double lookAheadSeconds = 0.75) const;
    [[nodiscard]] bool hasPlayableRenderedAudio() const;
    [[nodiscard]] bool hasCurrentRenderedAudio() const;
    bool rewindToFirstPlayableRenderedAudio(double leadInSeconds = 0.03);
    [[nodiscard]] juce::String activeRenderBackends() const;
    [[nodiscard]] juce::String activeRenderWarnings() const;
    // Which edits the tracks carry that their selected render backend cannot
    // honour.  Editing is unified across UTAU/Melodyne/native, so a feature is
    // never hidden while editing; this is where the difference finally shows,
    // as a warning naming the unrenderable edit rather than a silent drop.
    // Pure and static so the offline check and the UI read the same rule.
    [[nodiscard]] static juce::StringArray renderCapabilityWarnings(
        const ProjectData& project, UtauOutputEngine defaultEngine = UtauOutputEngine::resampler);
    // trackId exports that track alone, for one file per track; empty
    // exports the mix.  Whether a track sounds at all is still decided by
    // mute and solo, exactly as in playback.
    // fromSeconds/toSeconds write only that stretch of the timeline; a range
    // that is not longer than nothing writes the whole song.
    // Whether a clip meets that neighbour at a Melodyne pitch join: the two
    // butt up in time and the notes on either side say they are joined.  The
    // mixer crossfades such a seam, and the neural decoder is told not to fade
    // its own edge into it as well.  Pure, and public so the offline check
    // reads the same rule the mixer and the renderer do.
    [[nodiscard]] static bool clipsJoinAt(const ClipData& clip,
                                          const ClipData& neighbour, bool asNext);

    // The chains stretchSpliceThenPitch decodes in one pass each: runs of two
    // or more clips joined by Melodyne pitch joins over one continuous stretch
    // of one recording.  Clips are given in start order; each chain comes back
    // in playing order.  Pure, and public so a check reads the same rule the
    // engine groups by.
    [[nodiscard]] static std::vector<std::vector<const ClipData*>> glideChains(
        const std::vector<const ClipData*>& orderedClips);

    // The single request covering one such chain: the clips' time maps laid
    // end to end, and one pitch line whose every seam is glided out of the
    // previous clip's tail.  Public for the same reason.
    [[nodiscard]] static backend::Mld5FileRenderRequest mergedRequestFor(
        const std::vector<const ClipData*>& group, const TrackData& track,
        const juce::File& hifiganModelDirectory,
        const backend::OrtExecutionConfig& inference,
        std::optional<bool> legacyUvCarrier = {}, bool skipSharedPitch = false,
        const SharedPitchLines* sharedLines = nullptr);

    // Bench-only explicit overrides. Without these, project noise protection
    // selects its compatible carrier/decoder policy. Set on a fresh engine before
    // first syncProject; these options are never saved track state or UI settings.
    void setDiagnosticNsfRendering(bool incrementalRender, bool legacyUvCarrier = false,
                                   bool skipSharedPitch = false)
    {
        diagnosticNsfIncrementalRender = incrementalRender;
        diagnosticLegacyUvCarrier = legacyUvCarrier;
        diagnosticSkipSharedPitch = skipSharedPitch;
    }

    // Fresh-engine wire-PIT ablation only; the score and sampled curve remain
    // intact. False removes continuous callbacks from queued voicebank notes.
    void setDiagnosticNativeSeamTrace(NativeSeamTrace* trace) { seamTrace=trace; }
    void setDiagnosticUtauTimelinePitch(bool enabled) { diagnosticUtauTimelinePitch = enabled; }
    void setDiagnosticUtauOwnPitch(bool enabled) { diagnosticUtauOwnPitch = enabled; }
    void setDiagnosticUtauNominalBridge(bool enabled) { diagnosticUtauNominalBridge = enabled; }

    // How many phrases the last sync decided to decode in one pass.
    struct VirtualRenderTrace {juce::String id;double from,to;std::vector<float> targetMidi;std::size_t sources;};
    [[nodiscard]] std::vector<VirtualRenderTrace> diagnosticVirtualTargets() const {const juce::ScopedReadLock guard(renderLock);return virtualRenderTraces;}
    [[nodiscard]] int diagnosticMergedPhraseCount() const;
    [[nodiscard]] std::uint64_t diagnosticScheduledVirtualRenders() const { return scheduledVirtualRenders.load(); }
    [[nodiscard]] std::uint64_t diagnosticScheduledNsfUtauRenders() const { return scheduledNsfUtauRenders.load(); }
    [[nodiscard]] double diagnosticRenderPriorityPosition() const
    { return renderService.playbackPriorityPosition(); }

    // Bank-independent pitch plan shared by host packet generation and display.
    // OWN/auto arithmetic is pure; explicit graph resolution currently delegates
    // to the model's existing track-capability resolver. Samples retain cents
    // directly, with no MIDI round-trip quantization.
    struct ProjectedNotePitch
    {
        juce::String noteId;
        double absoluteStartSeconds = 0.0, durationSeconds = 0.0;
        float midiNote = 60.0f;
        double supportStartSeconds = 0.0, supportEndSeconds = 0.0; // absolute
        std::vector<backend::UtauPitchPoint> sampledLocalCents;
        std::function<float(double)> continuousLocalCents; // local seconds
        std::optional<double> ustTakeoverSeconds; // absolute start of a later UST bend on this note
        std::optional<std::pair<double,double>> implicitHandleSpan; // local, empty if covered by a neighbouring bend
    };
    [[nodiscard]] static std::vector<ProjectedNotePitch> projectTrackNotePitch(
        const TrackData&, const std::vector<NativeConnection>&);

    // The per-frame target MIDI the native render request would carry for one
    // clip, so the automatic pitch-seam S-transition can be tested without the
    // ONNX model.  Empty when the indices are out of range.
    [[nodiscard]] static std::vector<float> diagnosticNativeTargetMidi(
        const ProjectData& project, int trackIndex, int clipIndex);
    [[nodiscard]] static backend::Mld5FileRenderRequest diagnosticNativeRequest(const ClipData& clip,const TrackData& track);

    // The rendered UTAU notes, as peaks to draw.  Shared and immutable, so the
    // roll can hold one while a render replaces it.  Only notes whose audio is
    // ready are in it; whether the note has since been edited is answered by
    // comparing renderHash against the note as it now stands.
    [[nodiscard]] std::shared_ptr<const std::vector<UtauNoteWaveform>>
        utauNoteWaveforms() const;

    // Re-measure which rendered notes are available.  Cheap -- it copies
    // peaks already computed -- and called from the window's timer, which
    // is where a render finishing is noticed.
    void refreshUtauWaveforms();
    void refreshNativeWaveforms();
    [[nodiscard]] std::shared_ptr<const std::vector<NativeRenderedWaveform>> nativeClipWaveforms() const;
    [[nodiscard]] static std::uint64_t nativeClipWaveformHash(const ClipData&, const TrackData&,
                                                               const SharedPitchLines* preparedLines = nullptr);

    // The note as the render cache sees it, in one number: two notes with the
    // same value render the same audio.  Public because the roll asks it of a
    // note under a drawn waveform, to find out whether it is still the note
    // that produced it.
    [[nodiscard]] static std::uint64_t utauNoteRenderHash(const NoteData& note);
    // Everything utauNoteRenderHash covers except the amplitude envelope: what
    // says two notes would be sung the same way, however loud each is.
    [[nodiscard]] static std::uint64_t utauNoteAudioHash(const NoteData& note);
    [[nodiscard]] static std::uint64_t utauNotePhonemeHash(const NoteData& note);
    [[nodiscard]] static std::uint64_t utauPhonemeMixContextHash(const TrackData& track);
    // The notes one UTAU clip is sent to the renderer as, pitch curves and all,
    // for a check to read what will actually be sung.  Given a selection, only
    // those notes, sent as a render of that selection sends them.
    [[nodiscard]] static std::vector<backend::UtauNoteRenderSpec> diagnosticUtauRequestNotes(
        const ProjectData& project, const juce::String& clipId,
        const std::vector<juce::String>& selection = {});
    // Effective curves shared by playback and DS retake conditioning.
    [[nodiscard]] static std::vector<backend::UtauNoteRenderSpec> utauRequestNotesForClip(
        const ProjectData& project, const juce::String& clipId);
    [[nodiscard]] static backend::RequestedVoicebankFamily diagnosticUtauRequestedFamily(
        const ProjectData& project, const juce::String& clipId);
    [[nodiscard]] static std::string diagnosticUtauRenderKey(
        const ProjectData& project, const juce::String& clipId,
        UtauOutputEngine defaultEngine = UtauOutputEngine::resampler,
        const juce::File& resampler = {}, const juce::File& wavtool = {});

    // An offline session owns its render queue, scope and engine settings.
    // It never opens the output device or publishes to the preview transport.
    [[nodiscard]] std::unique_ptr<AudioEngine> createExportSession() const;
    bool exportWav(const juce::File& file, juce::String& error,
                   const juce::String& trackId = {},
                   double fromSeconds = 0.0, double toSeconds = 0.0,
                   WavExportOptions options = {});
    [[nodiscard]] double playbackSampleRate() const { return outputSampleRate.load(); }
    [[nodiscard]] bool isPlaying() const { return playing.load(); }
    [[nodiscard]] juce::AudioDeviceManager& devices() { return deviceManager; }
    bool ensureOutputDevice(juce::String& error);
    // Message thread only. A device can remain open after its stream has died.
    enum class OutputState { normal, reconnecting, failed };
    [[nodiscard]] OutputState pollPlaybackOutput();
    [[nodiscard]] bool outputReconnecting() const { return isPlaying() && outputWatch.attempts != 0; }
    void restoreDeviceState(juce::PropertiesFile& properties);
    void saveDeviceState(juce::PropertiesFile& properties) const;

private:
    NativeSeamTrace* seamTrace = nullptr; // Set before the isolated offline sync only.
    struct RenderedClip
    {
        std::vector<unsigned char> periodicFrames;
        double periodicFrameSeconds = 0., periodicOffsetSeconds = 0.;
        juce::AudioBuffer<float> buffer;
        double sampleRate = 0.0;
        double timelineOffsetSeconds = 0.0;
        int firstAudibleSample = 0;
        int lastAudibleSample = -1;
        juce::String backend;
        juce::String warning;
        std::atomic<bool> scheduled { false };
        std::atomic<bool> ready { false };
        std::atomic<bool> finished { false };
        std::atomic<float> progress { 0.0f };
        // Computed on the message thread with this immutable render key.
        bool preservesNativeSource = false;
        bool hasEmptyLyricPreview = false;
        // Absolute-timeline window normalization, applied at the mixer sample
        // instead of being baked ahead of fractional source reads.
        std::function<float(double)> contributionNormalization;
        // Under stretchSpliceThenPitch a whole glide chain is decoded in one
        // pass; this entry then holds the phrase, and each target is the span
        // belonging to one clip.  A target is filled the moment the phrase
        // arrives, or straight away if the cached phrase is already here.
        struct SliceTarget
        {
            std::shared_ptr<RenderedClip> clip;
            int startSample = 0;
            int sampleCount = 0;
            double timelineOffsetSeconds = 0;
            std::function<void(juce::AudioBuffer<float>&,double,double)> applyExpression;
            std::function<float(double)> contributionNormalization;
        };
        std::vector<SliceTarget> pendingSlices;
        juce::CriticalSection sliceLock;
        // Filled when a UTAU render lands, and read by the roll through the
        // snapshot below.  Guarded by sliceLock, which is already the lock
        // this entry uses for things a render thread writes and the message
        // thread reads.
        std::vector<UtauNoteWaveform> utauWaveforms;
        std::shared_ptr<const NativeRenderedPeaks> nativePeaks;
    };

    struct VirtualBinding { std::shared_ptr<const NativeVirtualConnectionPlan> plan; std::size_t index=0; bool processed=false; };
    // Built alongside the playback plan. All smooth clips on the same track
    // address one contiguous lane, with no string lookup in the mixer.
    struct OverlapFrame { float sum = 0; unsigned short count = 0; };
    struct OverlapLane
    {
        std::vector<OverlapFrame> frames;
        bool active = false;
    };
    static constexpr int exportBlockSize = 2048;
    int overlapBlockSize = exportBlockSize;
    struct MixBuffers
    {
        std::vector<OverlapLane> lanes;
        juce::AudioBuffer<float> scratch;
    };
    MixBuffers playbackBuffers;
    struct OfflineMix
    {
        std::string trackFilter;
        std::unordered_map<juce::AudioFormatReader*, std::unique_ptr<juce::AudioFormatReader>> readers;
    };
    bool mixBlock(const juce::AudioSourceChannelInfo&, juce::int64 start, int count, double rate,
                  MixBuffers&, float& limiterGain, OfflineMix* offline);
    struct LoadedClip
    {
        std::vector<NativeCrossfade> nativeCrossfades;
        std::vector<VirtualBinding> virtualBindings;
        bool virtualOnly=false;
        struct AssemblyView {std::shared_ptr<RenderedClip> state;double from;std::shared_ptr<const NativeVirtualConnectionPlan> plan;};
        std::vector<AssemblyView> assemblyViews;
        ClipData clip;
        std::string trackId;
        std::uint64_t nativeWaveformHash = 0;
        std::uint64_t phonemeMixContext = 0;
        bool smoothOverlaps = false;
        std::size_t overlapLane = 0;
        bool diffSinger = false;
        bool accompaniment = false;
        float trackGain = 1.0f;
        float trackPan = 0.0f;
        std::shared_ptr<std::atomic<float>> meter;
        std::shared_ptr<RenderedClip> rendered;
        std::shared_ptr<RenderedClip> fallbackRendered;
        std::shared_ptr<juce::AudioFormatReader> reader;
        juce::File readerFile;
    };

    static float fadeEnvelope(const ClipData& clip, double localSeconds);
    static bool virtualCovered(const LoadedClip& loaded,double absolute)
    {
        for(const auto& binding:loaded.virtualBindings)
        {if(binding.processed) continue; const auto& m=binding.plan->members[binding.index];if(absolute>=m.from&&absolute<m.to)return true;}
        return false;
    }
    static float processedOwnerWeight(const LoadedClip& loaded,double absolute);
    juce::String virtualGroupWarning;
    std::vector<VirtualRenderTrace> virtualRenderTraces;
    using ClipList = std::vector<std::unique_ptr<LoadedClip>>;
    static void prepareMixBuffers(MixBuffers&, const ClipList&, int blockSize, double sampleRate);
    using MeterMap = std::unordered_map<std::string, std::shared_ptr<std::atomic<float>>>;
    void rebuildLoadedClips(const ProjectData& project, bool forExport, ClipList& nextClips, MeterMap& nextMeters);
    [[nodiscard]] bool pendingAudioInRange(double start, double end) const; // playbackLock held

    juce::AudioFormatManager formatManager;
    struct WcsRecoveries;
    std::unique_ptr<WcsRecoveries> wcsRecoveries;
    void prepareWcsRecoveries(const ProjectData&, bool forExport);
    bool isolatedExport = false; // one-shot queue, never used for device playback
    backend::RenderService renderService;
    std::optional<bool> diagnosticNsfIncrementalRender;
    std::optional<bool> diagnosticLegacyUvCarrier;
    std::optional<bool> diagnosticSkipSharedPitch;
    bool diagnosticUtauTimelinePitch = true;
    std::optional<bool> diagnosticUtauOwnPitch;
    std::optional<bool> diagnosticUtauNominalBridge;
    juce::AudioDeviceManager deviceManager;
    juce::AudioSourcePlayer sourcePlayer;
    // Only these counts and the negotiated block period cross the callback boundary.
    std::atomic<unsigned> outputPulls { 0 }, mediaWaits { 0 };
    std::atomic<double> blockPeriodMs { 0.0 };
    struct OutputWatch
    {
        unsigned pulls = 0, waits = 0;
        juce::int64 sample = 0;
        double lastPullMs = 0, lastAdvanceMs = 0;
        int attempts = 0;
    } outputWatch;
    std::optional<juce::AudioDeviceManager::AudioDeviceSetup> lastOutputSetup;
    juce::String lastOutputType;
    bool hasOutputDevice() const;
    bool reopenOutputDevice(juce::String& error);
    void resetOutputWatch(int attempts);
    friend bool playbackRecoverySmoke(const juce::File&, const juce::File&);
    mutable juce::ReadWriteLock renderLock;
    // Control readers use renderLock. The audio callback takes playbackLock
    // only. Publication takes both, always in that order, and swaps ownership.
    mutable juce::ReadWriteLock playbackLock;
    ClipList loadedClips;
    MeterMap trackMeters;
    bool playbackWaiting = false;
    WavExportComponent playbackComponent = WavExportComponent::full;
    friend bool projectSharingSmoke(const juce::File&);
    std::unordered_map<std::string, std::shared_ptr<RenderedClip>> renderCache;
    std::unordered_map<std::string, std::shared_ptr<RenderedClip>> playbackFallbackByClip;
    struct DiffSingerPlaybackHistory
    {
        std::string contextKey;
        std::vector<std::shared_ptr<RenderedClip>> renders;
    };
    std::unordered_map<std::string, DiffSingerPlaybackHistory> diffSingerPlaybackHistory;
    bool renderedHistoryPlayback = false;
    std::shared_ptr<RenderedClip> diffSingerHistoryAudio(const std::string& clipId, double clipStart);
    WavExportComponent renderComponent = WavExportComponent::full;
    juce::String componentExportError;
    std::unordered_set<std::string> utauRenderNoteSelection;
    std::uint64_t utauRenderRequestGeneration = 0;
    std::atomic<std::uint64_t> scheduledNsfUtauRenders { 0 };
    std::atomic<std::uint64_t> scheduledVirtualRenders { 0 };
    std::unordered_map<std::string, std::string> voicebankRenderStamps;
    // The track being worked on, for the material-track rule above.
    juce::String auditionTrackId;
    std::unordered_set<std::string> utauRenderedNoteHistory;
    juce::File hifiganModelDirectory;
    juce::File utauResamplerFile, utauWavtoolFile;
    UtauOutputEngine defaultUtauOutputEngine = UtauOutputEngine::pcNsfHifigan;
    void configureUtauOutput(const juce::File& configured, UtauOutputEngine requested, const juce::File& wavtool);
    // Rebuilt whenever a UTAU render lands or the project is synced, and
    // handed out by pointer so a paint never walks a vector being rewritten.
    std::shared_ptr<const std::vector<UtauNoteWaveform>> utauWaveformSnapshot;
    mutable juce::CriticalSection utauWaveformLock;
    // The window asks thirty times a second whether the peaks have changed,
    // and rebuilding the snapshot copies every note's buckets.  Bumped when a
    // render lands or the clips are rebuilt; compared before doing the work.
    std::shared_ptr<std::atomic<std::uint64_t>> utauWaveformGeneration
        = std::make_shared<std::atomic<std::uint64_t>>(0);
    std::uint64_t utauWaveformSnapshotGeneration = 0;
    void refreshUtauWaveformSnapshot();
    std::shared_ptr<const std::vector<NativeRenderedWaveform>> nativeWaveformSnapshot;
    mutable juce::CriticalSection nativeWaveformLock;
    std::shared_ptr<std::atomic<std::uint64_t>> nativeWaveformGeneration
        = std::make_shared<std::atomic<std::uint64_t>>(0);
    std::uint64_t nativeWaveformSnapshotGeneration = 0;
    backend::OrtExecutionConfig inferenceConfiguration;
    std::shared_ptr<juce::AudioFormatReader> auditionReader;
    juce::AudioBuffer<float> auditionScratch;
    std::atomic<bool> auditionMode { false };
    std::atomic<bool> playing { false };
    std::atomic<juce::int64> timelineSample { 0 };
    // Where the project was left standing while a sample is being auditioned.
    // Auditioning plays a file on its own timeline from zero, and without
    // somewhere to put it the project's own position was simply lost.
    std::atomic<juce::int64> projectTimelineSample { 0 };
    // Where this run of playback ends, or zero for the end of the piece.
    // Playing a selection should finish with the selection.
    std::atomic<double> playUntilSeconds { 0.0 };
    std::atomic<double> outputSampleRate { 48'000.0 };
    std::atomic<double> projectDurationSeconds { 0.0 };
    std::atomic<float> masterLimiterGain { 1.0f };
};
}
