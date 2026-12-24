#pragma once
#include "ProjectModel.h"

namespace hachi
{
// Producer-owned pitch policy, never a new source analyser or glide algorithm.
// V1 must run before material selection; V2 may also be reapplied after source
// analysis because it retains measured acoustic coordinates/voicing verbatim.
class NativeAutoMaterialPitchModes final
{
public:
    // sourceTrendMod100 is the legacy full-source contour policy. The explicit
    // sourceModulation100 policy retains 100% residual modulation but not the
    // recording's slow pitch trajectory (drift=0, modulation=1). Neither mode
    // rewrites measured source F0/UV, source centres or the source clock.
    enum class Mode { importedUtauTarget, sourceTrendMod100, sourceModulation100, sourceBodyCenteredTrend };
    struct BodyCalibration
    {
        juce::String noteId, issue;
        bool calibrated = false;
        double correctionCents = 0, reliableVSeconds = 0, sourceBodyCenterMidi = -1;
        double maximumTrendErrorCents = 0;
    };
    struct FrozenTarget
    {
        juce::String noteId;
        double absoluteStartSeconds = 0, durationSeconds = 0;
        float midiNote = 60;
        std::vector<PitchCurveEditPoint> points; // complete host target, note-local MIDI; VBR already included
    };
    struct CurveProof
    {
        juce::String id, leftNoteId, rightNoteId, issue;
        bool virtualConnection = false, active = false;
        double fromSeconds = 0, toSeconds = 0;
        int sampledPoints = 0;
        double maximumOverlayDeltaCents = 0, pitchRangeCents = 0;
        std::vector<PitchCurveEditPoint> points; // canonical local absolute target used for reproducible sampling proof
    };
    struct Report
    {
        int preparedNotes = 0, frozenNotes = 0, measuredContoursRetained = 0;
        int attemptedPairs = 0, sameSourcePairs = 0, virtualPairs = 0;
        int activeCurves = 0, changingCurves = 0, sameSourceCurves = 0, virtualCurves = 0;
        double maximumFrozenErrorCents = 0, maximumOutsideGlideErrorCents = 0;
        double maximumSourceTargetErrorCents = 0;
        double maximumGlideBodyOvershootCents = 0, maximumGlideEndpointErrorCents = 0;
        int checkedGlidePoints = 0;
        int checkedFrozenPoints = 0, checkedSourcePoints = 0, voicingMismatches = 0;
        int calibratedBodyNotes = 0, unavailableBodyNotes = 0;
        double maximumTrendPreservationErrorCents = 0;
        std::vector<BodyCalibration> bodyCalibrations;
        std::vector<FrozenTarget> frozenTargets;
        std::vector<CurveProof> curves;
        juce::StringArray warnings;
        bool followImportedTarget = false; // true: verify complete frozen target, including every connection window
        // Residual-slope limiting results (0 / 1 when the policy is off).
        std::size_t slopeLimitedNotes = 0;
        // Effective slow-drift policy this preparation used, so verification
        // checks the factors that were actually written.
        float appliedSlowDrift = 1.f;
        std::size_t transitionPitchFromNeighbours = 0; // typed transition targets derived from its neighbours
        double maximumNewGlideSeconds = 0; // new generated windows only, never author/saved controls
        std::vector<juce::String> boundedAutomaticCurveIds;
        double maximumMeasuredResidualSlope = 0, minimumAppliedModulation = 1;
    };
    struct ConnectionOptions
    {
        double glideSeconds = .1;        double maximumScoreGapSeconds = .001;
        // Generated deviation only: 0 retains original own/source targets,
        // 1 uses the bounded exact cubic bridge. Imported/frozen targets ignore it.
        // Zero is an exact no-op; requireChangingCurve must be false to accept it.
        double glideAmplitude = 1.0;
        bool requireChangingCurve = true;
        bool followImportedTarget = false; // legal windows only; no new Hermite shape may replace the imported target
        // Bound the fast residual slope on ordinary notes and derive typed-transition
        // targets from their neighbours. Applied after the material apply.
        double modulationSlopeLimitSemitonesPerSecond = 12.;
    };
    // Residual-slope policy for source-modulation modes. Zero keeps the legacy
    // exact behaviour (modulation fixed at 1). A positive limit measures the
    // recording's own fast residual slope per note and LOWERS that note's
    // modulation just enough to stay under it, so a steep measured excursion is
    // tamed without inventing a new pitch curve or touching source facts.
    struct PrepareOptions
    {
        double modulationSlopeLimitSemitonesPerSecond = 12.;
        double minimumModulation = .35;
        // MLD5 / Melodyne default: the recording's own slow drift is PRESERVED
        // (Pitch Drift macro = 100%). Melodyne's pitch cache scales the whole
        // de-vibrato curve by the modulation factor and then its smoothed part
        // by the drift factor, so the audible slow coefficient is
        // modulation x drift; forcing drift to 0 silently deletes the sung
        // scoop/fall and the voice's character. Flattening stays available for
        // callers that explicitly ask for it.
        bool flattenSlowDrift = false;
    };
    // Transactional and no file IO. Uses AudioEngine's complete host projection,
    // not a reconstruction from protocol PB/PBW/PBY points alone.
    static bool prepare(ProjectData&, const juce::String& trackId, Mode, Report&, juce::String& error,
        const PrepareOptions&);
    static bool prepare(ProjectData& data, const juce::String& trackId, Mode mode, Report& report, juce::String& error)
    {return prepare(data,trackId,mode,report,error,PrepareOptions{});}
    // sourceBodyCenteredTrend: call prepare before placement AND again after full
    // analysis. The second call writes absolute target controls = score + raw -
    // sourceMidiCenter + one constant V-body correction. It never changes source
    // facts and ignores residual-slope options. Missing/ambiguous/short V evidence
    // is disclosed in bodyCalibrations; full uncorrected source trend is retained.
    // Invoke AFTER full-file AnalysisService + completeMaterialSourceAnalysis.
    // A temporary Model delegates all connection edits to the existing public
    // APIs; only a successfully validated candidate is returned. Same-source
    // glides are exact local note-curve compositions, NOT external graph edges;
    // cross-source glides are real virtual groups. Score, physical F0 facts and
    // source clocks are retained. followImportedTarget=true uses the original
    // complete host trajectory inside legal windows without recomposing notes;
    // false permits a new canonical glide only inside those local windows.
    static bool connect(ProjectData&, const juce::String& trackId, const ConnectionOptions&,
                        Report&, juce::String& error);
    // Producer-owned Model convenience; not a concurrent GUI transaction. Checks
    // revision before replacing its staged candidate through the existing Model.
    static bool connect(ProjectModel&, const juce::String& trackId, const ConnectionOptions&,
                        Report&, juce::String& error);
    // Sampling proof uses the same resolved graph/virtual overlays as rendering.
    static bool inspect(const ProjectData&, const juce::String& trackId, Report&, juce::String& error,
                        const Report* localCompositionProof = nullptr);
    // With the prepare Report (no curves), checks per-note target/source truth
    // BEFORE connections and does not require any active glide. With the connect
    // Report, checks actual render-resolved target. Follow-imported V1 includes
    // ALL windows; V2 checks unchanged raw-source detail outside windows AND
    // current ordinary endpoint/body-range support throughout virtual windows.
    // Nominal-score-body comparison outside actual local glide windows. V1 uses
    // reference.frozenTargets; pass the connect Report (which retains the full
    // pre-glide baseline and physical same-source local windows), or merge its
    // curves with prepare.frozenTargets. V2 checks live owner raw F0/voicing and
    // scoreCentre + rawMidi - sourceMidiCenter for sourceTrendMod100; the
    // explicit sourceModulation100 checks scoreCentre + rawMidi - rawSlowMidi.
    // Both preserve the measured raw source facts; this is target policy only.
    // Offline resume of an already selected/analyzed isolated native voice stage.
    // V1 reuses its frozen controls; V2 clears only target edits and keeps raw F0.
    // Validates live + cold pitch before atomically publishing output; never
    // overwrites the input stage or reselects/reanalyses/copies source audio.
    static bool replayFile(const juce::File& stageHJpx, Mode, const juce::File& outputHJpx,
                           Report&, juce::String& error);
    // Read-only stage audit: decode an owned checkpoint with the existing Model
    // and sample the actual target authorities; never writes score/source audio.
    static bool diagnose(const juce::File& hjpx, double absoluteTime,
                         const juce::File& jsonOut, juce::String& error);
    static bool verify(const ProjectData&, const juce::String& trackId, Mode,
                       const Report& preparation, Report&, juce::String& error);
};
}
