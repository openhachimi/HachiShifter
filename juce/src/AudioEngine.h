#pragma once

#include "ProjectModel.h"
#include "RenderedWaveformPeaks.h"
#include "WavExportOptions.h"
#include "backend/RenderService.h"
#include <juce_audio_utils/juce_audio_utils.h>
#include <atomic>
#include <map>
#include <memory>
#include <optional>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <unordered_set>

namespace hachi
{
struct NativeVirtualConnectionPlan;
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
    // The prefix and vowel share only the measured post-mix seam. Keep their
    // pre-envelope peaks independent for gestures and the amplitude lane.
    struct PrefixMix {
        double from=0.,duration=0.;
        std::vector<float> minima,maxima;
    };
    std::shared_ptr<const PrefixMix> prefixMix;
};

// Optional cancel/progress channel for a queued export. Both callbacks are
// optional: a caller with no way to cancel passes nothing and still gets the
// queueing behaviour. At namespace scope because a nested struct cannot carry
// a default member initializer while its enclosing class is still incomplete.
struct ExportWait
{
    std::function<bool()> cancelled;      // null: never cancelled
    std::function<void(double)> waited;   // waited seconds; null: unreported
    // The preparation generation this export was built from. Zero means
    // "whatever is current when exportWav is entered". A non-zero value ties
    // the export to the snapshot the caller asked for: preparation may coalesce
    // past it, but never before it.
    std::uint64_t generation = 0;
    // Whether `cancelled` is also consulted while the file is being mixed, not
    // only while waiting for preparation. Off by default: every existing caller
    // keeps the historic "a write that has started finishes" behaviour, and only
    // the window's writer opts in, so a cancelled export never leaves a file.
    bool cancelDuringWrite = false;
};

class AudioEngine final : public juce::AudioSource, public juce::ChangeBroadcaster
{
public:
    // Offline callers can render/export without opening an OS audio device.
    explicit AudioEngine(bool initialiseOutputDevice = true);
    ~AudioEngine() override;

    void prepareToPlay(int samplesPerBlockExpected, double sampleRate) override;
    void releaseResources() override;
    void getNextAudioBlock(const juce::AudioSourceChannelInfo& bufferToFill) override;

    // Exact, synchronous preparation for CLI/offline callers. GUI edits use the
    // coalescing API below; both run the same preparation/cache/render authority.
    void syncProject(const ProjectData& project, bool diffSingerExport = false,
                     WavExportComponent component = WavExportComponent::full);
    // Returns the preparation generation this call asked for, so a caller (an
    // export) can wait for exactly that snapshot instead of polling a boolean.
    // Zero means the engine is stopping and nothing was queued.
    std::uint64_t syncProjectAsync(ProjectData project, bool diffSingerExport = false,
                                   WavExportComponent component = WavExportComponent::full);
    std::uint64_t queueSnapshot(std::shared_ptr<const ProjectData>,bool exportMode,
                                WavExportComponent component=WavExportComponent::full,std::uint64_t document=0);
    void updateTrackMix(const ProjectData&,std::uint64_t document);
    void previewTrackFader(const juce::String& id,bool pan,float value,std::uint64_t document);
    struct NativeUpdateReport {unsigned submitted=0,reused=0,skippedAssemblies=0,bridged=0;};
    NativeUpdateReport diagnosticNativeUpdate()const {const juce::ScopedReadLock lock(renderLock);return lastNativeUpdate;}
    void diagnosticHoldRenderQueue(bool hold);
    [[nodiscard]] bool preparationPending() const
    { return completedPreparation.load(std::memory_order_acquire) < requestedPreparation.load(std::memory_order_acquire); }
    [[nodiscard]] std::uint64_t completedPreparationGeneration() const
    { return completedPreparation.load(std::memory_order_acquire); }
    [[nodiscard]] unsigned diagnosticReusedPreparationTracks() const { return reusedPreparationTracks.load(); }
    [[nodiscard]] unsigned diagnosticBuiltPreparationTracks() const { return builtPreparationTracks.load(); }
    [[nodiscard]] static juce::String componentExportIssue(const ProjectData& project,
        const juce::File& engine, const juce::String& trackId = {},
        const std::vector<juce::String>& noteIds = {}, juce::Range<double> range = {},
        const juce::String& auditionTrack = {},
        UtauOutputEngine defaultEngine = UtauOutputEngine::resampler);
    // Stop at this point in the piece rather than at its end.  Zero clears it.
    // Re-armed on every start, so it cannot outlive the run it was set for.
    void setPlayUntil(double seconds);
    void setUtauRenderNoteSelection(const std::vector<juce::String>& noteIds);
    // At the next graph publication ordinary playback monitors either the
    // focused material track alone or the non-material tracks together.
    void setAuditionTrack(const juce::String& trackId);
    // Local Editing Mix is a separate explicit transport. Preparing the track
    // or moving the fader cannot change ordinary playback/export. On track ID
    // changes, resubmit the project through the usual preparation entry point.
    void setEditingMixTrack(const juce::String& trackId);
    void setEditingMixPosition(float position01) noexcept;
    [[nodiscard]] bool playEditingMix();
    // Whether a track is heard at all.  Pure, and public so a check reads the
    // same rule the mixer applies.
    [[nodiscard]] static bool trackIsAudible(bool muted, bool solo, bool anySolo,
                                             bool referenceOnly, bool beingWorkedOn);
    // Widen the audition scope to every UTAU note in the song, which is what
    // an export needs: rendering is selection-driven, so exporting whatever
    // was last selected would write one phrase and silence elsewhere.
    // Returns how many notes are now in scope.
    int selectEveryUtauNote(const ProjectData& project);
    bool selectAllRenderedUtauNotes(const ProjectData* score=nullptr);
    void setHifiganModelDirectory(const juce::File& directory);
    // Naming no resampler, or one that is not there, falls back to an engine
    // shipped beside the application.  This lives here rather than in the
    // window because the window is not the only thing that renders: the
    // headless MCP server drives the same engine and had no way to find it.
    void setUtauResamplerFile(const juce::File& executable);
    static juce::File configuredUtauResampler(const juce::String&);
    void applyUtauOutputPreferences(const juce::PropertySet&);
    bool utauResamplerDisappeared() const;
    void setUtauOutputDefaults(UtauOutputEngine engine, const juce::File& wavtool);
    [[nodiscard]] UtauOutputEngine currentUtauOutputEngine() const { return defaultUtauOutputEngine; }
    [[nodiscard]] juce::File currentUtauWavtoolFile() const { return utauWavtoolFile; }
    [[nodiscard]] juce::String outputEngineDisplayName(const TrackData& track) const;

