#include "SmokeCommand.h"
#include "../MainComponent.h"
#include "../OttoMaterialMigration.h"
#include "../Pinyin.h"
#include "../backend/McpServer.h"
#include "../backend/AnalysisService.h"
#include "../backend/UtauRenderer.h"
#include "../backend/NsfHifiganRenderer.h"
#include "../AudioEngine.h"
#include "../OtoWaveformEditorComponent.h"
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
#include "OttoMaterialSmoke.h"
#include "MaterialBindingSmoke.h"
#include "MaterialAnnotationSmoke.h"
#include "MaterialInsertionSmoke.h"
#include "MaterialAssetTreeSmoke.h"
#include "UnifiedMaterialEditorSmoke.h"
#include "MaterialFormatAutoSmoke.h"
#include "MaterialTopologySmoke.h"
#include "MaterialTopologyAudioSmoke.h"
#include "MaterialSourceReplacementSmoke.h"
#include "MaterialPronunciationCatalogSmoke.h"
#include "MainSourceReplacementUiSmoke.h"
#include "LocalMaterialScopeSmoke.h"
#include "NoteMaterialLocalOverrideSmoke.h"
#include "CommunityDatasetSmoke.h"
#include "MaterialSourceAnalysisCacheSmoke.h"
#include "MaterialModelIdentitySmoke.h"
#include "MaterialLibraryFlowSmoke.h"
#include "ProjectMaterialRegistrationSmoke.h"
#include "ProjectMaterialRegistrationModelSmoke.h"
#include "ProjectMaterialRegistrationFactsSmoke.h"
#include "CommunityDatasetImportGuiSmoke.h"
#include "MainMaterialVariantHandoffSmoke.h"
#include "MainProjectRegistrationUiSmoke.h"
#include "CommunityDatasetMenuSmoke.h"
#include "MaterialVariantSmoke.h"
#include "TranslationFileSmoke.h"
#include "AssetContextSmoke.h"
#include "ProjectMaterialMemorySmoke.h"
#include "VariantAssetUiSmoke.h"
#include "MaterialRootRegistrationSmoke.h"
#include "HamoodUtauSmoke.h"
#include "ProjectVoicebankAssetsSmoke.h"
#include "AssetAudioSmoke.h"
#include "TtsMaterialImportSmoke.h"
#include "NativeAutomaticMaterialSmoke.h"
#include "TtsPluginSmoke.h"
#include "ManualMaterialJoinSmoke.h"
#include "JapaneseInferenceModeSmoke.h"
#include "JapaneseInferenceDialogSmoke.h"
#include "JapaneseAnnotationSafetySmoke.h"

namespace hachi { bool materialJapaneseLanguageSmoke(const juce::File&, const juce::File&, const juce::File&); }

