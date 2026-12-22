#include "SmokeCommand.h"
#include "../MainComponent.h"
#include "../OttoMaterialMigration.h"
#include "../Pinyin.h"
#include "../backend/McpServer.h"
#include "../backend/UtauRenderer.h"
#include "../backend/UstImporter.h"
#include "../backend/NsfHifiganRenderer.h"
#include "../AudioEngine.h"
#include "../OtoWaveformEditorComponent.h"
#include "../VoicebankSettingsComponent.h"
#include "../PianoRollComponent.h"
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
#include "DiffSingerCacheSmoke.h"
#include "UstxImporterSmoke.h"
#include "OtoProvenanceSmoke.h"
#include "../MaterialCollection.h"
#include "MaterialCollectionSmoke.h"
#include "UtauSelectionScopeSmoke.h"
#include "VoicebankFamilySmoke.h"
#include "UtauResamplerSettingsSmoke.h"
#include "OtoAudioSmoke.h"
#include "WcsNativeSmoke.h"
#include "CvvcLayoutCacheSmoke.h"
#include "HifisamplerEnvelopeSmoke.h"
#include "CvvcLinearProjectSmoke.h"
#include "CvvcPitchProjectSmoke.h"
#include "UtauOverlapPitchSmoke.h"
#include "OtoContinuitySmoke.h"
#include "ModelessOtoSmoke.h"
#include "UtauSelectionPlaybackSmoke.h"
#include "UstFidelitySmoke.h"
#include "OtoSpectrumSmoke.h"
#include "OtoOverlapSmoke.h"
#include "MouToJieSmoke.h"
#include "VoicebankMultiselectSmoke.h"
#include "NsfPickerSmoke.h"
#include "VoicebankSelectionSmoke.h"
#include "VoicebankImportSmoke.h"
#include "NsfRegionsSmoke.h"
#include "NsfProjectNoteSmoke.h"
#include "ChineseCvvcSmoke.h"
#include "DiffSingerSmoke.h"
#include "DiffSingerPitchReferenceSmoke.h"
#include "DiffSingerPitchRestoreSmoke.h"
#include "DiffSingerPitchHandlesSmoke.h"
#include "DiffSingerPitchPersistenceSmoke.h"
#include "DiffSingerInferenceSmoke.h"
#include "DiffSingerUiSmoke.h"
#include "DiffSingerTimingSmoke.h"
#include "DiffSingerConsonantSmoke.h"
#include "DiffSingerHistoryPlaybackSmoke.h"
#include "DiffSingerExpressionsSmoke.h"
#include "DiffSingerParametersSmoke.h"
#include "DiffSingerParameterRetakeSmoke.h"
#include "DiffSingerPitchOffsetSmoke.h"