    // What that falls back to: engines\WCSNDM.exe or WCSNDM.exe beside the
    // running executable, and nothing if neither is there.  Pure, and public
    // so a check reads the same rule the engine resolves by.
    [[nodiscard]] static juce::File bundledUtauResampler(
        const juce::File& executableDirectory);
    // Which of the two a caller's choice resolves to.
    [[nodiscard]] static juce::File resolveUtauResampler(
        const juce::String& configured, const juce::File& executableDirectory);

    // Which engine this instance would actually drive.  The rule above is
    // pure and testable on its own, but a rule nobody calls is worth nothing:
    // this reports what the real constructor and the real setter settled on,
    // for the running executable's own location.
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
    // Derived negative head support for explicit score-aligned native material.
    // Musical beat zero is unchanged; playback/export may include this preroll.
    [[nodiscard]] double nativeScorePrerollStart() const { return nativeScorePrerollStartSeconds.load(); }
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
    void setDiagnosticUtauTimelinePitch(bool enabled) { diagnosticUtauTimelinePitch = enabled; }
    void setDiagnosticUtauOwnPitch(bool enabled) { diagnosticUtauOwnPitch = enabled; }
    void setDiagnosticUtauNominalBridge(bool enabled) { diagnosticUtauNominalBridge = enabled; }