namespace hachi::cli
{
static void commandMainProjectRegistrationUi(const juce::StringArray& arguments, Session&)
{
    auto component=std::make_unique<MainComponent>();
    setCommandExitCode(component->diagnosticProjectRegistrationUi(juce::File(arguments[1].unquoted())) ? 0 : 4);
    component.reset();scheduleCommandQuit();
}

static void commandMaterialSourceCache(const juce::StringArray& arguments, Session&)
{
    const auto output = juce::File(arguments[1].unquoted());
    const bool ok = runMaterialModelIdentitySmoke(output) && runMaterialSourceAnalysisCacheSmoke(output);
    completeCommand(ok ? 0 : 4);
}

static void commandProjectMaterialMemory(const juce::StringArray& arguments, Session&)
{
    runProjectMaterialMemorySmoke(juce::File(arguments[1].unquoted()), [](bool ok)
    { completeCommand(ok ? 0 : 4); });
}

static void commandTranslationFile(const juce::StringArray& arguments, Session&)
{
    const auto output = juce::File(arguments[1].unquoted());
    setCommandExitCode((arguments[0] == "--smoke-translation-file"
        ? runTranslationFileSmoke(output) : runTranslationNoFileSmoke(output)) ? 0 : 4);
    juce::JUCEApplicationBase::quit();
}

static void commandCommunityDataset(const juce::StringArray& arguments, Session&)
{
    setCommandExitCode(runCommunityDatasetSmoke(juce::File(arguments[1].unquoted()),
        arguments.size() >= 3 ? juce::File(arguments[2].unquoted()) : juce::File{}) ? 0 : 4);
    scheduleCommandQuit();
}

static void commandCommunityImportGui(const juce::StringArray& arguments, Session&)
{
    runCommunityDatasetImportGuiSmoke(juce::File(arguments[1].unquoted()),juce::File(arguments[2].unquoted()),
        [](bool ok){completeCommand(ok ? 0 : 4);});
}

static void commandMainMaterialVariants(const juce::StringArray& arguments, Session&)
{
    auto component=std::make_unique<MainComponent>();
    setCommandExitCode(component->diagnosticMaterialVariantHandoffUi(juce::File(arguments[1].unquoted())) ? 0 : 4);
    component.reset();scheduleCommandQuit();
}

static void commandMainSourceReplacementUi(const juce::StringArray& arguments, Session&)
{
    auto component = std::make_unique<MainComponent>();
    setCommandExitCode(component->diagnosticMaterialSourceReplacementUi(
        juce::File(arguments[1].unquoted()),juce::File(arguments[2].unquoted())) ? 0 : 4);
    component.reset();
    scheduleCommandQuit();
}

static void commandOttoMaterial(const juce::StringArray& arguments, Session&)
{
    const auto output = arguments.size() >= 2
        ? juce::File(arguments[1].unquoted())
        : juce::File::getSpecialLocation(juce::File::tempDirectory);
    completeCommand(runOttoMaterialSmoke(output) ? 0 : 4);
}

static void commandHamoodUtau(const juce::StringArray& arguments, Session&)
{
    const auto ok=runHamoodUtauSmoke(juce::File(arguments[1].unquoted()),juce::File(arguments[2].unquoted()),juce::File(arguments[3].unquoted()));
    completeCommand(ok ? 0 : 4);
}

static void commandTtsPlugin(const juce::StringArray& arguments, Session&)
{
    const auto supplied = arguments.size() > 2 ? juce::File(arguments[2].unquoted()) : juce::File{};
    const bool ok=runTtsPluginSmoke(juce::File(arguments[1].unquoted()),supplied);
    completeCommand(ok?0:4);
}

static void commandMaterialJapaneseLanguage(const juce::StringArray& arguments, Session&)
{
    const bool ok = materialJapaneseLanguageSmoke(juce::File(arguments[1]), juce::File(arguments[2]), juce::File(arguments[3]));
    completeCommand(ok ? 0 : 4);
}

static void commandJapanesePackaged(const juce::StringArray& arguments, Session&)
{
    const juce::File input(arguments[2].unquoted());
    const auto hash=juce::SHA256(input).toHexString();
    JapaneseAutoAnnotation::Result result;juce::String error;
    backend::OrtExecutionConfig execution;execution.requested=backend::InferenceBackend::cpu;execution.intraOpThreads=4;
    const auto modelRoot=JapaneseAutoAnnotation::defaultModelRoot();
    const bool inferred=JapaneseAutoAnnotation::preview(input,{},execution,result,error);
    const bool missing=arguments.size()>3&&arguments[3]=="missing";
    const bool ok=juce::SHA256(input).toHexString()==hash
        &&(missing?(!inferred&&!result.ready&&error.containsIgnoreCase("incomplete")&&!modelRoot.exists()):(inferred&&result.ready&&!result.rows.empty()));
    const juce::File out(arguments[1].unquoted());out.createDirectory();
    out.getChildFile("packaged-models.txt").replaceWithText("success="+juce::String(int(ok))+"\nmodels="+modelRoot.getFullPathName()+"\n"+error);
    completeCommand(ok?0:4);
}

static void commandMainCommunity(const juce::StringArray& arguments, Session&)
{
    auto component=std::make_shared<MainComponent>();
    component->diagnosticCommunityImport(juce::File(arguments[1].unquoted()), [component](bool ok) { completeCommand(ok?0:4); });
}

static void commandMainJapanese(const juce::StringArray& arguments, Session&)
{
    auto component=std::make_shared<MainComponent>();
    component->diagnosticJapaneseAnnotation(juce::File(arguments[1].unquoted()), juce::File(arguments[2].unquoted()), juce::File(arguments[3].unquoted()), [component](bool ok) { completeCommand(ok?0:4); });
}

static void commandJapaneseDialog(const juce::StringArray& arguments, Session&)
{
    runJapaneseInferenceDialogSmoke(juce::File(arguments[1].unquoted()), juce::File(arguments[2].unquoted()), juce::File(arguments[3].unquoted()), [](bool ok) { completeCommand(ok?0:4); });
}

static void commandJapaneseSafety(const juce::StringArray& arguments, Session&)
{
    const bool ok=runJapaneseAnnotationSafetySmoke(juce::File(arguments[1].unquoted()), juce::File(arguments[2].unquoted()), juce::File(arguments[3].unquoted()));
    completeCommand(ok?0:4);
}

static void commandJapaneseModes(const juce::StringArray& arguments, Session&)
{
    const bool ok = runJapaneseInferenceModeSmoke(juce::File(arguments[1].unquoted()), arguments.size()>2?juce::File(arguments[2].unquoted()):juce::File{}, arguments.size()>3?juce::File(arguments[3].unquoted()):juce::File{});
    completeCommand(ok?0:4);
}

static void commandNativeAutoMaterial(const juce::StringArray& arguments, Session&)
{
    const auto ok = runNativeAutomaticMaterialSmoke(juce::File(arguments[1].unquoted()),
        arguments.size() > 2 ? juce::File(arguments[2].unquoted()) : juce::File{});
    completeCommand(ok ? 0 : 4);
}

static void commandManualMaterialJoin(const juce::StringArray& arguments, Session&)
{
    const auto ok = runManualMaterialJoinSmoke(juce::File(arguments[1].unquoted()));
    setCommandExitCode(ok ? 0 : 4); juce::JUCEApplicationBase::quit();
}

static void commandTtsMaterialImport(const juce::StringArray& arguments, Session&)
{
    auto component=std::make_shared<MainComponent>();
    juce::Timer::callAfterDelay(100,[component,arguments] {
        component->diagnosticTtsMaterialImport(juce::File(arguments[1].unquoted()),juce::File(arguments[2].unquoted()),
            [component](bool ok) {setCommandExitCode(ok?0:4);juce::MessageManager::callAsync([component]{juce::JUCEApplicationBase::quit();});});
    });
}

static void commandAssetAudio(const juce::StringArray& arguments, Session&)
{
    auto component = std::make_shared<MainComponent>();
    juce::Timer::callAfterDelay(100, [component, arguments]
    {
        component->diagnosticAssetAudio(juce::File(arguments[1].unquoted()),
            juce::File(arguments[2].unquoted()), [component](bool ok)
            {
                setCommandExitCode(ok ? 0 : 4);
                juce::MessageManager::callAsync([component] { juce::JUCEApplicationBase::quit(); });
            });
    });
}

static void commandAssetSearch(const juce::StringArray& arguments, Session&)
{
    runAssetSearchSmoke(juce::File(arguments[1].unquoted()), [](bool ok)
    {
        completeCommand(ok ? 0 : 4);
    });
}

std::span<const Command> libraryCommands()
{
    static constexpr Command cases[] {
        { "--smoke-main-project-registration-ui", 1, commandMainProjectRegistrationUi },
        { "--smoke-community-dataset-menu", 1, fileCheck<runCommunityDatasetMenuSmoke> },
        { "--smoke-material-source-cache", 1, commandMaterialSourceCache },
        { "--smoke-material-library-flow", 2, twoFileCheck<runMaterialLibraryFlowSmoke> },
        { "--smoke-material-root-registration", 1, fileCheck<runMaterialRootRegistrationSmoke> },
        { "--smoke-variant-asset-ui", 1, fileCheck<runVariantAssetUiSmoke> },
        { "--smoke-project-material-memory", 1, commandProjectMaterialMemory },
        { "--smoke-asset-context", 1, fileCheck<assetContextSmoke> },
        { "--smoke-translation-file", 1, commandTranslationFile },
        { "--smoke-translation-no-file", 1, commandTranslationFile },
        { "--smoke-file-only-translation-ui", 1, fileCheck<&MainComponent::diagnosticFileOnlyTranslationUi> },
        { "--smoke-material-variants", 1, fileCheck<runMaterialVariantSmoke> },
        { "--smoke-community-dataset", 1, commandCommunityDataset },
        { "--smoke-community-import-gui", 2, commandCommunityImportGui },
        { "--smoke-registration-facts", 1, fileCheck<runProjectMaterialRegistrationFactsSmoke> },
        { "--smoke-main-material-variants", 1, commandMainMaterialVariants },
        { "--smoke-project-material-registration-model", 1, fileCheck<runProjectMaterialRegistrationModelSmoke> },
        { "--smoke-project-material-registration", 1, fileCheck<runProjectMaterialRegistrationSmoke> },
        { "--smoke-note-material-local-override", 1, fileCheck<runNoteMaterialLocalOverrideSmoke> },
        { "--smoke-local-material-scope", 1, fileCheck<runLocalMaterialScopeSmoke> },
        { "--smoke-material-pronunciation-catalog", 1, fileCheck<runMaterialPronunciationCatalogSmoke> },
        { "--smoke-material-source-replacement", 1, fileCheck<runMaterialSourceReplacementSmoke> },
        { "--smoke-material-topology-audio", 1, fileCheck<runMaterialTopologyAudioSmoke> },
        { "--smoke-main-source-replacement-ui", 2, commandMainSourceReplacementUi },
        { "--smoke-material-topology", 1, fileCheck<runMaterialTopologySmoke> },
        { "--smoke-material-format-auto", 1, fileCheck<runMaterialFormatAutoSmoke> },
        { "--smoke-unified-material-editor", 1, fileCheck<runUnifiedMaterialEditorSmoke> },
        { "--smoke-material-insertion", 1, fileCheck<runMaterialInsertionSmoke> },
        { "--smoke-material-asset-tree", 1, fileCheck<runMaterialAssetTreeSmoke> },
        { "--smoke-material-annotation", 1, fileCheck<runMaterialAnnotationSmoke> },
        { "--smoke-material-binding", 1, fileCheck<runMaterialBindingSmoke> },
        { "--smoke-otto-material", 0, commandOttoMaterial },
        { "--smoke-hamood-utau", 3, commandHamoodUtau },
        { "--smoke-hamood", 1, fileCheck<&MainComponent::diagnosticHamood> },
        { "--smoke-tts-plugin", 1, commandTtsPlugin },
        { "--smoke-material-japanese-language", 3, commandMaterialJapaneseLanguage },
        { "--smoke-japanese-packaged", 2, commandJapanesePackaged },
        { "--smoke-main-community", 1, commandMainCommunity },
        { "--smoke-main-japanese", 3, commandMainJapanese },
        { "--smoke-japanese-dialog", 3, commandJapaneseDialog },
        { "--smoke-japanese-safety", 3, commandJapaneseSafety },
        { "--smoke-japanese-modes", 1, commandJapaneseModes },
        { "--smoke-native-auto-material", 1, commandNativeAutoMaterial },
        { "--smoke-manual-material-join", 1, commandManualMaterialJoin },
        { "--smoke-native-auto-material-ui", 1, fileCheck<&MainComponent::diagnosticNativeAutoMaterialUi> },
        { "--smoke-tts-material-import", 2, commandTtsMaterialImport },
        { "--smoke-asset-audio", 2, commandAssetAudio },
        { "--smoke-project-voicebank-assets", 1, fileCheck<runProjectVoicebankAssetsSmoke> },
        { "--smoke-asset-search", 1, commandAssetSearch },
    };
    return cases;
}
}