namespace hachi::cli
{
static void commandMaterialCollection(const juce::StringArray& arguments, Session&)
{
    auto component = std::make_shared<MainComponent>();
    component->diagnosticMaterialCollection(juce::File(arguments[1].unquoted()), [component](bool ok)
    {
        setCommandExitCode(ok ? 0 : 4);
        juce::MessageManager::callAsync([component]{ juce::JUCEApplicationBase::quit(); });
    });
}

static void commandUtauSelectionScope(const juce::StringArray& arguments, Session&)
{
    auto component = std::make_unique<MainComponent>();
    setCommandExitCode(component->diagnosticUtauSelectionScope(juce::File(arguments[1].unquoted())) ? 0 : 4);
    component.reset();
    scheduleCommandQuit();
}

static void commandDiffsingerPitchPersistence(const juce::StringArray& arguments, Session&)
{
    MainComponent component;
    const auto ok=component.diagnosticPitchPersistence(juce::File(arguments[1].unquoted()),
        juce::File(arguments[2].unquoted()),arguments.size()>3&&arguments[3]=="--reopen");
    completeCommand(ok ? 0 : 4);
}

static void commandDiffsingerParameterRetake(const juce::StringArray& arguments, Session&)
{
    auto component=std::make_shared<MainComponent>();
    component->diagnosticParameterRetake(juce::File(arguments[1].unquoted()),juce::File(arguments[2].unquoted()),[component](bool ok) {
        setCommandExitCode(ok?0:4);juce::MessageManager::callAsync([component]{juce::JUCEApplicationBase::quit();});
    });
}

static void commandDiffsingerCache(const juce::StringArray& arguments, Session&)
{
    completeCommand(runDiffSingerCacheSmoke(juce::File(arguments[1]),juce::File(arguments[2]),arguments[3]=="reopen")?0:4);
}

static void commandDiffsingerParameters(const juce::StringArray& arguments, Session&)
{
    setCommandExitCode(runDiffSingerParametersSmoke(juce::File(arguments[1]), arguments.size()>2 ? juce::File(arguments[2]) : juce::File{}) ? 0 : 4);
    scheduleCommandQuit();
}

static void commandDiffsingerExpressions(const juce::StringArray&, Session&)
{
    const auto ok = runDiffSingerExpressionsSmoke();
    completeCommand(ok ? 0 : 4);
}

static void commandDiffsingerUi(const juce::StringArray& arguments, Session&)
{
    runDiffSingerUiSmoke(juce::File(arguments[1].unquoted()), juce::File(arguments[2].unquoted()), [](bool ok)
    {
        completeCommand(ok ? 0 : 4);
    }, arguments[0] == "--smoke-diffsinger-timing-selection");
}

static void commandChineseCvvc(const juce::StringArray& arguments, Session&)
{
    MainComponent component;
    const auto ok = component.diagnosticChineseCvvc(juce::File(arguments[1].unquoted()),
        arguments.size() >= 3 ? juce::File(arguments[2].unquoted()) : juce::File{});
    completeCommand(ok ? 0 : 4);
}

static void commandWcsNonloop(const juce::StringArray& arguments, Session&)
{
    const auto ok = backend::runWcsNonLoopSmoke(juce::File(arguments[1].unquoted()),
        juce::File(arguments[2].unquoted()), arguments.size() > 3 ? juce::File(arguments[3].unquoted()) : juce::File{});
    completeCommand(ok ? 0 : 4);
}

static void commandHifisampler(const juce::StringArray& arguments, Session&)
{
    const auto runner = arguments[0] == "--smoke-hifishifter-mel"
        ? hachi::backend::runHiFiShifterMelSmoke : hachi::backend::runHifisamplerSmoke;
    const auto ok = runner(juce::File(arguments[1].unquoted()), juce::File(arguments[2].unquoted()));
    completeCommand(ok ? 0 : 4);
}

static void commandNsfPitchTransitions(const juce::StringArray& arguments, Session&)
{
    const auto ok=backend::runNsfPitchTransitionsSmoke(juce::File(arguments[1].unquoted()),juce::File(arguments[2].unquoted()));
    completeCommand(ok ? 0 : 4);
}

static void commandNsfPicker(const juce::StringArray&, Session&)
{
    MainComponent component;
    const auto ok = component.diagnosticNsfPicker();
    std::cout << "nsf_picker=" << ok << std::endl;
    completeCommand(ok ? 0 : 4);
}

static void commandVoicebankMultiselect(const juce::StringArray& arguments, Session&)
{
    auto test = std::make_shared<VoicebankMultiselectSmoke>(juce::File(arguments[1].unquoted()),
        arguments.size() >= 3 ? juce::File(arguments[2].unquoted()) : juce::File{});
    test->run([](bool ok) { setCommandExitCode(ok ? 0 : 3); juce::JUCEApplicationBase::quit(); });
}

static void commandModelessOto(const juce::StringArray& arguments, Session&)
{
    MainComponent component;const auto ok=component.diagnosticModelessOto(juce::File(arguments[1].unquoted()));
    std::cout<<"modeless_oto="<<ok<<std::endl;completeCommand(ok?0:3);
}

static void commandUtauSelectionPlayback(const juce::StringArray& arguments, Session&)
{
    MainComponent component;
    const juce::File folder(arguments[1].unquoted());
    const auto probe = arguments.size() > 2 ? juce::File(arguments[2].unquoted())
                                              : folder.getChildFile("priority_resampler_probe.exe");
    const bool ok = component.diagnosticUtauSelectionPlayback(folder, probe);
    completeCommand(ok ? 0 : 3);
}

static void commandOtoContinuity(const juce::StringArray& arguments, Session&)
{
    MainComponent component;const auto ok=component.diagnosticOtoContinuity(juce::File(arguments[1].unquoted()),arguments.size()>2?juce::File(arguments[2].unquoted()):juce::File{});
    std::cout<<"oto_continuity="<<ok<<std::endl;completeCommand(ok?0:3);
}

static void commandCvvcLayoutCache(const juce::StringArray& arguments, Session&)
{
    CvvcLayoutCacheSmoke::start(juce::File(arguments[1].unquoted()),juce::File(arguments[2].unquoted()),[](bool ok)
    {completeCommand(ok?0:4);});
}

static void commandUstFidelity(const juce::StringArray& arguments, Session&)
{
    const auto ok=ustFidelitySmoke(juce::File(arguments[1].unquoted()),arguments.size()>2?juce::File(arguments[2].unquoted()):juce::File());completeCommand(ok?0:3);
}

static void commandUtauOverlapPitch(const juce::StringArray& arguments, Session&)
{
    completeCommand(utauOverlapPitchSmoke(juce::File(arguments[1].unquoted()),
        juce::File(arguments[2].unquoted()),arguments.size()>3?arguments[3]:juce::String("K2"))?0:4);
}

static void commandCvvcPitchProject(const juce::StringArray& arguments, Session&)
{
    completeCommand(cvvcPitchProjectSmoke(juce::File(arguments[1].unquoted()),
        juce::File(arguments[2].unquoted()),juce::File(arguments[3].unquoted()),arguments.size()>4?arguments[4]:juce::String("K2"))?0:4);
}

static void commandCvvcLinearProject(const juce::StringArray& arguments, Session&)
{
    completeCommand(cvvcLinearProjectSmoke(juce::File(arguments[1].unquoted()),
        juce::File(arguments[2].unquoted()),juce::File(arguments[3].unquoted()))?0:4);
}

static void commandHifisamplerEnvelope(const juce::StringArray& arguments, Session&)
{
    const auto file=[&](int i){return arguments.size()>i?juce::File(arguments[i].unquoted()):juce::File();};
    completeCommand(hifisamplerEnvelopeSmoke(file(1),file(2),file(3),file(4))?0:4);
}

static void commandNsfProjectNote(const juce::StringArray& arguments, Session&)
{
    const auto ok=runNsfProjectNoteSmoke(juce::File(arguments[1].unquoted()),juce::File(arguments[2].unquoted()),
        juce::File(arguments[3].unquoted()),arguments[4]);
    completeCommand(ok?0:4);
}

static void commandHfDaemonOwner(const juce::StringArray& arguments, Session&)
{
    // A test harness creates its own isolated stand-in server. It can
    // close this process normally or abruptly to verify Job ownership.
    const auto ok = backend::UtauRenderer::startHfDaemonIfNeeded(
        juce::File(arguments[1].unquoted()), arguments[2].getIntValue());
    std::cout << "owned_daemon_started=" << ok << std::endl;
    setCommandExitCode(ok ? 0 : 4);
    if (arguments.size() >= 4 && arguments[3] == "--quit")
        scheduleCommandQuit();
    else if (!ok) scheduleCommandQuit();
}

static void commandOtoAudio(const juce::StringArray& arguments, Session&)
{
    auto component = std::make_shared<MainComponent>();
    juce::Timer::callAfterDelay(100, [component, arguments]
    {
        component->diagnosticOtoAudio(juce::File(arguments[1].unquoted()), [component](bool ok)
        {
            setCommandExitCode(ok ? 0 : 4);
            juce::MessageManager::callAsync([component] { juce::JUCEApplicationBase::quit(); });
        });
    });
}

static void commandUtauResamplerSettings(const juce::StringArray& arguments, Session&)
{
    const auto ok = SettingsComponent::diagnosticResamplerSelection(juce::File(arguments[1].unquoted()));
    completeCommand(ok ? 0 : 4);
}

static void commandOtoSpectrum(const juce::StringArray& arguments, Session&)
{
    completeCommand((!otoSpectrumSmoke(juce::File(arguments[1]), arguments.size() >= 3
        ? juce::File(arguments[2]) : juce::File{})) ? 5 : 0);
}

std::span<const Command> synthesisCommands()
{
    static constexpr Command cases[] {
        { "--smoke-oto-provenance", 1, fileCheck<otoProvenanceSmoke> },
        { "--smoke-voicebank-family", 1, fileCheck<voicebankFamilySmoke> },
        { "--smoke-material-collection", 1, commandMaterialCollection },
        { "--smoke-utau-selection-scope", 1, commandUtauSelectionScope },
        { "--smoke-ustx-importer", 1, fileCheck<ustxImporterSmoke> },
        { "--smoke-diffsinger-pitch-offset", 1, fileCheck<&MainComponent::diagnosticPitchOffset> },
        { "--smoke-diffsinger-pitch-persistence", 2, commandDiffsingerPitchPersistence },
        { "--smoke-diffsinger-pitch-handles", 1, fileCheck<runDiffSingerPitchHandlesSmoke> },
        { "--smoke-diffsinger-pitch-restore", 1, fileCheck<&MainComponent::diagnosticPitchRestore> },
        { "--smoke-diffsinger-pitch-reference", 1, fileCheck<runDiffSingerPitchReferenceSmoke> },
        { "--smoke-diffsinger-inference", 2, twoFileCheck<runDiffSingerInferenceSmoke> },
        { "--smoke-diffsinger-parameter-retake", 2, commandDiffsingerParameterRetake },
        { "--smoke-diffsinger-cache", 3, commandDiffsingerCache },
        { "--smoke-diffsinger-parameters", 1, commandDiffsingerParameters },
        { "--smoke-diffsinger-expressions", 0, commandDiffsingerExpressions },
        { "--smoke-diffsinger-consonants", 2, twoFileCheck<runDiffSingerConsonantSmoke> },
        { "--smoke-diffsinger-history-playback", 2, twoFileCheck<&MainComponent::diagnosticDiffSingerHistoryPlayback> },
        { "--smoke-diffsinger-timing", 2, twoFileCheck<runDiffSingerTimingSmoke> },
        { "--smoke-diffsinger-ui", 2, commandDiffsingerUi },
        { "--smoke-diffsinger-timing-selection", 2, commandDiffsingerUi },
        { "--smoke-diffsinger", 2, twoFileCheck<runDiffSingerSmoke> },
        { "--smoke-chinese-cvvc", 1, commandChineseCvvc },
        { "--smoke-wcs-nonloop", 2, commandWcsNonloop },
        { "--smoke-hifisampler", 2, commandHifisampler },
        { "--smoke-hifishifter-mel", 2, commandHifisampler },
        { "--smoke-nsf-regions", 2, twoFileCheck<runNsfRegionsSmoke> },
        { "--smoke-nsf-pitch-transitions", 2, commandNsfPitchTransitions },
        { "--smoke-voicebank-import", 2, twoFileCheck<runVoicebankImportSmoke> },
        { "--smoke-voicebank-selection", 2, twoFileCheck<&MainComponent::diagnosticVoicebankSelection> },
        { "--smoke-nsf-picker", 0, commandNsfPicker },
        { "--smoke-voicebank-multiselect", 1, commandVoicebankMultiselect },
        { "--smoke-mou-to-jie", 1, fileCheck<mouToJieSmoke, 3> },
        { "--smoke-oto-overlap", 1, fileCheck<otoOverlapSmoke, 3> },
        { "--smoke-modeless-oto", 1, commandModelessOto },
        { "--smoke-utau-selection-playback", 1, commandUtauSelectionPlayback },
        { "--smoke-oto-continuity", 1, commandOtoContinuity },
        { "--smoke-cvvc-layout-cache", 2, commandCvvcLayoutCache },
        { "--smoke-wcs-case", 1, fileCheck<runWcsCaseSmoke> },
        { "--smoke-ust-fidelity", 1, commandUstFidelity },
        { "--smoke-utau-overlap-pitch", 2, commandUtauOverlapPitch },
        { "--smoke-cvvc-pitch-project", 3, commandCvvcPitchProject },
        { "--smoke-cvvc-linear-project", 3, commandCvvcLinearProject },
        { "--smoke-hifisampler-envelope", 1, commandHifisamplerEnvelope },
        { "--smoke-nsf-project-note", 4, commandNsfProjectNote },
        { "--smoke-hf-daemon-owner", 2, commandHfDaemonOwner },
        { "--smoke-oto-audio", 1, commandOtoAudio },
        { "--smoke-utau-resampler-settings", 1, commandUtauResamplerSettings, true },
        { "--smoke-oto-spectrum", 1, commandOtoSpectrum },
    };
    return cases;
}
}
