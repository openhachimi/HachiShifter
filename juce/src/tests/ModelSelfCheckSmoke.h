#pragma once
#include "../SettingsComponent.h"
#include "../backend/AnalysisService.h"
#include <iostream>

namespace hachi
{
bool SettingsComponent::diagnosticModelSelfCheck()
{
    juce::TemporaryFile settings(".settings"), model(".onnx");
    juce::PropertiesFile::Options options;
    options.applicationName = "HachiShifterNext";
    options.storageFormat = juce::PropertiesFile::storeAsXML;
    juce::PropertiesFile props(settings.getFile(), options);
    juce::AudioDeviceManager audio;
    I18n lang;
    SettingsComponent page(lang, audio, props, {});
    page.selectPage(2);
    bool ok = true;
    const auto check = [&](const char* name, bool pass)
    {
        std::cout << name << "=" << pass << std::endl;
        ok &= pass;
    };
    const auto text = [&] { return page.analysisStatus.getText(); };
    if (!page.recheckAnalysis.onClick)
    {
        const auto flag = juce::SystemStats::getEnvironmentVariable(
            "HACHI_UI_SETTINGS_ANALYSIS_STATUS", {}).trim().toLowerCase();
        check("check_disabled", (flag == "0" || flag == "off" || flag == "false")
            && text().isEmpty() && page.analysisStatus.getParentComponent() == nullptr);
        return ok;
    }
    const auto edit = [](juce::TextEditor& field, const juce::String& value)
    {
        field.setText(value, false);
        if (field.onTextChange) field.onTextChange();
    };
    const auto bundled = backend::AnalysisService::status({});
    const bool allPresent = bundled.gameModelReady && bundled.fcpeModelReady && bundled.onnxRuntimeReady;
    std::cout << "initial_status=" << text() << std::endl;
    check("initial_check", page.analysisStatusReady == allPresent
        && !text().contains("settings.analysis") && !text().contains("{"));
    check("settings_layout", page.analysisStatus.getHeight() >= 28 && page.recheckAnalysis.getHeight() >= 24
        && page.utauResamplerPath.getHeight() >= 28);
    const auto normal = text();
    const auto badPath = model.getFile().getFullPathName();
    edit(page.gamePath, badPath);
    check("missing_GAME_path", !page.analysisStatusReady && text().contains("GAME"));
    edit(page.gamePath, {});
    page.gameModel.setSelectedId(2, juce::sendNotificationSync);
    check("check_variant", text().contains("small") || page.analysisStatus.getTooltip().contains("small"));
    page.gameModel.setSelectedId(3, juce::sendNotificationSync);
    edit(page.fcpePath, badPath);
    check("missing_FCPE_path", !page.analysisStatusReady && text().contains("FCPE"));
    if (!model.getFile().replaceWithText("version https://git-lfs.github.com/spec/v1\noid sha256:123\n"))
        return false;
    page.recheckAnalysis.onClick();
    check("recheck_LFS_pointer", !page.analysisStatusReady && text().contains("FCPE")
        && page.analysisStatus.getTooltip().contains(badPath));
    edit(page.fcpePath, {});
    page.inference.setSelectedId(4, juce::sendNotificationSync);
    check("inference_fallback", !page.analysisStatusReady && page.inferenceDevice.isEnabled()
        && text().containsIgnoreCase(bundled.onnxRuntimeReady ? "CUDA" : "ONNX"));
    page.inference.setSelectedId(1, juce::sendNotificationSync);
    check("clear_restores_defaults", text() == normal && page.analysisStatusReady == allPresent
        && !page.inferenceDevice.isEnabled());
    check("read_only", !props.containsKey("algorithm.gamePath") && !props.containsKey("algorithm.fcpePath")
        && !props.containsKey("algorithm.inference") && !props.containsKey("algorithm.gameModel"));
    if (allPresent)
    {
        edit(page.gamePath, bundled.gameModelDirectory.getFullPathName());
        edit(page.fcpePath, bundled.fcpeModelPath.getParentDirectory().getFullPathName());
        check("explicit_models", page.analysisStatusReady && page.analysisStatus.getTooltip()
            .contains(bundled.fcpeModelPath.getFullPathName()));
        page.gameModel.setSelectedId(2, juce::sendNotificationSync);
        check("variant_mismatch", !page.analysisStatusReady && text().contains("small")
            && text().contains(bundled.gameModel));
    }
    return ok;
}
}