    // How many phrases the last sync decided to decode in one pass.
    [[nodiscard]] int diagnosticMergedPhraseCount() const;
    [[nodiscard]] juce::var diagnosticMld5SourceSessions() const;
    [[nodiscard]] std::optional<std::uint64_t> diagnosticLoadedNativeWaveformHash(const juce::String& clipId) const;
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
        std::optional<double> ustTakeoverSeconds; // absolute onset of the next imported Mode 2 bend
        std::optional<std::pair<double,double>> implicitHandleSpan;
        std::vector<backend::UtauPitchPoint> sampledLocalCents;
        std::function<float(double)> continuousLocalCents; // local seconds
    };
    [[nodiscard]] static std::vector<ProjectedNotePitch> projectTrackNotePitch(
        const TrackData&, const std::vector<NativeConnection>&);

    // The per-frame target MIDI the native render request would carry for one
    // clip, so the automatic pitch-seam S-transition can be tested without the
    // ONNX model.  Empty when the indices are out of range.
    [[nodiscard]] static std::vector<float> diagnosticNativeTargetMidi(
        const ProjectData& project, int trackIndex, int clipIndex);
    // Actual prepared physical-owner request, selected by unique stable note ID.
    // Samples are {absolute timeline seconds, target MIDI}; zero retains UV.
    // Includes part expansion/audio-bound normalization and physical overlap
    // authority, but no media IO/NN. Empty for invalid routes or missing/ambiguous IDs.
    // Unlike the legacy index helper above, timestamps describe the expanded owner.
    [[nodiscard]] static std::vector<std::pair<double,float>> diagnosticPreparedNativeTargetMidi(
        const ProjectData& project, const juce::String& noteId);
    // Same authority as above, prepared ONCE for every native owner. Key = owner
    // note ID; value = that owner's whole request in absolute seconds plus the
    // note's own expanded nominal span. Diagnostic only.
    // noteIds are the notes this owner actually rendered. Auditing must use
    // this list: matching note-to-owner by clip-id strings breaks once clips
    // are part-expanded, because the ids the renderer holds differ from the
    // expanded view's ids (that mismatch silently attributed frames to a
    // neighbouring owner and under-counted them).
    struct PreparedOwnerTargets { juce::String trackId, ownerId; std::vector<juce::String> noteIds; std::vector<std::pair<double,float>> frames; };
    [[nodiscard]] static std::vector<PreparedOwnerTargets> diagnosticPreparedNativeTargetsAll(const ProjectData& project, juce::String& error);
    [[nodiscard]] static backend::Mld5FileRenderRequest diagnosticNativeRequest(const ClipData& clip,const TrackData& track);

    // The rendered UTAU notes, as peaks to draw.  Shared and immutable, so the
    // roll can hold one while a render replaces it.  Only notes whose audio is
    // ready are in it; whether the note has since been edited is answered by
    // comparing renderHash against the note as it now stands.
    [[nodiscard]] std::shared_ptr<const std::vector<UtauNoteWaveform>>
        utauNoteWaveforms() const;
    void expectWaveformDocument(std::uint64_t document);

    // Re-measure which rendered notes are available.  Cheap -- it copies
    // peaks already computed -- and called from the window's timer, which
    // is where a render finishing is noticed.
    void refreshUtauWaveforms();
    void refreshNativeWaveforms();
    // Tell the waveform rebuild which part of the song the editor is showing.
    // Visible clips are remeasured before the rest; the ordering never changes
    // what is measured, only when.  Main's 30 Hz tick calls this every frame.
    void prioritiseNativeWaveformRefresh(double fromSeconds,double toSeconds);
    // True while a re-render is still being measured, i.e. the displayed
    // waveform of some clip belongs to the previous render.
    [[nodiscard]] bool nativeWaveformRefreshPending() const;
    // The same fact with the numbers the rebuilt snapshot already knows. This is
    // a WAVEFORM measurement, not an audio render: a panel that says "pre-
    // rendering" while it waits for it is describing the wrong operation, so the
    // counts are exposed here for a banner that names the real one.
    // Message thread only (it reads the job the tick advances).
    struct NativeWaveformRefreshStatus
    {
        bool pending = false;
        int settled = 0;      // clips whose peaks are already final
        int total = 0;        // clips this rebuild covers
        double elapsedMs = 0.0;
        double maxSliceMs = 0.0;
        int slices = 0;
    };
    [[nodiscard]] NativeWaveformRefreshStatus nativeWaveformRefreshStatus() const;
    [[nodiscard]] std::shared_ptr<const std::vector<NativeRenderedWaveform>> nativeClipWaveforms() const;
    // Virtual groups change the rendered audio without touching the clip, so
    // the drawn waveform must follow them too. Callers that know the project
    // pass its groups; passing none keeps the plain per-clip identity.
    [[nodiscard]] static std::uint64_t nativeClipWaveformHash(const ClipData&, const TrackData&,
        const std::vector<NativeVirtualGroup>* virtualGroups = nullptr);
    // Synthetic/offline equivalence probe for operation-local preparation only.
    // Creates fresh contexts each call; no engine, playback or persistent cache.
    [[nodiscard]] static juce::var diagnosticNativePreparation(const TrackData&,
        const std::vector<NativeVirtualGroup>&);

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

    // An export that arrives while the song's audio is still being prepared is
    // QUEUED, not refused: it waits for a completed preparation generation (the
    // one current at entry) and then exports that finished snapshot. The wait
    // is a condition-variable wait on the completion signal -- preparationMutex
    // is never held across it, and once it is taken the published snapshot is
    // complete, so a half-prepared project is never read and two generations
    // are never mixed. HACHI_EXPORT_PREP_QUEUE=0 restores the old immediate
    // refusal (still needed by diagnostics that assert the refusal exists).
    [[nodiscard]] std::unique_ptr<AudioEngine> createExportSession() const;
    bool exportWav(const juce::File& file, juce::String& error,
                   const juce::String& trackId = {},
                   double fromSeconds = 0.0, double toSeconds = 0.0,
                   WavExportOptions options = {}, ExportWait wait = {});
    [[nodiscard]] static bool exportQueuesForPreparation();
    // Stop the preparation pass that is in flight. The request is handed to the
    // owned preparation thread (never blocking the message thread) and that
    // thread, in turn, drains the render workers and settles every clip the
    // cancelled pass left unfinished, so "preparing" cannot outlive the cancel.
    // It returns false when nothing was in flight, so a stale click is a no-op.
    bool cancelPreparationAsync();
    // The generation whose preparation was cancelled, or zero. A caller reads it
    // to tell "finished" from "the user stopped it".
    [[nodiscard]] std::uint64_t cancelledPreparationGeneration() const
    { return cancelledPreparation.load(std::memory_order_acquire); }
    [[nodiscard]] std::uint64_t requestedPreparationGeneration() const
    { return requestedPreparation.load(std::memory_order_acquire); }
    [[nodiscard]] std::optional<float> diagnosticNativeSourceEdgeGain(const juce::String& clipId,double localSeconds) const;
    [[nodiscard]] std::vector<std::pair<double,int>> diagnosticInstallAllMld5HandoverSupport();
    int diagnosticInstallMld5HandoverSupport(const juce::String& outgoing,const juce::String& bridge,const juce::String& incoming,double at);
    bool diagnosticInstallMld5PhasePair(const juce::String& left,const juce::String& right,double from,double to);
    // Diagnostic: publish the measured leading silence of an owner as a bounded
    // hold on its incoming handover. Both sides read the same snapshot.
    void publishOwnerHandoverHold(const void* renderedKey,const std::vector<float>& rmsFrames,float meanRms);
    [[nodiscard]] std::vector<unsigned char> diagnosticPeriodicOwnerWindow(const juce::String& clipId,double start,int samples) const;
    [[nodiscard]] std::vector<float> diagnosticWeightedOwnerWindow(const juce::String& clipId,double start,int samples,bool weighted=true) const;
    [[nodiscard]] std::optional<float> diagnosticRenderedOwnerRms(const juce::String& clipId,double fromLocal,double toLocal) const;
    // Offline diagnostic only: freeze native owner buffers before any mixer envelopes/pan.
    bool diagnosticDumpOwners(const juce::File& directory,const TrackData& sourceTrack,
                              const juce::File& project,juce::String& error) const;
    [[nodiscard]] double playbackSampleRate() const { return outputSampleRate.load(); }
    [[nodiscard]] bool isPlaying() const { return playing.load(); }
    [[nodiscard]] bool playingProject()const{return playing.load()&&!auditionMode.load()&&!offlineRendering.load();}
    [[nodiscard]] juce::AudioDeviceManager& devices() { return deviceManager; }
    bool ensureOutputDevice(juce::String& error);
    enum class OutputState { normal, reconnecting, failed };
    [[nodiscard]] OutputState pollPlaybackOutput();
    [[nodiscard]] bool outputReconnecting() const {return isPlaying()&&outputWatch.attempts!=0;}
    void restoreDeviceState(juce::PropertiesFile& properties);
    void saveDeviceState(juce::PropertiesFile& properties) const;

