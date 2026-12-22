#include "SmokeCommand.h"
#include "../MainComponent.h"
#include "../Pinyin.h"
#include "../backend/McpServer.h"
#include "../backend/AnalysisService.h"
#include "../backend/FcpeAnalyzer.h"
#include "../backend/NsfHifiganRenderer.h"
#include "../AudioEngine.h"
#include "../OtoWaveformEditorComponent.h"
#include "../PianoRollComponent.h"
#include "../TimelineComponent.h"
#include "../AssetManagerComponent.h"
#include "../SampleSettings.h"
#include <juce_gui_extra/juce_gui_extra.h>
#include <algorithm>
#include <cmath>
#include <atomic>
#include <iostream>
#include <thread>
#include <set>
#include <limits>
#include "NativeConnectionGraphSmoke.h"
#include "NsfNativeExpressionSmoke.h"
#include "NativeWorkflowE2ESmoke.h"
#include "NativeNsfCompatibilitySmoke.h"
#include "PronunciationTimingSmoke.h"
#include "AdjacentPronunciationSmoke.h"
#include "VowelStretchAlignmentSmoke.h"
#include "NativeGapStretchSmoke.h"
#include "NativeBoundaryStretchSmoke.h"
#include "NamedVowelSmoke.h"
#include "VowelTimingAudioSmoke.h"
#include "ForcedPortamentoSmoke.h"
#include "ForcedPortamentoAudioSmoke.h"
#include "ConnectionPitchUiSmoke.h"
#include "NativeVirtualGroupSmoke.h"
#include "FullSourceFcpeSmoke.h"
#include "NativeLoudnessSmoke.h"
#include "NativeInitialPitchSmoke.h"
#include "NativeWaveformPreviewSmoke.h"
#include "NativeImportDisplaySmoke.h"
#include "NativeLinkedPitchSmoke.h"
#include "NativePointFirstSmoke.h"
#include "NativeSparsePitchSmoke.h"
#include "NativeConsonantDisplaySmoke.h"
#include "NativePitchVisibilitySmoke.h"
#include "NativeReferencePitchSmoke.h"
#include "NativeUnpitchedRegionsSmoke.h"
#include "SourceBreathinessSmoke.h"
#include "NativeLinkedEnvelopeSmoke.h"
#include "NativeCrossfadeHandleSmoke.h"
#include "WcsNativeSmoke.h"
#include "Mld3MelodicSmoke.h"
#include "PsolaSmoke.h"
#include "NativeTimeHandlesSmoke.h"
#include "Mld5FalseUvAudioSmoke.h"
#include "Mld5ContinuousAudioSmoke.h"
#include "Mld5RecoveredSmoke.h"
#include "Mld5ContinuousSourcePlanSmoke.h"
#include "NativeSourcePitchSmoke.h"
#include "NativeImportPerformanceSmoke.h"
#include "NativeSourcePitchRestoreSmoke.h"
#include "NativeNoteMoveSmoke.h"
#include "NativeNoteCopyPasteSmoke.h"
#include "NativeAudioDisconnectSmoke.h"
#include "NativeAudioTrimSmoke.h"
#include "NativeTrimEdgesSmoke.h"
#include "LegacyNativeSourceUsageSmoke.h"
#include "NativeTrimExpandSmoke.h"
#include "NativeNoteJoinSmoke.h"
#include "NativeSeparationUiSmoke.h"
#include "NativeNoteSeparationSmoke.h"
#include "NativeAudioLinkSmoke.h"
#include "NativeAudioOverlapSmoke.h"
#include "NativeAudioOverlapFocusSmoke.h"
#include "NativeShutdownSmoke.h"
#include "NativeIncrementalRenderSmoke.h"
#include "NativeNoiseOptionSmoke.h"
#include "NativeEnvelopeSmoke.h"
#include "NativeVibratoSmoke.h"
#include "NativeRenderedWaveformSmoke.h"

