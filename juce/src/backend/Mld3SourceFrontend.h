#pragma once

#include <juce_audio_formats/juce_audio_formats.h>

#include <cstdint>
#include <functional>
#include <vector>

namespace hachi::backend
{
// Source feature front end for the MLD5 renderer, implemented from
// docs 04_洁净规格_v1.1 / 02_analysis.md (v1.1).
//
// This replaces FCPE as the source-pitch provider for MLD5. It is a plain
// C++17 analysis module: no ONNX, no WORLD/DIO, no FCPE, no GUI dependency.
//
// Everything is defined in seconds and scaled by Fs, per 02 §3.1:
//   W  = 4096 * (Fs / 44100)      rounded to an even integer
//   Ha = floor(W / 4)             integer frame hop (75% overlap)
//   frame k covers [k*Ha, k*Ha + W)
//   frame k centre = (k*Ha + W/2) / Fs          <- the time of its estimate
//   control rate Fc = Fs / 100
// The frame-centre convention is what keeps the published curve aligned; a
// whole-frame shift (one Ha, ~22 ms at 44.1 kHz) is an implementation error.

struct Mld3SourceFrontendOptions
{
    // 0 => Fs/100 per 00_overview §4.
    double controlRateHz = 0.0;
    // YIN threshold. Kept for compatibility and experiments only: candidate
    // selection no longer uses it (see the note in the .cpp).
    double theta = 0.15;
    // Upper bound that removes clearly aperiodic local minima from the candidate
    // set. Not a voicing decision.
    double thetaMax = 0.60;
    // Fraction of the window used for the difference function's integration.
    // 0.5 = W/2 (YIN default). Lower values are shorter spans; the pair stays
    // centred on the frame for any value.
    double integrationFraction = 0.5;
    // Voiced gate: d'(tau*) <= voicedMaxD. Calibrated on the two reference
    // crops against the FCPE ∩ Melodyne-reverse intersection; see REPORT.md.
    double voicedMaxD = 0.40;
    // Note-cut thresholds (02 §3.3).
    double silenceDbfs = -45.0;
    double silenceSeconds = 0.030;
    double periodJumpCents = 300.0;
    // Unpitched-region thresholds (02 §3.4).
    double flatnessThreshold = 0.35;
    double relativeLevelDb = -12.0;
    double unpitchedConfidence = 0.5;
    double unpitchedExpandSeconds = 0.020;
    // Level gate: frame RMS must exceed level * this factor to be voiced.
    double levelGateFraction = 0.02;
    // Quality grading (02 §3.6).
    double editableQuality = 0.60;
    double editableSuspiciousFraction = 0.25;
};

struct Mld3SourceRange
{
    double startSeconds = 0.0;
    double endSeconds = 0.0;
};

enum class Mld3SourceNoteKind { tonal, unpitched };

// One analysed element. Sample bounds are integers (02 §5.10), so a renderer
// can compare per sample without any half-sample state.
struct Mld3SourceNote
{
    Mld3SourceNoteKind kind = Mld3SourceNoteKind::tonal;
    long long srcBegin = 0;
    long long srcEnd = 0;
    double srcCenterCents = 0.0;
    // Control-rate cents spanning [srcBegin, srcEnd). Empty for unpitched.
    std::vector<double> srcCurveCents;
    std::vector<double> srcCurveSeconds;
    double quality = 0.0;
    bool editable = false;
    double voicedConfidenceMedian = 0.0;
    double suspiciousFraction = 0.0;
    double medianPeriod = 0.0;
    int curveJumpsOverCents = 0;
    bool belowMinimumPeriods = false;
};

struct Mld3SourceFrontendResult
{
    double sampleRate = 0.0;
    double durationSeconds = 0.0;
    double frameLength = 0.0;    // W
    double frameHop = 0.0;       // Ha
    double controlRateHz = 0.0;  // Fc
    double centsOriginHz = 8.1757989156;
    int frameCount = 0;
    int controlPointCount = 0;
    bool flatnessBandDegraded = false;

    // Per analysis frame, indexed by k.
    std::vector<double> frameCenterSeconds;
    std::vector<double> framePeriodSamples;  // NaN when confidence is 0
    std::vector<double> frameCents;          // NaN when confidence is 0
    std::vector<double> frameConfidence;     // [0,1]
    std::vector<double> frameRms;            // full-frame RMS
    std::vector<double> frameDifference;    // d'(tau*) of the chosen candidate
    std::vector<double> frameFlatness;
    std::vector<double> frameRelativeLevelDb;
    std::vector<std::uint8_t> frameUnpitchedSpectral;  // spectral test only
    std::vector<std::uint8_t> frameUnpitched;          // merged mask
    std::vector<std::uint8_t> frameSuspicious;
    double level = 0.0;
    double gate = 0.0;

    // Per control point, indexed by t = k / Fc.
    std::vector<double> controlSeconds;
    std::vector<double> controlPeriodSamples;
    std::vector<double> controlCents;
    std::vector<double> controlConfidence;

    std::vector<Mld3SourceRange> unvoicedRegions;
    std::vector<Mld3SourceNote> notes;

    // Song-level summary (median over tonal notes; 0 when there is none).
    double overallQuality = 0.0;
    // Effective analysis parameters (recorded so a report can state them).
    double thetaMaxUsed = 0.0;
    double integrationFractionUsed = 0.0;
    double voicedMaxDUsed = 0.0;
    int integrationSamplesUsed = 0;
    double integrationMillisecondsUsed = 0.0;
    int tonalNotes = 0;
    int editableNotes = 0;
    int suspiciousFrames = 0;
    int voicedFrames = 0;
};

// Analyses an interleaved-free mono source. `mono` is expected in [-1,1].
Mld3SourceFrontendResult analyseMld3SourceFrontend(
    const std::vector<float>& mono,
    double sampleRate,
    const Mld3SourceFrontendOptions& options = {},
    const std::function<bool()>& shouldCancel = {});

// Reads a WAV with juce::AudioFormatReader and folds channels to mono exactly
// like fold_channels(): channel mean computed in double, then narrowed to
// float32.
bool readMld3SourceFrontendAudio(const juce::File& file,
                                 std::vector<float>& mono,
                                 double& sampleRate,
                                 juce::String& error);

bool analyseMld3SourceFrontendFile(const juce::File& file,
                                   Mld3SourceFrontendResult& result,
                                   juce::String& error,
                                   const Mld3SourceFrontendOptions& options = {});

// Route A: read a pre-computed row table produced offline by
// tools/export-rows.py style scripts, which run the Melodyne-reverse detection
// frontend (analyze_frontend(pcm, rate, pitch_candidates=True)). The C++ side
// does not re-implement the detector; it only maps rows to control points, so
// the curve is bit-identical to the reference by construction. The table is
// keyed by the source WAV SHA-256, so a render lookup is O(1) with no ONNX.
bool loadMld3SourceFrontendRows(const juce::File& rowsFile,
                               Mld3SourceFrontendResult& result,
                               juce::String& error,
                               const Mld3SourceFrontendOptions& options = {});

// Writes the full analysis as JSON, plus the CLI diagnostic entry point.
juce::var mld3SourceFrontendToVar(const Mld3SourceFrontendResult& result);

int runMld3SourceFrontendAnalyze(const juce::StringArray& arguments);
} // namespace hachi::backend
