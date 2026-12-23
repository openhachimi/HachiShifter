#pragma once
#include "NativeAutoMaterialIndex.h"
#include "backend/AnalysisService.h"

namespace hachi
{
// Explicit offline producer for a caller-supplied test score. It orchestrates
// existing import/selection/analysis/pitch-policy/save authorities; no alternate
// placer, analyser, glide algorithm or HJPX serializer exists here.
class NativeAutoMaterialProjectBuilder final
{
public:
    // Bumped whenever automatic material SEMANTICS change, so a stale lane or
    // whole-project report can never be reused across a policy change. The
    // quality2 identifies the existing consonant/elastic clock safety policy;
    // v9 = complete CV -> signed VC -> complete CV, including independent donor
    // recordings linked by exact raw C-phone correspondence and the actual right
    // CV clock. Never silently reuse v7 V-body or v8 own-donor-only results.
    // v10 additionally qualifies source PCM audibility and ranks actual usable
    // body duration asymmetrically; v9 choices must be regenerated, not reused.
    // Registration/source analysis cache identity is unchanged.
    static constexpr const char* producerSemanticsVersion = "native-auto-v17-explicit-ustx-extension";
    struct Input
    {
        juce::File score, datasetRoot, dictionary, outputDirectory;
        backend::AnalysisConfig analysis;
        // Explicit read-only reuse: the complete raw signature AND exact native
        // manifest SHA must match this producer's existing receipt, else reject.
        juce::File readOnlyPreparedLibraryReceipt;
        juce::File pinnedTakes; // explicit score + bank scoped selection, single lane only
        // Existing producer-owned SHA/Model-codec receipts; never path-only facts.
        juce::File verifiedPitchCacheDirectory;
        bool firstTrackOnly = true;
        bool automaticContinuity = true;
        bool recoverAvailablePronunciations = true;
        // User policy: no scored note may stay silent for a pronunciation or
        // timing-budget reason. Pronunciation/budget rejections become disclosed
        // compromises with a large finite penalty. Source identity/SHA, monotonic
        // physical clocks and real sample presence stay verified: those prevent
        // corrupt audio, they are not coverage taste.
        bool coverEveryScoredNote = true;
        bool retainSourceMacroDrift = false; // explicit legacy policy when body-centered mode is off
        // Preserve the complete within-syllable source trend; align only a
        // reliable vowel-body centre after source analysis. Never flatten style.
        bool bodyCenteredSourcePitch = true;
        juce::File utauReferenceOto;
        double glideAmplitude = 1.0;
        // Automatic glide window. A short window at full amplitude produces the
        // steep, "aggressive" portamento that reads as pitch drift; a longer
        // window spreads the same interval over more time (bounded slope).
        double glideSeconds = .1;
        // Bound the recording's own fast residual pitch slope. 0 keeps the exact
        // legacy modulation=1 behaviour; >0 lowers per-note modulation minimally.
        double modulationSlopeLimitSemitonesPerSecond = 0.; // opt-in legacy policy only; never auto-shrink expression
        // Prefer recordings whose own fast pitch movement is small, so a steady
        // note does not inherit an aggressive source.
        bool preferSmoothMaterial = false;
        bool nonlinearSegmentStretch = true; // protected attack/release 1:1, body absorbs duration
        bool reuseCompletedTracks = false; // explicit SAME-output/same-semantics interrupted all-track build only
        bool prepareLibraryOnly = false; // explicit staged-input validation, produces no HJPX
        bool analyseAndCache = false; // explicit registration/reanalysis: one atomic Otto analysis-cache publication
        // Owned output-local cache shared by all-track child builds. Reuse never
        // restricts the candidate pool (unlike explicit verifiedPitchCacheDirectory).
        juce::File sourceAnalysisCacheDirectory;
        int sourceTrackIndex = -1; // zero-based imported lane, INCLUDING empty lanes; -1 = first nonempty/all
    };
    struct Output
    {
        juce::File utauTargetProject, sourceTrendProject, report, preparedLibraryReceipt;
        juce::String inputSHA, analysisSignature;
        int scoreNotes = 0, assignedNotes = 0, selectedBridges = 0, analysedSources = 0;
    };
    // The dataset root is caller-owned staging unless the explicit read-only
    // receipt verifies all raw facts/manifest. That mode NEVER republishes it.
    // Original CSV/dictionary/WAV bytes are never rewritten/copied.
    // Existing destination projects are rejected, not overwritten.
    static bool build(const Input&, Output&, juce::String& error,
                      const std::function<void(const juce::String&)>& progress = {});
    // Offline assembly only: move one validated single-lane result into its
    // original slot with all graph/archive bytes and IDs. No remapping, placer,
    // pitch edits, DSP or writer. Cross-lane references/collisions reject first.
    static bool mergeTrackResult(ProjectData& destination, int sourceTrackIndex,
                                 ProjectData laneResult, juce::String& error,
                                 juce::StringArray* headerDiagnostics = nullptr);
    // Explicit existing-bank registration/reanalysis. Only Audio.analysisCache
    // changes; all variants/rows/sourceAnnotation/sourceProvenance remain intact.
    static bool registerMaterialAnalysis(const juce::File& bank, const backend::AnalysisConfig&,
        const juce::File& report, juce::String& error,
        const std::function<void(const juce::String&)>& progress = {}, const juce::File& ownedDiskCache = {});
    // Reissue only when a byte-matched pre-analysis backup proves every
    // non-cache annotation byte through the same canonical Otto codec.
    static bool reissuePreparedLibraryReceipt(const juce::File& oldReceipt,
        const juce::File& beforeManifest, const juce::File& currentBank,
        const juce::File& newReceipt, juce::String& error);
private:
    static bool buildWithSignature(const Input&, Output&, juce::String& error,
        const std::function<void(const juce::String&)>& progress, const juce::String& analysisSignature);
};
}