private:
    struct RenderedClip
    {
        juce::AudioBuffer<float> buffer;
        double sampleRate = 0.0;
        double timelineOffsetSeconds = 0.0;
        // Published with the PCM; never read before ready acquire.
        std::vector<unsigned char> mld5PeriodicFrames;
        double mld5PeriodicFrameSeconds = 0.;
        int firstAudibleSample = 0;
        int lastAudibleSample = -1;
        // 5 ms RMS profile of THIS owner's rendered PCM plus its own mean, used
        // only for diagnostic equal-loudness crossfade compensation.
        std::vector<float> rmsFrames;
        float meanRms = 0.0f;
        // Measured leading silence of this owner's PCM (diagnostic placement).
        double leadSeconds = 0.0;
        juce::String backend;
        juce::String warning;
        std::atomic<bool> scheduled { false };
        std::atomic<bool> ready { false };
        std::atomic<bool> finished { false };
        std::atomic<float> progress { 0.0f };
        // Computed on the preparation lane with this immutable render key.
        bool preservesNativeSource = false;
        bool hasEmptyLyricPreview=false;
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
            std::function<float(double)> contributionNormalization;
        };
        std::vector<SliceTarget> pendingSlices;
        double assemblySliceRate=0.; // original source clock, not the resampled output
        juce::CriticalSection sliceLock;
        // Filled when a UTAU render lands, and read by the roll through the
        // snapshot below.  Guarded by sliceLock, which is already the lock
        // this entry uses for things a render thread writes and the message
        // thread reads.
        std::vector<UtauNoteWaveform> utauWaveforms;
        std::shared_ptr<const NativeRenderedPeaks> nativePeaks;
    };

    struct NativeSourceEdgeSpan
    {
        double begin=0,end=0;
        bool entryWindowActive=false,exitWindowActive=false;
        double entryFrom=0,entryTo=0,exitFrom=0,exitTo=0,termination=0;
    };
    // Render-only routing, never written into the score/graph. NSF/WORLD can
    // replace a member with one source assembly; MLD5 currently processes each
    // physical owner through its own real DSP and partitions those outputs.
    enum class NativeVirtualRoute { assemblyReplace, processedOwnerMix };
    struct NativeVirtualBinding
    {
        std::shared_ptr<const NativeVirtualConnectionPlan> plan;
        std::size_t member=0;
        NativeVirtualRoute route=NativeVirtualRoute::assemblyReplace;
        // Prepared off the audio thread; the PCM state owns no bindings.
        std::shared_ptr<const RenderedClip> incoming;
        double incomingStart=0.;
        std::size_t incomingMember=0;
    };
    struct MixValues {float volume=1.f,pan=0.f;bool audible=true;};
    struct LiveMix {
        std::atomic<float> volume{1.f},pan{0.f};std::atomic<bool> audible{true};
        // After publication only the audio callback accesses these copies.
        MixValues block,next;
    };
    std::atomic<std::uint64_t> mixSequence{0};
    std::vector<std::shared_ptr<LiveMix>> publishedMix;
    std::mutex liveMixMutex;
    std::uint64_t mixDocument=0;
    std::map<std::string,std::shared_ptr<LiveMix>> liveMix;
    struct LoadedClip
    {
        std::shared_ptr<LiveMix> mix;
        bool audible()const noexcept{return !mix||mix->audible.load(std::memory_order_relaxed);}
        ClipData clip;
        struct SpliceFade {double from,to,in,out;};
        std::vector<SpliceFade> spliceFades;
        bool rawSpliceEnvelope=false;
        bool preserveSourceDynamics=false; // Never re-level attacks or replace a silent render with dry audio.
        void prepareSpliceFades();
        std::vector<NativeVirtualBinding> virtualBindings;
        // Bounded diagnostic sidecar; absent during normal playback/export.
        struct PhaseTrialWindow
        {
            double start = 0.;
            std::vector<float> offsets48k;
            float fixedOffset48k = 0.f; // nonzero: offsets48k stores blend amounts
            std::vector<float> recovery48k; // optional shared gain delta for a certified overlap
        };
        std::vector<PhaseTrialWindow> phaseTrialWindows;
        struct HandoverTrial { double start=0.; int length=0; bool outgoing=false; };
        HandoverTrial handoverTrial;
        std::vector<NativeSourceEdgeSpan> sourceEdges; // ephemeral, never serialized or baked into render buffers
        // Diagnostic equal-power split at a zero-width touching join: both sides
        // meet at -3 dB so the summed power stays flat instead of dipping to zero.
        bool powerJoinIn = false, powerJoinOut = false;
        double powerJoinMs = 0.6;
        // Diagnostic post-roll: extra rendered samples past the authored end.
        // The author envelope stays identical up to durationSeconds; only this
        // tail is faded out inside the mixer.
        double tailReadSeconds = 0.0;
        std::string trackId;
        std::uint64_t nativeWaveformHash = 0;
        std::shared_ptr<const NativeRenderedPeaks> contributionPeaks; // control thread only
        const RenderedClip* contributionPeaksEntry=nullptr;
        bool smoothOverlaps = false;
        bool diffSinger = false;
        bool accompaniment = false;
        bool nativeScoreMaterial = false;
        bool suppressDryFallback = false; // raw PCM would bypass a native note mute
        // A monitor filter, independent of saved mute/solo and offline output.
        bool hiddenByMaterialAudition = false;
        bool audibleInBlock(bool offline, bool localMix) const noexcept
        {
            return (offline || localMix || !hiddenByMaterialAudition) && (!mix || mix->block.audible);
        }
        float trackGain = 1.0f;
        float trackPan = 0.0f;
        std::shared_ptr<std::atomic<float>> meter;
        std::shared_ptr<RenderedClip> rendered;
        std::shared_ptr<RenderedClip> fallbackRendered;
        // Playback only. Never used by the waveform, preparation or export APIs.
        juce::String previewIdentity;
        std::shared_ptr<const RenderedClip> previousPreview;
        std::uint64_t previewEpoch=0;
        int previewFade=-1;
        bool displaySliceOnly=false;
        std::shared_ptr<juce::AudioFormatReader> reader;
        juce::AudioBuffer<float> scratch;
        // Mixer block scratch. The overlap pass evaluates the author fade for
        // every smooth clip once per output sample; it parks the value (and
        // whether an explicit source/group route suppressed it) here so the mix
        // loop multiplies a prepared gain instead of re-evaluating four curves.
        // Audio thread only, sized to the device block length, never serialized.
        std::vector<float> blockEnvelopeScratch;
        std::vector<unsigned char> blockRouteScratch;
        int blockEnvelopeBegin = 0, blockEnvelopeEnd = 0;
        std::vector<float> blockGainScratch;
        // Slot in the published overlap-normalisation scratch; resolved by the
        // preparation lane so the audio thread never hashes this clip's track id.
        int overlapScratchIndex = -1;
    };

    struct PreparedTrack
    {
        juce::String dependencyKey;
        juce::String previewIdentity;
        backend::PlaybackRenderQueue::Placements placements;
        // Playback owns a fresh copy (and its own scratch). These templates are
        // never exposed to the callback or mutated by waveform refresh.
        std::vector<LoadedClip> clips;
        std::vector<std::pair<std::string, std::shared_ptr<RenderedClip>>> renders;
        juce::Array<juce::var> sourceTrace;
        juce::String warning;
    };
    std::unordered_map<std::string, PreparedTrack> preparedTracks; // preparationMutex
    std::atomic<unsigned> reusedPreparationTracks { 0 }, builtPreparationTracks { 0 };
    static float fadeEnvelope(const ClipData& clip, double localSeconds);
    static const NativeSourceEdgeSpan* sourceEdgeAt(const LoadedClip&,double localSeconds);
    static const NativeVirtualBinding* virtualBindingAt(const LoadedClip&,double localSeconds,
        double absoluteSeconds=std::numeric_limits<double>::quiet_NaN());
    // The route weight reads one diagnostic switch. Reading it from the
    // environment once per SAMPLE (as the per-sample weighting used to) costs
    // thousands of times more than the weighting itself, so the offline
    // waveform measurement hoists it into this context. The value cannot change
    // inside one snapshot, so the measured result is bit-identical.
    struct VirtualContributionContext
    {
        double leadShiftMs = 0.0;
        static VirtualContributionContext fromEnvironment();
    };
    static float virtualContribution(const LoadedClip&,double localSeconds,double absoluteSeconds,
        const VirtualContributionContext&);
    static float virtualContribution(const LoadedClip& loaded,double localSeconds,double absoluteSeconds);
    static float fadeEnvelope(const LoadedClip&,double localSeconds,
        double absoluteSeconds=std::numeric_limits<double>::quiet_NaN());
    juce::String nativeSourceEdgeError;
    struct PreparationRequest
    {
        std::shared_ptr<const ProjectData> project;
        bool diffSingerExport = false;
        WavExportComponent component = WavExportComponent::full;
        std::uint64_t generation = 0;
        // A cancel is a request like any other: it must wait for the pass in
        // front of it to leave the lane, and it must be able to supersede a
        // queued project request instead of queueing behind it.
        bool cancelOnly = false;
        std::uint64_t document=0;
    };
    void prepareProject(const PreparationRequest&);
    void preparationLoop();
    // Preparation thread only: drain the render workers and make every clip the
    // abandoned pass left unfinished terminal, so no "still preparing" state and
    // no half-published snapshot survives.
    void settleCancelledPreparation(std::uint64_t generation);
    // The export body proper: runs with the preparation lane pinned, so it can
    // only ever see the one published snapshot. Split out of exportWav so the
    // queued entry point and the legacy immediate-refusal entry point share
    // exactly one implementation of the pinned pass.
    bool exportWavPinned(std::unique_lock<std::mutex>& lane, const juce::File& file,
                         juce::String& error, const juce::String& trackId,
                         double fromSeconds, double toSeconds, WavExportOptions options,
                         const ExportWait* wait = nullptr);
    // Signalled whenever completedPreparation advances. Waiting on this leaves
    // preparationMutex untouched; it is the completion signal, not the lane.
    std::mutex preparationCompletionMutex;
    std::condition_variable preparationCompletion;
    bool rebuildLoadedClips(const ProjectData& project, bool diffSingerExport,
                            WavExportComponent component, std::uint64_t generation,std::uint64_t document);
    // Only preparation owns caches. Never take this potentially long-running
    // lane lock from a GUI settings setter, meter query or audio callback.
    mutable std::mutex preparationMutex;
    std::mutex preparationRequestMutex;
    std::condition_variable preparationChanged;
    std::optional<PreparationRequest> pendingPreparation;
    std::thread preparationThread;
    bool preparationStopping = false; // preparationRequestMutex
    std::atomic<std::uint64_t> requestedPreparation { 0 }, completedPreparation { 0 };
    // The generation the user stopped, or zero. Written by the preparation
    // thread when it settles a cancel, read by the window for its status line.
    std::atomic<std::uint64_t> cancelledPreparation { 0 };
    std::uint64_t settingsGeneration = 0; // renderLock; settings invalidate snapshots, not active playback
    std::uint64_t cacheInvalidationGeneration = 0; // renderLock; backend settings only
    std::uint64_t cacheSettingsGeneration = 0; // preparationMutex
    NativeUpdateReport lastNativeUpdate;
    std::atomic<std::uint64_t> previewEpoch{1};
    std::uint64_t publishedDocument=0;
    std::atomic<int> mergedPhraseCount { 0 };
    [[nodiscard]] bool pendingAudioInRange(double start, double end, bool localMix = false,
                                           float mixPosition = 0.f,bool useBlockMix=false) const; // renderLock held
    [[nodiscard]] float editingMixGain(const LoadedClip&, float position01) const noexcept; // renderLock held
    [[nodiscard]] bool startPlayback(bool localMix);
    static std::vector<LoadedClip> prepareEditingReference(const TrackData&, juce::AudioFormatManager&);
    // Preparation-lane template cache for at most one bounded reference. It is
    // never used by the regular render/waveform cache or its fallback readers.
    juce::String editingReferenceCacheKey;
    std::vector<LoadedClip> editingReferenceCache;

    juce::AudioFormatManager formatManager;
    backend::RenderService renderService;
    std::optional<bool> diagnosticNsfIncrementalRender;
    std::optional<bool> diagnosticLegacyUvCarrier;
    std::optional<bool> diagnosticSkipSharedPitch;
    bool diagnosticUtauTimelinePitch = true;
    std::optional<bool> diagnosticUtauOwnPitch;
    std::optional<bool> diagnosticUtauNominalBridge;
    juce::AudioDeviceManager deviceManager;
    juce::AudioSourcePlayer sourcePlayer;
    mutable juce::ReadWriteLock renderLock;
    std::vector<std::unique_ptr<LoadedClip>> loadedClips;
    // Extra dry reference only, never visible to global rendering/export.
    std::vector<LoadedClip> editingMixExtraClips; // renderLock
    std::string preparedEditingTrack, preparedEditingReference; // renderLock
    juce::String editingMixTrackId; // renderLock, requests next preparation
    std::atomic<float> editingMixPosition { .5f };
    std::atomic<bool> editingMixPlayback { false };
    std::atomic<float> editingMixLimiterGain { 1.f };
    bool lastLiveBlockWasEditingMix = false; // callback only
    std::unordered_map<std::string, std::shared_ptr<std::atomic<float>>> trackMeters;
    // Overlap-normalisation scratch, owned here so getNextAudioBlock reuses its
    // capacity instead of constructing two maps and zero-filling one vector per
    // track on every audio block. Slots are resolved once per publish by the
    // preparation lane, so the audio thread only fills and indexes: no
    // std::string hash, no map insert and no vector assignment per clip.
    // A track that left the project is absent from the rebuilt slot list, which
    // is the erase. Audio thread only; not guarded by renderLock.
    std::unordered_map<std::string, int> overlapScratchIndex; // preparation lane
    std::vector<std::vector<float>> overlapEnvelopeSumScratch;
    std::vector<std::vector<unsigned short>> overlapCountScratch;
    // The last block actually mixed for live playback. When a writer holds
    // renderLock the callback cannot read, and clearing the buffer would drop to
    // silence mid-phrase; repeating one block is a far smaller artefact.
    juce::AudioBuffer<float> lastLiveBlock;
    // Sample position of lastLiveBlock's first frame, so the repeat path only
    // fires for the block immediately preceding the one being requested.
    std::int64_t lastLiveBlockStart = 0;
    std::unordered_map<std::string, std::shared_ptr<RenderedClip>> renderCache;
    juce::Array<juce::var> mld5SourceSessionTrace; // final assignment plus rejected candidates, never hidden fallback
    std::unordered_map<std::string, std::shared_ptr<RenderedClip>> playbackFallbackByClip;
    std::string exportTrackFilter;
    WavExportComponent renderComponent = WavExportComponent::full;
    juce::String componentExportError;
    std::unordered_set<std::string> utauRenderNoteSelection;
    std::uint64_t utauRenderRequestGeneration = 0;
    std::atomic<std::uint64_t> scheduledNsfUtauRenders { 0 };
    std::unordered_map<std::string, std::string> voicebankRenderStamps;
    // The track being worked on, for the material-track rule above.
    juce::String auditionTrackId;
    std::unordered_set<std::string> utauRenderedNoteHistory;
    struct DiffSingerPlaybackHistory {
        std::string contextKey;
        std::vector<std::shared_ptr<RenderedClip>> renders;
    };
    using DsHistoryMap=std::unordered_map<std::string,DiffSingerPlaybackHistory>;
    DsHistoryMap diffSingerPlaybackHistory;
    bool renderedHistoryPlayback=false;
    static std::shared_ptr<RenderedClip> diffSingerHistoryAudio(DiffSingerPlaybackHistory&,double);
    friend bool runDsHistoryFixture();
    friend bool projectSharingSmoke(const juce::File&);
    juce::File hifiganModelDirectory;
    void configureUtauOutput(const juce::File&,UtauOutputEngine,const juce::File&);
    juce::File configuredResampler,utauResamplerFile, utauWavtoolFile;
    UtauOutputEngine defaultUtauOutputEngine = UtauOutputEngine::resampler;
    // Rebuilt whenever a UTAU render lands or the project is synced, and
    // handed out by pointer so a paint never walks a vector being rewritten.
    std::shared_ptr<const std::vector<UtauNoteWaveform>> utauWaveformSnapshot;
    std::optional<std::uint64_t> expectedWaveformDocument; // utauWaveformLock
    mutable juce::CriticalSection utauWaveformLock;
    // The window asks thirty times a second whether the peaks have changed,
    // and rebuilding the snapshot copies every note's buckets.  Bumped when a
    // render lands or the clips are rebuilt; compared before doing the work.
    std::atomic<std::uint64_t> utauWaveformGeneration { 0 };
    std::uint64_t utauWaveformSnapshotGeneration = 0;
    void refreshUtauWaveformSnapshot();
    struct ContributionPeakCache
    {
        std::weak_ptr<RenderedClip> entry;
        std::weak_ptr<const NativeRenderedPeaks> peaks;
    };
    std::unordered_map<std::uint64_t,ContributionPeakCache> contributionPeakCache;
    std::shared_ptr<const std::vector<NativeRenderedWaveform>> nativeWaveformSnapshot;
    mutable juce::CriticalSection nativeWaveformLock;
    std::shared_ptr<std::atomic<std::uint64_t>> nativeWaveformGeneration
        = std::make_shared<std::atomic<std::uint64_t>>(0);
    std::uint64_t nativeWaveformSnapshotGeneration = 0;
    // --- incremental native clip-waveform snapshot -------------------------
    // One re-render invalidates the displayed waveform of every clip it owns,
    // and rebuilding those measurements inside a single 30 Hz tick froze the
    // window for 2.56-3.40 s on the reference project: 1189 clips, 6.98 M
    // route-weighted samples, 99% of it inside the per-sample route weight.
    // The rebuild is now a job the 30 Hz tick advances by a bounded amount of
    // work (HACHI_NATIVE_WAVE_REFRESH_BUDGET_MS, default 12 ms), and the tick
    // never walks a clip's samples itself. Measurements are published while
    // they land, so the window keeps repainting and the visible region is
    // remeasured first.
    // HACHI_NATIVE_WAVE_REFRESH=0 restores the historic one-shot rebuild.
    struct NativeWaveformRefreshJob
    {
        struct Item
        {
            // Resolved once when the job starts, never inside the sample loop:
            // the assembly output a replaced member reads and where it starts.
            struct Assembly
            {
                std::shared_ptr<RenderedClip> output;
                double startSeconds = 0.0;
            };
            std::uint64_t hash = 0;
            std::size_t order = 0;      // position in loadedClips; publish order
            double clipStart = 0.0;
            double durationSeconds = 0.0;
            std::shared_ptr<RenderedClip> entry;
            // Copied out of the LoadedClip, so the probe that feeds the shared
            // route-weight functions is exactly the one they would see.
            std::vector<NativeVirtualBinding> bindings;
            std::vector<Assembly> assembly;      // parallel to bindings
            LoadedClip::HandoverTrial trial;
            // Filled in place, so one clip can stop and resume across ticks:
            // its weighted samples become peaks directly, with no composite
            // copy of the rendered buffer.
            std::shared_ptr<NativeRenderedPeaks> build;      // being written
            std::shared_ptr<const NativeRenderedPeaks> peaks; // published answer
            int cursor = 0;             // next sample this job still has to weigh
            bool started = false;
            bool ready = false;         // peaks were already known at capture
            bool writtenBack = false;   // peaks adopted by the LiveClip again
            bool visible = false;
        };
        std::uint64_t generation = 0;
        std::vector<Item> items;
        std::vector<std::size_t> work;      // indices still to measure; visible first
        std::size_t workIndex = 0;
        // The snapshot a consumer must keep showing for clips this job has not
        // remeasured yet, so nothing ever borrows the new identity for old PCM.
        std::vector<NativeRenderedWaveform> previous;
        bool publishedOnce = false;
        // Items whose peaks are final, and how many of those the last published
        // snapshot already carried: nothing is republished when nothing moved,
        // so an editor tick with no new measurement keeps the same pointer.
        int settled = 0;
        int publishedSettled = 0;
        double startedMs = 0.0;
        double captureMs = 0.0;
        double lastPublishMs = 0.0;
        double lastSliceMs = 0.0;
        double maxSliceMs = 0.0;
        int slices = 0;
        int publishes = 0;
        double computeMs = 0.0;
        double publishMs = 0.0;
        long long measuredSamples = 0;
        // Attribution carried by the historic one-shot trace, so the two paths
        // stay directly comparable in HACHI_WAVE_REFRESH_TRACE.
        int clipsSeen = 0, plain = 0, waiting = 0, skipped = 0, computed = 0, cached = 0;
        long long plainSamples = 0, mixSamples = 0, assemblySamples = 0;
        int maxClipSamples = 0;
        juce::String slowestClip;
    };
    std::unique_ptr<NativeWaveformRefreshJob> nativeWaveformJob; // message thread
    // Time span the editor currently shows, so the region the user is looking
    // at finishes first instead of waiting behind the whole project.
    std::pair<double,double> nativeWaveformPriorityRange { 0.0, -1.0 };
    std::atomic<bool> nativeWaveformPending { false };
    void refreshNativeWaveformsLegacy();
    void beginNativeWaveformRefresh(std::uint64_t generation);
    bool advanceNativeWaveformRefresh(double budgetMs);
    void publishNativeWaveformRefresh(bool complete);
    static bool nativeWaveformRefreshIncremental();
    static double nativeWaveformRefreshBudgetMs();
    static double nativeWaveformPublishIntervalMs();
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
    bool isolatedExport=false;
    bool hasOutputDevice() const;
    bool reopenOutputDevice(juce::String&);
    std::optional<juce::AudioDeviceManager::AudioDeviceSetup> lastOutputSetup;
    juce::String lastOutputType;
    std::atomic<unsigned> outputPulls{0},mediaWaits{0},outputAdvances{0},playGeneration{0};
    struct OutputWatch {
        unsigned pulls=0,waits=0,advances=0,generation=0;
        double lastPullMs=0,lastAdvanceMs=0;
        int attempts=0;
        enum class Action { normal, waiting, retry, fail };
        Action observe(double now,double period,unsigned callbacks,unsigned waiting,unsigned moved,unsigned run);
    } outputWatch;
    friend bool playbackRecoverySmoke(const juce::File&,const juce::File&);
    friend bool outputWatchFixture();
    // The device block length the preparation lane sizes its per-clip mixer
    // scratch for, so the first block after a publish never has to allocate.
    std::atomic<int> expectedBlockSamples { 512 };
    std::atomic<double> projectDurationSeconds { 0.0 };
    std::atomic<double> nativeScorePrerollStartSeconds { 0.0 };
    std::atomic<float> masterLimiterGain { 1.0f };
    std::atomic<bool> offlineRendering { false };
};
}