namespace hachi::cli
{
static void commandNativeWorkflowE2e(const juce::StringArray& arguments, Session&)
{
    auto component = std::make_unique<MainComponent>();
    const auto passed = component->diagnosticNativeWorkflow(juce::File(arguments[1].unquoted()), juce::File(arguments[2].unquoted()));
    setCommandExitCode(passed ? 0 : 4);
    component.reset();
    scheduleCommandQuit();
}

static void commandNsfNativeExpression(const juce::StringArray& arguments, Session&)
{
    const auto model = arguments.size() > 2 ? juce::File(arguments[2].unquoted()) : juce::File{};
    const auto recording = arguments.size() > 3 ? juce::File(arguments[3].unquoted()) : juce::File{};
    completeCommand(runNsfNativeExpressionSmoke(juce::File(arguments[1].unquoted()), model, recording) ? 0 : 4);
}

static void commandNativeVibrato(const juce::StringArray& arguments, Session&)
{
    const auto folder = juce::File(arguments[1].unquoted());
    auto component = std::make_shared<MainComponent>();
    component->diagnosticNativeVibrato(folder, [component](bool ok)
    {
        completeCommand(ok ? 0 : 4);
    });
}

static void commandNativeNoise(const juce::StringArray& arguments, Session&)
{
    const auto ok=hachi::backend::runNativeNoiseSmoke(juce::File(arguments[1].unquoted()),
        juce::File(arguments[2].unquoted()),juce::File(arguments[3].unquoted()));
    completeCommand(ok ? 0 : 4);
}

static void commandFullSourceFcpe(const juce::StringArray& arguments, Session&)
{
    const auto ok = runFullSourceFcpeSmoke(juce::File(arguments[1].unquoted()),
        juce::File(arguments[2].unquoted()), juce::File(arguments[3].unquoted()));
    completeCommand(ok ? 0 : 4);
}

static void commandMld5Recovered(const juce::StringArray& arguments, Session&)
{
    setCommandExitCode(runMld5RecoveredSmoke(juce::File(arguments[1].unquoted()),arguments.size()>=3?juce::File(arguments[2].unquoted()):juce::File{})?0:4);scheduleCommandQuit();
}

static void commandNativeRenderedWaveform(const juce::StringArray& arguments, Session&)
{
    MainComponent component;
    const auto ok=component.diagnosticNativeRenderedWaveform(juce::File(arguments[1].unquoted()),
        arguments.size()>2 ? juce::File(arguments[2].unquoted()) : juce::File{});
    completeCommand(ok?0:3);
}

static void commandSourceBreathiness(const juce::StringArray& arguments, Session&)
{
    const auto ok = runSourceBreathinessSmoke(juce::File(arguments[1].unquoted()),
        arguments.size() >= 3 ? juce::File(arguments[2].unquoted()) : juce::File{});
    completeCommand(ok ? 0 : 4);
}

static void commandNativePointFirst(const juce::StringArray& arguments, Session&)
{
    setCommandExitCode(runNativePointFirstSmoke(juce::File(arguments[1].unquoted()),
        arguments.size() >= 3 ? juce::File(arguments[2].unquoted()) : juce::File{}) ? 0 : 4);
    scheduleCommandQuit();
}

static void commandNativeUnpitchedRegions(const juce::StringArray& arguments, Session&)
{
    const auto ok = runNativeUnpitchedRegionsSmoke(juce::File(arguments[1].unquoted()),
        arguments.size() > 2 ? juce::File(arguments[2].unquoted()) : juce::File{},
        arguments.size() > 3 ? juce::File(arguments[3].unquoted()) : juce::File{});
    completeCommand(ok ? 0 : 4);
}

static void commandNativeConsonantDisplay(const juce::StringArray& arguments, Session&)
{
    const auto ok = runNativeConsonantDisplaySmoke(juce::File(arguments[1].unquoted()),
        arguments.size() > 2 ? juce::File(arguments[2].unquoted()) : juce::File{});
    completeCommand(ok ? 0 : 4);
}

static bool silentNativeNoteExports(const juce::File& folder)
{
    // Reuse the reference test's 440 Hz single-note project. No pitch or time
    // edit means every enabled native backend can run without its model.
    ProjectModel model;
    juce::String error;
    if (!model.load(folder.getChildFile("world-440.hjpx"), error)) return false;
    auto project = model.snapshot();
    if (project.tracks.size() != 1) return false;
    auto& track = project.tracks.front();
    if (track.clips.size() != 1 || track.clips.front().notes.size() != 1) return false;
    track.normalizeVolume = false;
    auto& note = track.clips.front().notes.front();
    AudioEngine engine(false);
    engine.prepareToPlay(512, 48000);
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    bool passed = true;
    for (const auto kernel : {PitchAlgorithm::world, PitchAlgorithm::llsm2, PitchAlgorithm::nsfHifigan,
             PitchAlgorithm::mld3, PitchAlgorithm::mld3Smooth, PitchAlgorithm::mld5, PitchAlgorithm::psola,
             PitchAlgorithm::wcsK0, PitchAlgorithm::wcsK1, PitchAlgorithm::wcsK2, PitchAlgorithm::wcsHF})
    {
        track.pitchAlgorithm = kernel;
        // Change only note gain on the same engine. A discarded silent buffer
        // must not let the previous render or the original recording leak out.
        for (const float gain : {1.f, 0.f})
        {
            note.gain = gain;
            engine.syncProject(project, true);
            const auto deadline = juce::Time::getMillisecondCounterHiRes() + 5000.;
            while (engine.renderProgress() && juce::Time::getMillisecondCounterHiRes() < deadline)
                juce::Thread::sleep(3);
            const auto name = pitchAlgorithmName(kernel) + (gain == 0.f ? "-gain-zero" : "-gain-unity");
            const auto file = folder.getChildFile(name + ".wav");
            const auto backend = engine.activeRenderBackends();
            const bool exported = !engine.renderProgress() && engine.exportWav(file, error, {}, 0., .8, {48000, 2, 32});
            std::unique_ptr<juce::AudioFormatReader> reader(exported ? formats.createReaderFor(file) : nullptr);
            juce::AudioBuffer<float> pcm(2, 38400);
            const bool read = reader && reader->sampleRate == 48000. && reader->numChannels == 2
                && reader->lengthInSamples == pcm.getNumSamples()
                && reader->read(&pcm, 0, pcm.getNumSamples(), 0, true, true);
            const auto peak = read ? pcm.getMagnitude(0, pcm.getNumSamples()) : -1.f;
            const bool valid = read && backend == "native-source-preserved"
                && (gain == 0.f ? peak == 0.f : peak > .01f);
            std::cout << name << "=" << valid << "|peak=" << peak << "|backend=" << backend
                      << "|error=" << error << std::endl;
            passed &= valid;
        }
    }
    return passed;
}

static void commandNativeReferencePitch(const juce::StringArray& arguments, Session&)
{
    const juce::File folder(arguments[1].unquoted());
    const auto ok = runReferencePitchMenuSmoke()
        && runNativeReferencePitchSmoke(folder) && silentNativeNoteExports(folder);
    completeCommand(ok ? 0 : 4);
}

static void commandNativeNoteSeparation(const juce::StringArray& arguments, Session&)
{
    const auto ok = runNativeNoteSeparationSmoke(juce::File(arguments[1].unquoted()));
    setCommandExitCode(ok ? 0 : 4); juce::JUCEApplicationBase::quit();
}

static void commandNativeSeparationUi(const juce::StringArray& arguments, Session&)
{
    const auto ok = runNativeSeparationUiSmoke(juce::File(arguments[1].unquoted()));
    setCommandExitCode(ok ? 0 : 4); juce::JUCEApplicationBase::quit();
}

static void commandNativeNoteJoin(const juce::StringArray& arguments, Session&)
{
    const auto ok=runNativeNoteJoinSmoke(juce::File(arguments[1].unquoted()));
    setCommandExitCode(ok?0:1);juce::JUCEApplicationBase::quit();
}

static void commandNativeTrimExpand(const juce::StringArray& arguments, Session&)
{
    const auto ok=runNativeTrimExpandSmoke(juce::File(arguments[1].unquoted()));
    setCommandExitCode(ok?0:1);juce::JUCEApplicationBase::quit();
}

static void commandLegacyNativeSourceUsage(const juce::StringArray& arguments, Session&)
{
    setCommandExitCode(runLegacyNativeSourceUsageSmoke(juce::File(arguments[1].unquoted()),
        arguments.size() >= 3 ? juce::File(arguments[2].unquoted()) : juce::File{}) ? 0 : 4);
    scheduleCommandQuit();
}

static void commandNativeImportPerformance(const juce::StringArray& arguments, Session&)
{
    const auto ok = hachi::runNativeImportPerformanceSmoke(juce::File(arguments[1].unquoted()),
        juce::File(arguments[2].unquoted()));
    completeCommand(ok ? 0 : 3);
}

static void commandNativeSeamUi(const juce::StringArray& arguments, Session&)
{
    auto component=std::make_unique<MainComponent>();
    const bool ok=component->diagnosticNativeSeamUi(juce::File(arguments[1].unquoted()),juce::File(arguments[2].unquoted()));
    completeCommand(ok?0:4);
}

static void commandNativeImportDisplay(const juce::StringArray& arguments, Session&)
{
    auto component = std::make_unique<MainComponent>();
    const auto ok = component->diagnosticNativeImportDisplay(
        juce::File(arguments[1].unquoted()), juce::File(arguments[2].unquoted()));
    completeCommand(ok ? 0 : 4);
}

static void commandNativeGapStretch(const juce::StringArray& arguments, Session&)
{
    setCommandExitCode(runNativeGapStretchSmoke(juce::File(arguments[1].unquoted()),
        arguments.size()>2?juce::File(arguments[2].unquoted()):juce::File{}) ? 0 : 4);
    scheduleCommandQuit();
}

static void commandNativeVirtualGroups(const juce::StringArray& arguments, Session&)
{
    const bool ok=runNativeVirtualGroupSmoke(juce::File(arguments[1].unquoted()),juce::File(arguments[2].unquoted()),juce::File(arguments[3].unquoted()));
    completeCommand(ok?0:4);
}

std::span<const Command> nativeCommands()
{
    static constexpr Command cases[] {
        { "--smoke-connection-pitch-ui", 1, fileCheck<runConnectionPitchUiSmoke> },
        { "--smoke-forced-portamento-audio", 2, twoFileCheck<runForcedPortamentoAudioSmoke> },
        { "--smoke-forced-portamento", 1, fileCheck<runForcedPortamentoSmoke> },
        { "--smoke-named-vowel", 1, fileCheck<runNamedVowelSmoke> },
        { "--smoke-vowel-timing-audio", 2, twoFileCheck<runVowelTimingAudioSmoke> },
        { "--smoke-pronunciation-timing", 1, fileCheck<runPronunciationTimingSmoke> },
        { "--smoke-adjacent-pronunciation", 1, fileCheck<runAdjacentPronunciationSmoke> },
        { "--smoke-vowel-stretch-alignment", 1, fileCheck<runVowelStretchAlignmentSmoke> },
        { "--smoke-native-nsf-compatibility", 1, fileCheck<runNativeNsfCompatibilitySmoke> },
        { "--smoke-native-workflow-e2e", 2, commandNativeWorkflowE2e },
        { "--smoke-nsf-native-expression", 1, commandNsfNativeExpression },
        { "--smoke-native-connection-graph", 1, fileCheck<runNativeConnectionGraphSmoke> },
        { "--smoke-native-vibrato", 1, commandNativeVibrato },
        { "--smoke-native-vibrato-render", 2, twoFileCheck<runNativeVibratoRenderSmoke> },
        { "--smoke-native-noise-option", 2, twoFileCheck<runNativeNoiseOptionSmoke> },
        { "--smoke-native-incremental", 2, twoFileCheck<runNativeIncrementalRenderSmoke> },
        { "--smoke-native-shutdown", 2, twoFileCheck<runNativeShutdownSmoke> },
        { "--smoke-native-noise", 3, commandNativeNoise },
        { "--smoke-native-envelope", 1, fileCheck<&MainComponent::diagnosticNativeEnvelope> },
        { "--smoke-full-source-fcpe", 3, commandFullSourceFcpe },
        { "--smoke-mld3-melodic", 1, fileCheck<runMld3MelodicSmoke> },
        { "--smoke-native-time-handles", 1, fileCheck<runNativeTimeHandlesSmoke>, true },
        { "--smoke-psola", 1, fileCheck<psolaTest::smoke>, true },
        { "--render-psola", 3, psolaTest::render, true },
        { "--smoke-mld5-false-uv-audio", 1, fileCheck<runMld5FalseUvAudioSmoke> },
        { "--smoke-mld5-continuous-audio", 1, fileCheck<runMld5ContinuousAudioSmoke> },
        { "--smoke-mld5-recovered", 1, commandMld5Recovered },
        { "--smoke-mld5-picker", 1, fileCheck<&MainComponent::diagnosticMld5Picker> },
        { "--smoke-mld5-render-order-ui", 1, fileCheck<&MainComponent::diagnosticMld5RenderOrderUi> },
        { "--smoke-mld5-continuous-plan", 1, fileCheck<runMld5ContinuousSourcePlanSmoke> },
        { "--smoke-wcs-native", 2, twoFileCheck<runWcsNativeSmoke> },
        { "--smoke-native-crossfade-handle", 1, fileCheck<runNativeCrossfadeHandleSmoke> },
        { "--smoke-native-linked-envelope", 1, fileCheck<runNativeLinkedEnvelopeSmoke> },
        { "--smoke-native-rendered-waveform", 1, commandNativeRenderedWaveform },
        { "--smoke-native-note-move", 1, fileCheck<&MainComponent::diagnosticNativeNoteMove, 3> },
        { "--smoke-native-source-pitch-restore", 1, fileCheck<runNativeSourcePitchRestoreSmoke> },
        { "--smoke-native-audio-overlap-focus", 1, fileCheck<runNativeAudioOverlapFocusSmoke> },
        { "--smoke-native-audio-overlap", 1, fileCheck<runNativeAudioOverlapSmoke> },
        { "--smoke-native-linked-pitch", 1, fileCheck<runNativeLinkedPitchSmoke> },
        { "--smoke-source-breathiness", 1, commandSourceBreathiness },
        { "--smoke-native-sparse-pitch", 1, fileCheck<runNativeSparsePitchSmoke> },
        { "--smoke-native-point-first", 1, commandNativePointFirst },
        { "--smoke-native-unpitched-regions", 1, commandNativeUnpitchedRegions },
        { "--smoke-native-consonant-display", 1, commandNativeConsonantDisplay },
        { "--smoke-native-pitch-visibility", 1, fileCheck<runNativePitchVisibilitySmoke> },
        { "--smoke-native-reference-pitch", 1, commandNativeReferencePitch },
        { "--smoke-native-audio-link", 1, fileCheck<runNativeAudioLinkSmoke> },
        { "--smoke-native-note-separation", 1, commandNativeNoteSeparation },
        { "--smoke-native-separation-ui", 1, commandNativeSeparationUi },
        { "--smoke-native-note-join", 1, commandNativeNoteJoin },
        { "--smoke-native-trim-expand", 1, commandNativeTrimExpand },
        { "--smoke-native-trim-edges", 1, fileCheck<runNativeTrimEdgesSmoke> },
        { "--smoke-legacy-native-source-usage", 1, commandLegacyNativeSourceUsage },
        { "--smoke-native-audio-trim", 1, fileCheck<runNativeAudioTrimSmoke> },
        { "--smoke-native-audio-disconnect", 1, fileCheck<runNativeAudioDisconnectSmoke> },
        { "--smoke-native-note-copy-paste", 1, fileCheck<&MainComponent::diagnosticNativeNoteCopyPaste> },
        { "--smoke-native-import-performance", 2, commandNativeImportPerformance },
        { "--smoke-native-source-pitch", 2, twoFileCheck<&MainComponent::diagnosticNativeSourcePitch, 3> },
        { "--smoke-native-waveform-preview", 1, fileCheck<&MainComponent::diagnosticNativeWaveformPreview, 3> },
        { "--smoke-native-seam-ui", 2, commandNativeSeamUi },
        { "--smoke-native-import-display", 2, commandNativeImportDisplay },
        { "--smoke-native-boundary-stretch", 1, fileCheck<runNativeBoundaryStretchSmoke> },
        { "--smoke-native-gap-stretch", 1, commandNativeGapStretch },
        { "--smoke-native-initial-pitch", 1, fileCheck<runNativeInitialPitchSmoke> },
        { "--smoke-native-loudness", 1, fileCheck<&MainComponent::diagnosticNativeLoudness> },
        { "--smoke-native-virtual-groups", 3, commandNativeVirtualGroups },
    };
    return cases;
}
}
