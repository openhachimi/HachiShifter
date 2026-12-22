#include "SmokeCommand.h"
#include "../MainComponent.h"
#include "../OttoMaterialMigration.h"
#include "../Pinyin.h"
#include "../backend/McpServer.h"
#include "../backend/AnalysisService.h"
#include "../backend/UtauRenderer.h"
#include "../backend/UstImporter.h"
#include "../backend/NsfHifiganRenderer.h"
#include "../AudioEngine.h"
#include "../OtoWaveformEditorComponent.h"
#include "../VoicebankSettingsComponent.h"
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
#include "SingleEntryUiSmoke.h"
#include "UnifiedDrawActionSmoke.h"
#include "MidiExportScopeSmoke.h"
#include "TrackPitchScopeSmoke.h"
#include "OverlapSelectorSmoke.h"
#include "GraphPitchEditBatchSmoke.h"
#include "HostPitchProjectionSmoke.h"
#include "RegisteredProjectAudioSmoke.h"
#include "ClassicNoteScopeSmoke.h"
#include "TrackEditingInterfacesUiSmoke.h"
#include "TrackTypeSmoke.h"
#include "EmptyLyricPianoSmoke.h"
#include "IntegratedSmoke.h"
#include "TempoChangeSmoke.h"
#include "ProjectSharingSmoke.h"
#include "TimelinePitchSmoke.h"
#include "ScrollZoomSmoke.h"
#include "ClipSplitSmoke.h"
#include "ClipTrimSmoke.h"
#include "TimelineSelectionSmoke.h"
#include "ClipMergeSmoke.h"
#include "ClipGainKnobSmoke.h"
#include "TimelineNotePreviewSmoke.h"
#include "MelodyneTimingSmoke.h"
#include "AutoCrossfadeSmoke.h"
#include "PitchPointSelectionSmoke.h"
#include "EnvelopePointSelectionSmoke.h"
#include "PointGroupSmoke.h"
#include "PointFirstPitchSmoke.h"
#include "TrackGainEnvelopeSmoke.h"
#include "EmptyTuningClipSmoke.h"
#include "ClipEditorScopeSmoke.h"
#include "NoteHintsSmoke.h"
#include "NormalDisplaySmoke.h"
#include "ProjectSafetySmoke.h"
#include "UnsavedProjectSmoke.h"
#include "CrossRegionEditingSmoke.h"
#include "AdvancedEnvelopeSmoke.h"
#include "AdvancedEnvelopePanelSmoke.h"
#include "PianoTransportSmoke.h"
#include "DuplicateTrackSmoke.h"
#include "DuplicateTrackProjectSmoke.h"
#include "TrackReorderSmoke.h"
#include "DecibelInputSmoke.h"
#include "IndependentZoomSmoke.h"
#include "PlaybackRenderSmoke.h"
#include "GameDefaultsSmoke.h"
#include "OutputEngineSmoke.h"
#include "ClassicFlagUiSmoke.h"
#include "ContinuousFlagSmoke.h"
#include "WavExportSmoke.h"
#include "AccompanimentSmoke.h"
#include "AccompanimentTempoSmoke.h"

