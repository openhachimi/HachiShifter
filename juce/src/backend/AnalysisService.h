#pragma once

#include "NativeAnalyzer.h"
#include "OrtExecution.h"
#include <juce_data_structures/juce_data_structures.h>

namespace hachi::backend
{
struct AnalysisConfig
{
    juce::File gameModelDirectory;
    juce::File fcpeModelPath;
    juce::String gameModel { "medium" };
    InferenceBackend inference = InferenceBackend::automatic;
    int deviceIndex = -1;
    bool preserveFullSourcePitch = false; // never enabled by ordinary import defaults
    bool useAstra = false; // UI defaults to Astra; explicit legacy API configs keep FCPE
    bool preserveTarget = false;
};

struct AnalysisStatus
{
    juce::String requestedBackend { "GAME+FCPE" };
    juce::String activeBackend { "native-hq" };
    juce::File gameModelDirectory;
    juce::File fcpeModelPath;
    bool gameModelReady = false;
    bool fcpeModelReady = false;
    bool onnxRuntimeReady = false;
    juce::String gameModel { "medium" };
    juce::String requestedInference { "auto" };
    juce::String activeInference { "cpu" };
    juce::String message;
};

struct AnalysisResult
{
    std::vector<NoteData> notes;
    AnalysisStatus status;
    juce::String warning;
    std::vector<NoteData> sourcePitchNotes; // opt-in full-file acoustic reference, not segmentation
    std::size_t sourcePitchVoicedPoints = 0;
    std::shared_ptr<const std::vector<NativeSourcePitchPoint>> sourcePitch;
    bool gameCompleted=false;
};

// Single entry point for ordinary audio analysis, Melodyne source-F0
// reanalysis, CLI diagnostics and MCP.  Model-free packages deliberately keep
// NativeAnalyzer as a fallback; this service prevents UI settings from being
// silently ignored and provides one place for the ONNX GAME/FCPE engine.
class AnalysisService final
{
public:
    using Progress = NativeAnalyzer::Progress;

    static AnalysisConfig configFromProperties(const juce::PropertiesFile* properties);
    static AnalysisConfig configFromEnvironment();
    static AnalysisStatus status(const AnalysisConfig& config);
    static juce::String materialConfigSignature(const AnalysisConfig&);
    static AnalysisResult analyse(const juce::File& file, const AnalysisConfig& config,
                                  juce::String& error, Progress progress = {});
    // Attach measured F0 without replacing authored note regions or controls.
    // Contours use the same source clock as native synthesis and waveform view.
    static std::size_t applySourcePitch(ClipData& clip,
                                       const std::vector<NoteData>& sourceNotes);
    // Measure each file once. Only return changed syllables, never mutate the
    // shared recording or the editor snapshot.
    static bool reanalyseSelectedSourcePitch(const ProjectData& project, const juce::String& trackId,
                                              const std::vector<juce::String>& ids, const AnalysisConfig& config,
                                              std::vector<NoteData>& changes, size_t& unvoiced, juce::String& error);
    static bool reanalyseProjectSourcePitch(ProjectData& project,
                                            const AnalysisConfig& config,
                                            juce::String& error,
                                            Progress progress = {},
                                            AnalysisStatus* usedStatus = nullptr);
    static juce::String backendText(const AnalysisStatus& status);

private:
    static juce::File resolveGameDirectory(const AnalysisConfig& config);
    static juce::File resolveFcpePath(const AnalysisConfig& config,
                                      const juce::File& gameDirectory);
};
}