namespace hachi::cli
{
static void commandClipLength(const juce::StringArray& arguments, Session&)
{
    auto component = std::make_unique<MainComponent>();
    setCommandExitCode(component->diagnosticClipLength(juce::File(arguments[1].unquoted())) ? 0 : 4);
    component.reset();
    scheduleCommandQuit();
}

static void commandEngineViewCapabilities(const juce::StringArray& arguments, Session&)
{
    auto component = std::make_unique<MainComponent>();
    setCommandExitCode(component->diagnosticEngineViewCapabilities(juce::File(arguments[1].unquoted())) ? 0 : 4);
    component.reset();
    scheduleCommandQuit();
}

static void commandTrackEditingInterfacesUi(const juce::StringArray& arguments, Session&)
{
    auto component = std::make_unique<MainComponent>();
    setCommandExitCode(component->diagnosticTrackEditingInterfacesUi(juce::File(arguments[1].unquoted())) ? 0 : 4);
    component.reset();
    scheduleCommandQuit();
}

static void commandRegisteredProjectAudio(const juce::StringArray& arguments, Session&)
{
    completeCommand(runRegisteredProjectAudioSmoke(juce::File(arguments[1].unquoted()),
        juce::File(arguments[2].unquoted()),juce::File(arguments[3].unquoted())) ? 0 : 4);
}

static void commandSingleEntryUi(const juce::StringArray& arguments, Session&)
{
    auto component = std::make_unique<MainComponent>();
    setCommandExitCode(component->diagnosticSingleEntryUi(juce::File(arguments[1].unquoted())) ? 0 : 4);
    component.reset();
    scheduleCommandQuit();
}

static void commandAccompanimentTempo(const juce::StringArray& arguments, Session&)
{
    auto component = std::make_shared<MainComponent>();
    // Let the startup controls' async notifications settle before
    // installing the read-only test document.
    juce::Timer::callAfterDelay(100, [component, arguments]
    {
        component->diagnosticAccompanimentTempo(juce::File(arguments[1].unquoted()),
            arguments.size() > 2 ? juce::File(arguments[2].unquoted()) : juce::File(),
            [component](bool ok)
            {
                setCommandExitCode(ok ? 0 : 4);
                juce::MessageManager::callAsync([component] { juce::JUCEApplicationBase::quit(); });
            });
    });
}

static void commandWavExportOptions(const juce::StringArray& arguments, Session&)
{
    auto component = std::make_shared<MainComponent>();
    component->diagnosticWavExport(juce::File(arguments[1].unquoted()), [component](bool ok)
    {
        setCommandExitCode(ok ? 0 : 4);
        juce::MessageManager::callAsync([component] { juce::JUCEApplicationBase::quit(); });
    });
}

static void commandClassicFlagUi(const juce::StringArray& arguments, Session&)
{
    MainComponent component;
    const auto ok=component.diagnosticClassicFlagLane(arguments.size()>1
        ? juce::File(arguments[1].unquoted()) : juce::File{});
    completeCommand(ok ? 0 : 4);
}

static void commandOutputEngine(const juce::StringArray& arguments, Session&)
{
    MainComponent component;
    const auto ok = component.diagnosticOutputEngine(juce::File(arguments[1].unquoted()),
        juce::File(arguments[2].unquoted()), juce::File(arguments[3].unquoted()));
    completeCommand(ok ? 0 : 4);
}

static void commandHnCache(const juce::StringArray& arguments, Session&)
{
    const auto ok = hachi::backend::runHnsepCacheProbe(juce::File(arguments[1].unquoted()),
        juce::File(arguments[2].unquoted()), juce::File(arguments[3].unquoted()), arguments.contains("--force"));
    completeCommand(ok ? 0 : 4);
}

static void commandCrossRegionEditing(const juce::StringArray& arguments, Session&)
{
    MainComponent component;
    const auto ok=arguments[0]=="--smoke-cross-region-editing" ? component.diagnosticCrossRegionEditing(juce::File(arguments[1].unquoted())) : component.diagnosticHamoodPersistence(juce::File(arguments[1].unquoted()));
    std::cout << "update055=" << ok << std::endl;
    completeCommand(ok ? 0 : 4);
}

static void commandPianoTransport(const juce::StringArray& arguments, Session&)
{
    MainComponent component;
    const auto ok=component.diagnosticPianoTransport(juce::File(arguments[1].unquoted()),
        arguments.size()>2 ? juce::File(arguments[2].unquoted()) : juce::File{});
    completeCommand(ok?0:3);
}

static void commandDuplicateTrack(const juce::StringArray& arguments, Session&)
{
    MainComponent component;
    const juce::File folder(arguments[1].unquoted());
    bool ok = component.diagnosticDuplicateTrack(folder);
    if (ok && arguments.size() >= 3)
        ok = duplicateTrackProjectSmoke(juce::File(arguments[2].unquoted()), folder);
    completeCommand(ok ? 0 : 3);
}

static void commandAdvancedEnvelope(const juce::StringArray& arguments, Session&)
{
    MainComponent component;const auto ok=arguments[0]=="--smoke-advanced-envelope-panel"?component.diagnosticAdvancedEnvelopePanel(juce::File(arguments[1].unquoted())):component.diagnosticAdvancedEnvelope(juce::File(arguments[1].unquoted()));
    std::cout<<"advanced_envelope="<<ok<<std::endl;completeCommand(ok?0:3);
}

static void commandUnsavedProject(const juce::StringArray& arguments, Session&)
{
    auto component = std::make_shared<MainComponent>();
    component->diagnosticUnsavedProject(juce::File(arguments[1].unquoted()), [component](bool ok)
    {
        completeCommand(ok ? 0 : 4);
    });
}

static void commandProjectSafety(const juce::StringArray& arguments, Session&)
{
    MainComponent component;
    const auto ok = component.diagnosticProjectSafety(juce::File(arguments[1].unquoted()));
    std::cout << "project_safety=" << ok << std::endl;
    completeCommand(ok ? 0 : 4);
}

static void commandNormalDisplay(const juce::StringArray& arguments, Session&)
{
    MainComponent component;
    const auto ok = component.diagnosticNormalDisplay(juce::File(arguments[1].unquoted()));
    std::cout << "normal_display=" << ok << std::endl;
    completeCommand(ok ? 0 : 4);
}

static void commandNoteHints(const juce::StringArray& arguments, Session&)
{
    MainComponent component;
    const auto ok = component.diagnosticNoteHints(juce::File(arguments[1].unquoted()));
    std::cout << "note_hints=" << ok << std::endl;
    completeCommand(ok ? 0 : 4);
}

static void commandClipEditorScope(const juce::StringArray& arguments, Session&)
{
    MainComponent component;
    const auto ok = component.diagnosticClipEditorScope(juce::File(arguments[1].unquoted()));
    std::cout << "clip_editor_scope=" << ok << std::endl;
    completeCommand(ok ? 0 : 4);
}

static void commandEmptyTuningClip(const juce::StringArray& arguments, Session&)
{
    MainComponent component;
    const auto ok = component.diagnosticEmptyTuningClip(juce::File(arguments[1].unquoted()));
    std::cout << "empty_tuning_clip=" << ok << std::endl;
    completeCommand(ok ? 0 : 4);
}

static void commandTrackGainEnvelope(const juce::StringArray& arguments, Session&)
{
    MainComponent component;
    const auto ok = component.diagnosticTrackGainEnvelope(juce::File(arguments[1].unquoted()));
    std::cout << "track_gain_envelope=" << ok << std::endl;
    completeCommand(ok ? 0 : 4);
}

static void commandTimelineNotes(const juce::StringArray& arguments, Session&)
{
    MainComponent component;
    const auto ok = component.diagnosticTimelineNotes(juce::File(arguments[1].unquoted()));
    std::cout << "timeline_notes=" << ok << std::endl;
    completeCommand(ok ? 0 : 4);
}

static void commandClipGainKnob(const juce::StringArray& arguments, Session&)
{
    MainComponent component;
    const auto ok = component.diagnosticClipGainKnob(juce::File(arguments[1].unquoted()));
    std::cout << "clip_gain_knob=" << ok << std::endl;
    completeCommand(ok ? 0 : 4);
}

static void commandClipMerge(const juce::StringArray& arguments, Session&)
{
    MainComponent component;
    const auto ok = component.diagnosticClipMerge(juce::File(arguments[1].unquoted()));
    std::cout << "clip_merge=" << ok << std::endl;
    completeCommand(ok ? 0 : 4);
}

static void commandTimelineSelection(const juce::StringArray& arguments, Session&)
{
    hachi::MainComponent main;
    const auto ok = main.diagnosticTimelineSelection(juce::File(arguments[1].unquoted()));
    std::cout << "timeline_selection=" << ok << std::endl;
    completeCommand(ok ? 0 : 4);
}

static void commandClipTrim(const juce::StringArray& arguments, Session&)
{
    MainComponent component;
    const auto ok = component.diagnosticClipTrim(juce::File(arguments[1].unquoted()));
    std::cout << "clip_trim=" << ok << std::endl;
    completeCommand(ok ? 0 : 4);
}

static void commandClipSplit(const juce::StringArray& arguments, Session&)
{
    MainComponent component;
    const auto ok = component.diagnosticClipSplit(juce::File(arguments[1].unquoted()));
    std::cout << "clip_split=" << ok << std::endl;
    completeCommand(ok ? 0 : 4);
}

static void commandIndependentZoom(const juce::StringArray&, Session&)
{
    MainComponent component;
    const auto ok = component.diagnosticIndependentZoom();
    std::cout << "independent_zoom=" << ok << std::endl;
    completeCommand(ok ? 0 : 4);
}

static void commandPaneSplit(const juce::StringArray& arguments, Session&)
{
    MainComponent component;
    const bool valid = arguments[1] == "set" || arguments[1] == "restore";
    const bool isolated = juce::SystemStats::getEnvironmentVariable("HACHI_TEST_SETTINGS_DIR", {}).isNotEmpty();
    completeCommand(valid && isolated && component.diagnosticPanelSplit(arguments[1] == "restore") ? 0 : 4);
}

static void commandScrollZoom(const juce::StringArray& arguments, Session&)
{
    MainComponent component;
    const auto ok = component.diagnosticScrollZoom(juce::File(arguments[1].unquoted()));
    std::cout << "scroll_zoom=" << ok << std::endl;
    completeCommand(ok ? 0 : 4);
}

static void commandTempoChange(const juce::StringArray& arguments, Session&)
{
    runTempoChangeSmoke([](bool ok)
    {
        completeCommand(ok ? 0 : 4);
    }, arguments.size() > 1 ? juce::File(arguments[1].unquoted()) : juce::File());
}

static void commandTimelinePit(const juce::StringArray&, Session&)
{
    completeCommand(timelinePitchSmoke() ? 0 : 4);
}

static void commandMelodyneTiming(const juce::StringArray& arguments, Session&)
{
    completeCommand(runMelodyneTimingSmoke(juce::File(arguments[1]),
        juce::File(arguments[2])) ? 0 : 4);
}

static void commandIntegratedUi(const juce::StringArray& arguments, Session&)
{
    MainComponent component;
    const auto ok = component.diagnosticIntegratedLayout(juce::File(arguments[1].unquoted()));
    std::cout << "integrated_layout=" << ok << std::endl;
    completeCommand(ok ? 0 : 4);
}

static void commandIntegrated(const juce::StringArray&, Session&)
{
    completeCommand(runIntegratedSmoke() ? 0 : 4);
}

static void commandEnvelopePresets(const juce::StringArray& arguments, Session&)
{
    MainComponent window;window.setBounds(0,0,1280,760);
    juce::Image shot;
    const auto layout=window.diagnosticEnvelopePresetLayout(&shot);
    juce::File out(arguments[1].unquoted());
    out.deleteFile();
    juce::PNGImageFormat png;
    std::unique_ptr<juce::FileOutputStream> stream(out.createOutputStream());
    const auto written = stream != nullptr && png.writeImageToStream(shot, *stream);
    stream.reset();
    std::cout << "written=" << (written ? 1 : 0)
              << "|size=" << shot.getWidth() << "x" << shot.getHeight() << std::endl;
    scheduleCommandQuit();
}

static void commandGameDefaults(const juce::StringArray& arguments, Session&)
{
    completeCommand((!gameDefaultsSmoke(juce::File(arguments[1]))) ? 5 : 0);
}

std::span<const Command> editorCommands()
{
    static constexpr Command cases[] {
        { "--smoke-classic-note-scope", 1, fileCheck<runClassicNoteScopeSmoke> },
        { "--smoke-empty-lyric-piano", 1, fileCheck<emptyLyricPianoSmoke> },
        { "--smoke-track-types", 1, fileCheck<runTrackTypeSmoke> },
        { "--smoke-clip-length", 1, commandClipLength },
        { "--smoke-engine-view-capabilities", 1, commandEngineViewCapabilities },
        { "--smoke-track-editing-interfaces-ui", 1, commandTrackEditingInterfacesUi },
        { "--smoke-registered-project-audio", 3, commandRegisteredProjectAudio },
        { "--smoke-host-pitch-projection", 1, fileCheck<runHostPitchProjectionSmoke> },
        { "--smoke-graph-pitch-edit-batch", 1, fileCheck<runGraphPitchEditBatchSmoke> },
        { "--smoke-overlap-selector", 1, fileCheck<runOverlapSelectorSmoke> },
        { "--smoke-track-pitch-scope", 1, fileCheck<runTrackPitchScopeSmoke> },
        { "--smoke-midi-export-scope", 1, fileCheck<runMidiExportScopeSmoke> },
        { "--smoke-unified-draw-action", 1, fileCheck<runUnifiedDrawActionSmoke> },
        { "--smoke-single-entry-ui", 1, commandSingleEntryUi },
        { "--smoke-accompaniment-tempo", 1, commandAccompanimentTempo },
        { "--smoke-accompaniment", 1, fileCheck<&MainComponent::diagnosticAccompaniment> },
        { "--smoke-wav-export-options", 1, commandWavExportOptions },
        { "--smoke-continuous-flag", 1, fileCheck<&MainComponent::diagnosticContinuousFlag> },
        { "--smoke-classic-flag-ui", 0, commandClassicFlagUi },
        { "--smoke-output-engine", 3, commandOutputEngine },
        { "--smoke-hn-cache", 3, commandHnCache },
        { "--smoke-cross-region-editing", 1, commandCrossRegionEditing },
        { "--smoke-hamood-persistence", 1, commandCrossRegionEditing },
        { "--smoke-piano-transport", 1, commandPianoTransport },
        { "--smoke-duplicate-track", 1, commandDuplicateTrack },
        { "--smoke-track-reorder", 1, fileCheck<&MainComponent::diagnosticTrackReorder, 3> },
        { "--smoke-decibel-input", 1, fileCheck<&MainComponent::diagnosticDecibelInput, 3> },
        { "--smoke-auto-crossfade", 1, fileCheck<runAutoCrossfadeSmoke> },
        { "--smoke-pitch-point-selection", 1, fileCheck<runPitchPointSelectionSmoke> },
        { "--smoke-point-group", 1, fileCheck<runPointGroupSmoke> },
        { "--smoke-envelope-point-selection", 1, fileCheck<runEnvelopePointSelectionSmoke> },
        { "--smoke-advanced-envelope", 1, commandAdvancedEnvelope },
        { "--smoke-advanced-envelope-panel", 1, commandAdvancedEnvelope },
        { "--smoke-playback-priority", 2, twoFileCheck<playbackRenderSmoke, 3> },
        { "--smoke-unsaved-project", 1, commandUnsavedProject },
        { "--smoke-track-editor-view", 1, fileCheck<&MainComponent::diagnosticTrackEditorView> },
        { "--smoke-project-safety", 1, commandProjectSafety },
        { "--smoke-normal-display", 1, commandNormalDisplay },
        { "--smoke-note-hints", 1, commandNoteHints },
        { "--smoke-clip-editor-scope", 1, commandClipEditorScope },
        { "--smoke-empty-tuning-clip", 1, commandEmptyTuningClip },
        { "--smoke-track-gain-envelope", 1, commandTrackGainEnvelope },
        { "--smoke-timeline-notes", 1, commandTimelineNotes },
        { "--smoke-clip-gain-knob", 1, commandClipGainKnob },
        { "--smoke-clip-merge", 1, commandClipMerge },
        { "--smoke-timeline-selection", 1, commandTimelineSelection },
        { "--smoke-clip-trim", 1, commandClipTrim },
        { "--smoke-clip-split", 1, commandClipSplit },
        { "--smoke-independent-zoom", 0, commandIndependentZoom },
        { "--smoke-pane-split", 1, commandPaneSplit, true },
        { "--smoke-scroll-zoom", 1, commandScrollZoom },
        { "--smoke-tempo-change", 0, commandTempoChange },
        { "--smoke-timeline-pit", 0, commandTimelinePit },
        { "--smoke-point-first-pitch", 2, twoFileCheck<pointFirstPitchSmoke> },
        { "--smoke-melodyne-timing", 2, commandMelodyneTiming },
        { "--smoke-integrated-ui", 1, commandIntegratedUi },
        { "--smoke-integrated", 0, commandIntegrated },
        { "--smoke-envelope-presets", 1, commandEnvelopePresets },
        { "--smoke-project-sharing", 1, fileCheck<projectSharingSmoke>, true },
        { "--smoke-game-defaults", 1, commandGameDefaults },
    };
    return cases;
}
}
