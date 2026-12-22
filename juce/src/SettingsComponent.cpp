#include "SettingsComponent.h"
#include "AudioEngine.h"
#include "VoicebankFolderChooser.h"
#include "backend/NsfHifiganRenderer.h"
#include "backend/DiffSingerRenderer.h"
#include "backend/AnalysisService.h"
#include "backend/AnalysisModelIdentity.h"
#include <algorithm>
#include <cmath>

namespace hachi
{
namespace
{
juce::String selectedGameVariant(int id)
{
    return id == 2 ? "small" : id == 1 ? "large" : "medium";
}

bool selectedGamePack(const backend::AnalysisConfig& config, const juce::File& pack)
{
    // Only the direct pack, its variant root or its models root is accepted.
    // An ancestor such as the application folder also contains the bundled
    // fallback, but it isn't the directory the service resolved it from.
    const auto& root = config.gameModelDirectory;
    if (root == juce::File{}) return false;
    if (root == pack) return true;
    const auto base = pack.getFileName().equalsIgnoreCase(config.gameModel)
        ? pack.getParentDirectory() : pack;
    return base == root || base == root.getChildFile("game");
}

// The settings page only checks the installation. Don't start an inference
// session or read hundreds of MB of weights while the user is typing.
bool readableOnnxFile(const juce::File& file)
{
    if (!file.hasFileExtension("onnx")) return false;
    juce::FileInputStream input(file);
    if (!input.openedOk()) return false;
    // Reject empty/truncated files and plain-text Git LFS pointers. This
    // deliberately does not assume a particular protobuf field order.
    unsigned char header[32] {};
    if (input.read(header, 32) != 32 || header[0] == 0) return false;
    return std::any_of(std::begin(header), std::end(header),
        [](unsigned char byte) { return byte < 32 || byte >= 128; });
}

juce::String invalidGameFile(const juce::File& directory)
{
    for (const auto* name : backend::AnalysisModelIdentity::gameFiles)
    {
        const auto file = directory.getChildFile(name);
        if (file.hasFileExtension("onnx"))
        {
            if (!readableOnnxFile(file)) return name;
            continue;
        }
        const auto json = juce::JSON::parse(file);
        const auto rate = static_cast<int>(json.getProperty("samplerate", 0));
        const auto step = static_cast<double>(json.getProperty("timestep", 0));
        if (rate <= 0 || !std::isfinite(step) || step <= 0) return name;
    }
    return {};
}
}

SettingsComponent::PathPicker::PathPicker()
{
    addAndMakeVisible(editor);
    addAndMakeVisible(browseButton);
    editor.setSelectAllWhenFocused(true);
    browseButton.onClick = [this]
    {
        if (onBrowse) onBrowse();
    };
}

void SettingsComponent::PathPicker::resized()
{
    auto area = getLocalBounds();
    auto buttonArea = area.removeFromRight(38);
    area.removeFromRight(5);
    editor.setBounds(area);
    browseButton.setBounds(buttonArea);
}

void SettingsComponent::PathPicker::setText(const juce::String& text)
{
    editor.setText(text, false);
}

juce::String SettingsComponent::PathPicker::getText() const
{
    return editor.getText().trim();
}

void SettingsComponent::PathPicker::setBrowseTooltip(const juce::String& text)
{
    browseButton.setTooltip(text);
}

void SettingsComponent::FormPage::addRow(juce::Label& label, juce::Component& editor,
                                         juce::Component* detail)
{
    addAndMakeVisible(label);
    addAndMakeVisible(editor);
    if (detail != nullptr) addChildComponent(detail);
    rows.push_back({ &label, &editor, 30, detail });
}

void SettingsComponent::FormPage::addWide(juce::Component& component, int height)
{
    addAndMakeVisible(component);
    rows.push_back({ nullptr, &component, height });
}

void SettingsComponent::FormPage::resized()
{
    auto area = getLocalBounds().reduced(18, 14);
    for (const auto& row : rows)
    {
        auto line = area.removeFromTop(row.height);
        area.removeFromTop(7);
        if (row.label != nullptr)
        {
            row.label->setBounds(line.removeFromLeft(210));
            line.removeFromLeft(10);
        }
        if (row.detail != nullptr && row.detail->isVisible())
        {
            const int width = row.detail->getWidth();
            if (line.getWidth() >= width + 100)
            {
                row.detail->setTopLeftPosition(line.removeFromRight(width).getPosition());
                line.removeFromRight(8);
            }
            else
            {
                auto next = area.removeFromTop(row.height);
                row.detail->setTopLeftPosition(next.removeFromRight(width).getPosition());
                area.removeFromTop(7);
            }
        }
        row.editor->setBounds(line);
    }
}

SettingsComponent::SettingsComponent(I18n& stringsToUse,
                                     juce::AudioDeviceManager& devicesToUse,
                                     juce::PropertiesFile& propertiesToUse,
                                     Applied appliedToUse)
    : strings(stringsToUse), devices(devicesToUse), properties(propertiesToUse),
      onApplied(std::move(appliedToUse))
{
    addAndMakeVisible(tabs);
    addAndMakeVisible(applyButton);

    language.addItem("zh-CN", 1);
    language.addItem("zh-TW", 2);
    language.addItem("ja-JP", 3);
    language.addItem("ko-KR", 4);
    language.addItem("en-US", 5);
    theme.setComponentID("settings-theme");
    theme.addItem(strings.text("settings.themeDark"), 1);
    theme.addItem(strings.text("settings.themeLight"), 2);
    interfacePage.addRow(languageLabel, language);
    interfacePage.addRow(themeLabel, theme);
    interfacePage.addRow(accentLabel, accent);
    interfacePage.addRow(accentLightLabel, accentLight);
    interfacePage.addRow(noteColourLabel, noteColour);
    interfacePage.addWide(showNoteLabels);
   #if JUCE_WINDOWS
    interfacePage.addWide(softwareRendering);
   #endif
    uiScale.setRange(0.6, 2.0, 0.1);
    uiScale.setSliderStyle(juce::Slider::LinearHorizontal);
    uiScale.setTextBoxStyle(juce::Slider::TextBoxRight, false, 48, 20);
    uiScale.setValue(1.0);
    interfacePage.addRow(uiScaleLabel, uiScale);
    openTranslations.setComponentID("settings-open-translations");
    reloadTranslations.setComponentID("settings-reload-translations");
    openTranslations.onClick = [this]
    {
        // Opening a hand-maintained file is read-only. Generate only when
        // absent; even malformed/partially edited TSV must not be overwritten.
        juce::String error; const auto file = I18n::translationFile();
        if (!file.existsAsFile()&&!I18n::exportTranslations(file, error)) { translationStatus.setText(error, juce::dontSendNotification); return; }
        file.startAsProcess();
        translationStatus.setText(file.getFullPathName(), juce::dontSendNotification);
    };
    reloadTranslations.onClick = [this]
    {
        const auto report = I18n::loadTranslations();
        auto text = strings.text("settings.translationsLoaded").replace("{count}", juce::String(report.overrides));
        if (report.rejected > 0 || !report.problems.isEmpty())
            text += "  |  " + strings.text("settings.translationsRejected").replace("{count}", juce::String(std::max(report.rejected, report.problems.size())))
                + "  " + report.problems[0];
        translationStatus.setText(text, juce::dontSendNotification);
        translationStatus.setTooltip(report.problems.joinIntoString("\n"));
        setTexts();
        if (onApplied) onApplied(); // the host re-reads every visible caption
    };
    interfacePage.addRow(translationLabel, openTranslations);
    interfacePage.addRow(translationReloadLabel, reloadTranslations);
    interfacePage.addWide(translationStatus);



    currentAudioDevice.setColour(juce::Label::backgroundColourId, Palette::background);
    currentAudioDevice.setColour(juce::Label::outlineColourId, Palette::border);
    currentAudioDevice.setJustificationType(juce::Justification::centredLeft);
    sampleRate.setEditableText(true);
    bufferSize.setEditableText(true);
    for (const auto value : { 32000, 44100, 48000, 88200, 96000, 192000 })
        sampleRate.addItem(juce::String(value) + " Hz", sampleRate.getNumItems() + 1);
    for (const auto value : { 32, 64, 128, 256, 512, 1024, 2048, 4096 })
        bufferSize.addItem(juce::String(value), bufferSize.getNumItems() + 1);
    audioPage.addRow(audioDeviceLabel, currentAudioDevice);
    audioPage.addRow(sampleRateLabel, sampleRate);
    audioPage.addRow(bufferSizeLabel, bufferSize);
    audioPage.addWide(advancedAudio);
    advancedAudio.onClick = [this] { openAdvancedAudioPanel(); };

    gameModel.addItem("large", 1);
    gameModel.addItem("small", 2);
    gameModel.addItem("medium", 3);
    inference.addItem("Auto", 1);
    inference.addItem("CPU", 2);
    inference.addItem("DirectML", 3);
    inference.addItem("CUDA", 4);
    inference.addItem("CoreML", 5);
    inferenceDevice.addItem("Auto", 1);
    for (int device = 0; device < 8; ++device)
        inferenceDevice.addItem("GPU " + juce::String(device), device + 2);
    const auto refreshInferenceDevice = [this]
    {
        const auto selected = inference.getSelectedId();
        inferenceDevice.setEnabled(selected == 3 || selected == 4);
    };
    inference.onChange = [this, refreshInferenceDevice]
    {
        refreshInferenceDevice();
        refreshAnalysisStatus();
    };
    algorithmPage.addRow(gamePathLabel, gamePath);
    algorithmPage.addRow(gameModelLabel, gameModel);
    algorithmPage.addRow(fcpePathLabel, fcpePath);
    algorithmPage.addRow(hifiganPathLabel, hifiganPath);
    algorithmPage.addRow(inferenceLabel, inference);
    algorithmPage.addRow(inferenceDeviceLabel, inferenceDevice);
    const auto showCheck = juce::SystemStats::getEnvironmentVariable(
        "HACHI_UI_SETTINGS_ANALYSIS_STATUS", {}).trim().toLowerCase();
    if (showCheck != "0" && showCheck != "false" && showCheck != "off")
    {
        analysisStatus.setJustificationType(juce::Justification::centredLeft);
        analysisStatus.setComponentID("settings-analysis-status");
        recheckAnalysis.setComponentID("settings-analysis-recheck");
        algorithmPage.addWide(analysisStatus, 34);
        algorithmPage.addWide(recheckAnalysis, 26);
        const auto check = [this] { refreshAnalysisStatus(); };
        gamePath.onTextChange = fcpePath.onTextChange = check;
        gameModel.onChange = inferenceDevice.onChange = check;
        recheckAnalysis.onClick = check;
    }
    algorithmPage.addRow(utauVoicebankLabel, utauVoicebankPath);
    utauOutputEngine.setComponentID("settings-utau-output-engine");
    utauOutputEngine.addItem("UTAU resampler / wavtool", 1);
    utauOutputEngine.addItem(juce::String::fromUTF8("HiFisampler（PC-NSF-HiFiGAN）"), 2);
    algorithmPage.addRow(utauOutputEngineLabel, utauOutputEngine);
    algorithmPage.addRow(utauWavtoolLabel, utauWavtoolPath);
    algorithmPage.addRow(utauResamplerLabel, utauResamplerPath);
    utauVoicebankPath.onBrowse = [this] { chooseUtauVoicebank(); };
    utauWavtoolPath.onBrowse = [this] { chooseUtauWavtool(); };
    utauResamplerPath.onBrowse = [this] { chooseUtauResampler(); };
    utauResamplerPath.onEdit([this] { updateUtauResampler(); });

    shortcutPreset.addItem("HachiShifter", 1);
    shortcutPreset.addItem("Melodyne", 2);
    shortcutPreset.addItem("UTAU", 3);
    // The wheel-action choice is gone: the wheel scrolls and ctrl zooms, so
    // there is no longer a decision to offer.  Leaving the box would be a
    // control that changes nothing, which is worse than one less setting.
    operationPage.addRow(shortcutLabel, shortcutPreset);
    operationPage.addWide(spacePlayback);
    operationPage.addWide(confirmDestructive);

    melodyneCompose.addItem("Ask", 1);
    melodyneCompose.addItem("Melodic tracks", 2);
    melodyneCompose.addItem("All tracks", 3);
    melodyneCompose.addItem("Audio only", 4);
    melodynePitchSource.addItem("Project data", 1);
    melodynePitchSource.addItem("GAME + FCPE / Native fallback", 2);
    importedAlgorithm.setComponentID("settings.import.algorithm");
    importedMld.setComponentID("settings.import.mld");
    importedMld.setSize(330, 30);
    importedAlgorithm.addItem("MLD", MldVariantPicker::modeItem);
    importedAlgorithm.addItem("PSOLA", psolaItem);
    importedAlgorithm.addItem("nsf-hifigan", 2);
    importedAlgorithm.addItem("WORLD", 3);
    importedAlgorithm.addItem("llsm2", 6);
    importedAlgorithm.onChange = [this]
    {
        refreshImportControls(importedStretchAlgorithm.getSelectedId());
    };
    importPage.addRow(melodyneComposeLabel, melodyneCompose);
    importPage.addRow(melodynePitchLabel, melodynePitchSource);
    importPage.addRow(importedAlgorithmLabel, importedAlgorithm, &importedMld);
    importPage.addRow(importedStretchAlgorithmLabel, importedStretchAlgorithm);
    importPage.addWide(preserveProjectEdits);
    importPage.addWide(locateMediaRecursively);

    const auto u8 = [](const char* s) { return juce::String::fromUTF8(s); };
    dsBackend.addItem(strings.text("Automatic (GPU preferred, CPU fallback)"), 1);
    dsBackend.addItem("CPU", 2); dsBackend.addItem("DirectML GPU", 3);
    for (int i = 0; i < 32; ++i) dsDevice.addItem("GPU " + juce::String(i), i + 1);
    for (auto* box : { &dsPreview, &dsExport })
    {
        box->addItem(strings.text("Fast"), 1); box->addItem(strings.text("Standard"), 2);
        box->addItem(strings.text("Fine"), 3); box->addItem(strings.text("Custom"), 4);
        box->onChange = [this] { refreshDiffSingerControls(); };
    }
    dsBackend.onChange = [this] { refreshDiffSingerControls(); };
    for (auto* slider : { &dsAcoustic, &dsPitch, &dsVariance, &dsDepth })
    {
        slider->setSliderStyle(juce::Slider::LinearHorizontal);
        slider->setTextBoxStyle(juce::Slider::TextBoxRight, false, 70, 24);
        slider->setRange(1, slider == &dsDepth ? 100 : 1000, 1);
    }
    dsDepth.setTextValueSuffix(" %");
    dsBackendLabel.setText(strings.text("DS inference device"), juce::dontSendNotification);
    dsDeviceLabel.setText(strings.text("GPU index"), juce::dontSendNotification);
    dsPreviewLabel.setText(strings.text("Preview / pitch prediction quality"), juce::dontSendNotification);
    dsExportLabel.setText(strings.text("Export quality"), juce::dontSendNotification);
    dsAcousticLabel.setText(strings.text("Custom: acoustic steps"), juce::dontSendNotification);
    dsPitchLabel.setText(strings.text("Custom: pitch steps"), juce::dontSendNotification);
    dsVarianceLabel.setText(strings.text("Custom: variance steps"), juce::dontSendNotification);
    dsDepthLabel.setText(strings.text("Custom: acoustic depth"), juce::dontSendNotification);
    diffSingerPage.addRow(dsBackendLabel, dsBackend); diffSingerPage.addRow(dsDeviceLabel, dsDevice);
    diffSingerPage.addRow(dsPreviewLabel, dsPreview); diffSingerPage.addRow(dsExportLabel, dsExport);
    diffSingerPage.addRow(dsAcousticLabel, dsAcoustic); diffSingerPage.addRow(dsPitchLabel, dsPitch);
    diffSingerPage.addRow(dsVarianceLabel, dsVariance); diffSingerPage.addRow(dsDepthLabel, dsDepth);
    dsHelp.setText(strings.text("Steps (acoustic / pitch / variance): Fast 8 / 8 / 8, Standard 20 / 20 / 20, Fine 50 / 40 / 40. Export uses existing pitch without changing it. Depth is limited by the voicebank."), juce::dontSendNotification);
    dsHelp.setJustificationType(juce::Justification::centredLeft);
    diffSingerPage.addWide(dsHelp, 58); diffSingerPage.addWide(dsStatus, 42);
    dsBackend.setComponentID("ds.backend"); dsPreview.setComponentID("ds.preview");
    dsExport.setComponentID("ds.export"); dsDevice.setComponentID("ds.device");
    dsAcoustic.setComponentID("ds.acoustic"); dsPitch.setComponentID("ds.pitch");
    dsVariance.setComponentID("ds.variance"); dsDepth.setComponentID("ds.depth");
    applyButton.setComponentID("settings.apply");

    // JUCE does not create a tab button for an empty caption on every backend.
    // Adding empty names and renaming them later therefore produced a valid
    // dialog shell with zero pages.  Seed translated names immediately.
    tabs.addTab(strings.text("settings.interface"), Palette::panel, &interfacePage, false);
    tabs.addTab(strings.text("settings.audio"), Palette::panel, &audioPage, false);
    tabs.addTab(strings.text("settings.algorithm"), Palette::panel, &algorithmPage, false);
    tabs.addTab(strings.text("settings.operation"), Palette::panel, &operationPage, false);
    tabs.addTab(strings.text("settings.import"), Palette::panel, &importPage, false);
    tabs.addTab("DiffSinger", Palette::panel, &diffSingerPage, false);
    // Select a concrete page before the dialog is attached to a peer.  On
    // headless/device-delayed startup JUCE may otherwise keep index -1 until a
    // tab click, making the settings dialog appear completely empty.
    tabs.setCurrentTabIndex(0, false);
    loadValues();
    refreshInferenceDevice();
    setTexts();
    applyButton.onClick = [this]
    {
        saveValues();
        setTexts();
        if (onApplied) onApplied();
    };
    setSize(720, 570);
}

SettingsComponent::~SettingsComponent()
{
    // Closing the window already saves the form. Keep a live project in sync
    // even when the user closes it without first pressing Apply.
    const auto priorEngine = properties.getValue("algorithm.utauOutputEngine", "resampler");
    const auto priorPath = properties.getValue("algorithm.utauResampler");
    saveValues();
    if (onApplied && (properties.getValue("algorithm.utauOutputEngine") != priorEngine
                   || properties.getValue("algorithm.utauResampler") != priorPath))
        onApplied();
}

juce::Colour SettingsComponent::colourFromText(const juce::String& value,
                                               juce::Colour fallback)
{
    auto text = value.trim().removeCharacters("#");
    if (text.length() != 6 && text.length() != 8) return fallback;
    if (text.length() == 6) text = "ff" + text;
    return juce::Colour::fromString(text);
}

void SettingsComponent::loadValues()
{
    language.setSelectedId(properties.getIntValue("ui.language",
        static_cast<int>(strings.getLanguage()) + 1), juce::dontSendNotification);
    theme.setSelectedId(properties.getValue("ui.theme", "dark") == "light" ? 2 : 1,
                        juce::dontSendNotification);
    accent.setText(properties.getValue("ui.accent", "7F69CA"), false);
    accentLight.setText(properties.getValue("ui.accentLight", "CBCBFA"), false);
    noteColour.setText(properties.getValue("ui.noteColour", "F4C000"), false);
    showNoteLabels.setToggleState(properties.getBoolValue("ui.showNoteLabels", false),
                                  juce::dontSendNotification);
    softwareRendering.setToggleState(properties.getBoolValue("ui.softwareRendering", false),
                                     juce::dontSendNotification);
    uiScale.setValue(properties.getDoubleValue("ui.uiScale", 1.0), juce::dontSendNotification);
    gamePath.setText(properties.getValue("algorithm.gamePath"), false);
    const auto analysisConfig = backend::AnalysisService::configFromProperties(&properties);
    gameModel.setSelectedId(analysisConfig.gameModel == "small" ? 2
                            : analysisConfig.gameModel == "large" ? 1 : 3,
                            juce::dontSendNotification);
    fcpePath.setText(properties.getValue("algorithm.fcpePath"), false);
    hifiganPath.setText(properties.getValue("algorithm.hifiganPath"), false);
    inference.setSelectedId(properties.getIntValue("algorithm.inference", 1), juce::dontSendNotification);
    inferenceDevice.setSelectedId(properties.getIntValue("algorithm.device", 1), juce::dontSendNotification);
    utauVoicebankPath.setText(properties.getValue("algorithm.utauVoicebank"));
    utauWavtoolPath.setText(properties.getValue("algorithm.utauWavtool"));
    utauResamplerPath.setText(properties.getValue("algorithm.utauResampler"));
    observedResamplerPath = utauResamplerPath.getText().unquoted().trim();
    utauOutputEngine.setSelectedId(properties.getValue("algorithm.utauOutputEngine") == "pc-nsf-hifigan" ? 2 : 1,
                                  juce::dontSendNotification);
    updateUtauResampler();
    shortcutPreset.setSelectedId(properties.getIntValue("operation.shortcutPreset", 1), juce::dontSendNotification);
    spacePlayback.setToggleState(properties.getBoolValue("operation.spacePlayback", true), juce::dontSendNotification);
    confirmDestructive.setToggleState(properties.getBoolValue("operation.confirmDestructive", true), juce::dontSendNotification);
    melodyneCompose.setSelectedId(juce::jlimit(1, 4,
        properties.getIntValue("import.melodyneCompose", 1)), juce::dontSendNotification);
    melodynePitchSource.setSelectedId(properties.getIntValue("import.melodynePitchSource", 1), juce::dontSendNotification);
    const auto configuredHifigan = juce::File(properties.getValue("algorithm.hifiganPath"));
    const auto defaultImportedAlgorithm = backend::NsfHifiganRenderer::modelAvailable(
        configuredHifigan) ? 2 : 6;
    auto importedAlgorithmId = properties.getIntValue("import.algorithm", defaultImportedAlgorithm);
    if (MldVariantPicker::isMldItem(importedAlgorithmId))
    {
        importedMld.setItem(importedAlgorithmId);
        importedAlgorithmId = MldVariantPicker::modeItem;
    }
    importedAlgorithm.setSelectedId(importedAlgorithm.indexOfItemId(importedAlgorithmId) >= 0
        ? importedAlgorithmId : defaultImportedAlgorithm, juce::dontSendNotification);
    refreshImportControls(properties.getIntValue("import.stretchAlgorithm", 1));
    preserveProjectEdits.setToggleState(properties.getBoolValue("import.preserveEdits", true), juce::dontSendNotification);
    locateMediaRecursively.setToggleState(properties.getBoolValue("import.recursiveMedia", true), juce::dontSendNotification);
    const auto ds = backend::DiffSingerOptions::read(properties);
    dsBackend.setSelectedId(ds.backend, juce::dontSendNotification);
    dsDevice.setSelectedId(ds.device + 1, juce::dontSendNotification);
    dsPreview.setSelectedId(ds.preview, juce::dontSendNotification);
    dsExport.setSelectedId(ds.exportQuality, juce::dontSendNotification);
    dsAcoustic.setValue(ds.acousticSteps, juce::dontSendNotification);
    dsPitch.setValue(ds.pitchSteps, juce::dontSendNotification);
    dsVariance.setValue(ds.varianceSteps, juce::dontSendNotification);
    dsDepth.setValue(ds.depth * 100, juce::dontSendNotification);
    refreshDiffSingerControls();
    refreshAudioValues();
}

void SettingsComponent::refreshDiffSingerControls()
{
    dsDevice.setEnabled(dsBackend.getSelectedId() != 2);
    const auto custom = dsPreview.getSelectedId() == 4 || dsExport.getSelectedId() == 4;
    for (auto* slider : { &dsAcoustic, &dsPitch, &dsVariance, &dsDepth }) slider->setEnabled(custom);
    const auto status = backend::DiffSingerRenderer::inferenceStatus();
    const auto text = status.isEmpty() ? strings.text("DS has not run yet; check the device during voicebank preflight, prediction or preview after applying.")
        : strings.text("Last run: ") + status;
    dsStatus.setText(text.upToFirstOccurrenceOf("\n", false, false), juce::dontSendNotification);
    dsStatus.setTooltip(text);
}

void SettingsComponent::saveValues()
{
    applyAudioValues();
    properties.setValue("ui.language", language.getSelectedId());
    properties.setValue("ui.theme", theme.getSelectedId() == 2 ? "light" : "dark");
    properties.setValue("ui.accent", accent.getText().trim());
    properties.setValue("ui.accentLight", accentLight.getText().trim());
    properties.setValue("ui.noteColour", noteColour.getText().trim());
    properties.setValue("ui.showNoteLabels", showNoteLabels.getToggleState());
    properties.setValue("ui.softwareRendering", softwareRendering.getToggleState());
    properties.setValue("ui.uiScale", uiScale.getValue());
    properties.setValue("algorithm.gamePath", gamePath.getText());
    properties.setValue("algorithm.gameModel", selectedGameVariant(gameModel.getSelectedId()));
    properties.setValue("algorithm.fcpePath", fcpePath.getText());
    properties.setValue("algorithm.hifiganPath", hifiganPath.getText());
    properties.setValue("algorithm.inference", inference.getSelectedId());
    properties.setValue("algorithm.device", inferenceDevice.getSelectedId());
    properties.setValue("algorithm.utauVoicebank", utauVoicebankPath.getText());
    properties.setValue("algorithm.utauWavtool", utauWavtoolPath.getText());
    updateUtauResampler(); // a paste can still have a queued TextEditor notification
    properties.setValue("algorithm.utauResampler", observedResamplerPath);
    properties.setValue("algorithm.utauOutputEngine", utauOutputEngine.getSelectedId() == 2 ? "pc-nsf-hifigan" : "resampler");
    properties.setValue("operation.shortcutPreset", shortcutPreset.getSelectedId());
    properties.setValue("operation.spacePlayback", spacePlayback.getToggleState());
    properties.setValue("operation.confirmDestructive", confirmDestructive.getToggleState());
    properties.setValue("import.melodyneCompose", juce::jlimit(1, 4, melodyneCompose.getSelectedId()));
    properties.setValue("import.melodynePitchSource", melodynePitchSource.getSelectedId());
    // Keep the concrete algorithm ID used by existing import settings and projects.
    const int algorithm = importedAlgorithm.getSelectedId();
    properties.setValue("import.algorithm", algorithm == MldVariantPicker::modeItem
        ? importedMld.selectedItem() : juce::jmax(1, algorithm));
    properties.setValue("import.stretchAlgorithm", importedStretchAlgorithm.getSelectedId());
    properties.setValue("import.preserveEdits", preserveProjectEdits.getToggleState());
    properties.setValue("import.recursiveMedia", locateMediaRecursively.getToggleState());
    backend::DiffSingerOptions ds;
    ds.backend = dsBackend.getSelectedId(); ds.device = dsDevice.getSelectedId() - 1;
    ds.preview = dsPreview.getSelectedId(); ds.exportQuality = dsExport.getSelectedId();
    ds.acousticSteps = (int) dsAcoustic.getValue(); ds.pitchSteps = (int) dsPitch.getValue();
    ds.varianceSteps = (int) dsVariance.getValue(); ds.depth = dsDepth.getValue() / 100.0;
    ds.write(properties);
    properties.saveIfNeeded();
    strings.setLanguage(static_cast<I18n::Language>(juce::jlimit(1, 5, language.getSelectedId()) - 1));
    Palette::applyTheme(theme.getSelectedId() == 2 ? "light" : "dark",
        colourFromText(accent.getText(), juce::Colour(0xff7f69ca)),
        colourFromText(accentLight.getText(), juce::Colour(0xffcbcbfa)),
        colourFromText(noteColour.getText(), juce::Colour(0xfff4c000)));
}

void SettingsComponent::refreshAnalysisStatus()
{
    if (analysisStatus.getParentComponent() == nullptr) return;
    backend::AnalysisConfig config;
    const auto game = gamePath.getText().trim();
    const auto fcpe = fcpePath.getText().trim();
    if (juce::File::isAbsolutePath(game)) config.gameModelDirectory = juce::File(game);
    if (juce::File::isAbsolutePath(fcpe)) config.fcpeModelPath = juce::File(fcpe);
    config.gameModel = selectedGameVariant(gameModel.getSelectedId());
    using Backend = backend::InferenceBackend;
    switch (inference.getSelectedId())
    {
        case 2: config.inference = Backend::cpu; break;
        case 3: config.inference = Backend::directML; break;
        case 4: config.inference = Backend::cuda; break;
        case 5: config.inference = Backend::coreML; break;
        default: break;
    }
    config.deviceIndex = juce::jmax(-1, inferenceDevice.getSelectedId() - 2);

    // The service can resolve a bundled model when the typed path is wrong,
    // or CPU for an unsupported accelerator. Surface both kinds of fallback.
    const auto status = backend::AnalysisService::status(config);
    const auto& gameDir = status.gameModelDirectory;
    const auto& fcpeFile = status.fcpeModelPath;
    juce::StringArray missing, fallback;
    const auto gameIssue = status.gameModelReady ? invalidGameFile(gameDir) : juce::String{};
    if (!status.gameModelReady || gameIssue.isNotEmpty())
        missing.add("GAME " + status.gameModel + (gameIssue.isEmpty() ? juce::String{} : " / " + gameIssue));
    else if (config.gameModel != status.gameModel
             || (game.isNotEmpty() && !selectedGamePack(config, gameDir)))
        fallback.add("GAME " + config.gameModel);
    if (!status.fcpeModelReady || !readableOnnxFile(fcpeFile))
        missing.add("FCPE");
    else if (fcpe.isNotEmpty() && config.fcpeModelPath != fcpeFile
             && config.fcpeModelPath != fcpeFile.getParentDirectory())
        fallback.add("FCPE");
    if (!status.onnxRuntimeReady)
        missing.add("ONNX Runtime");
    else if (config.inference != Backend::automatic && status.requestedInference != status.activeInference)
        fallback.add(status.requestedInference.toUpperCase());

    auto active = status.activeInference;
    if (active == "directml") active << " / GPU " << juce::jmax(0, config.deviceIndex);
    analysisStatusReady = missing.isEmpty() && fallback.isEmpty();
    const auto key = analysisStatusReady ? "settings.analysisReady"
        : missing.isEmpty() ? "settings.analysisFallback" : "settings.analysisMissing";
    missing.addArray(fallback);
    analysisStatus.setText(strings.text(key).replace("{variant}", status.gameModel)
        .replace("{inference}", active).replace("{items}", missing.joinIntoString(" / ")),
        juce::dontSendNotification);
    analysisStatus.setColour(juce::Label::textColourId, analysisStatusReady
        ? Palette::contrastingText(Palette::panel) : Palette::warning);
    analysisStatus.setFont(juce::FontOptions(13.0f, analysisStatusReady ? juce::Font::plain : juce::Font::bold));
    analysisStatus.setTooltip(analysisStatus.getText() + "\nGAME: "
        + (status.gameModelReady ? gameDir.getFullPathName() : game)
        + "\nFCPE: " + (status.fcpeModelReady ? fcpeFile.getFullPathName() : fcpe)
        + "\nONNX Runtime: " + (status.onnxRuntimeReady ? active : juce::String("-")));
}

void SettingsComponent::setTexts()
{
    // JUCE changeItemText updates the menu, but not its selected label. Keep
    // IDs before translating and refresh them afterwards, without callbacks.
    // Otherwise getSelectedId() becomes zero and closing Settings can reset
    // a saved choice (notably the light theme) while changing UI language.
    std::vector<std::pair<juce::ComboBox*, int>> selectedItems;
    for (auto* box : { &theme, &dsBackend, &dsPreview, &dsExport, &inference,
                      &inferenceDevice, &melodyneCompose, &melodynePitchSource })
        selectedItems.emplace_back(box, box->getSelectedId());
    translationLabel.setText(strings.text("settings.translationFile"), juce::dontSendNotification);
    translationReloadLabel.setText({}, juce::dontSendNotification);
    openTranslations.setButtonText(strings.text("settings.openTranslations"));
    openTranslations.setTooltip(strings.text("settings.openTranslationsTip"));
    reloadTranslations.setButtonText(strings.text("settings.reloadTranslations"));
    dsBackend.changeItemText(1,strings.text("Automatic (GPU preferred, CPU fallback)"));
    for(auto* box:{&dsPreview,&dsExport})
    {box->changeItemText(1,strings.text("Fast"));box->changeItemText(2,strings.text("Standard"));box->changeItemText(3,strings.text("Fine"));box->changeItemText(4,strings.text("Custom"));}
    dsBackendLabel.setText(strings.text("DS inference device"),juce::dontSendNotification);
    dsDeviceLabel.setText(strings.text("GPU index"),juce::dontSendNotification);
    dsPreviewLabel.setText(strings.text("Preview / pitch prediction quality"),juce::dontSendNotification);
    dsExportLabel.setText(strings.text("Export quality"),juce::dontSendNotification);
    dsAcousticLabel.setText(strings.text("Custom: acoustic steps"),juce::dontSendNotification);
    dsPitchLabel.setText(strings.text("Custom: pitch steps"),juce::dontSendNotification);
    dsVarianceLabel.setText(strings.text("Custom: variance steps"),juce::dontSendNotification);
    dsDepthLabel.setText(strings.text("Custom: acoustic depth"),juce::dontSendNotification);
    dsHelp.setText(strings.text("Steps (acoustic / pitch / variance): Fast 8 / 8 / 8, Standard 20 / 20 / 20, Fine 50 / 40 / 40. Export uses existing pitch without changing it. Depth is limited by the voicebank."),juce::dontSendNotification);
    tabs.setTabName(0, strings.text("settings.interface"));
    tabs.setTabName(1, strings.text("settings.audio"));
    tabs.setTabName(2, strings.text("settings.algorithm"));
    tabs.setTabName(3, strings.text("settings.operation"));
    tabs.setTabName(4, strings.text("settings.import"));
    languageLabel.setText(strings.text("settings.language"), juce::dontSendNotification);
    themeLabel.setText(strings.text("settings.theme"), juce::dontSendNotification);
    accentLabel.setText(strings.text("settings.accent"), juce::dontSendNotification);
    accentLightLabel.setText(strings.text("settings.accentLight"), juce::dontSendNotification);
    noteColourLabel.setText(strings.text("settings.noteColour"), juce::dontSendNotification);
    showNoteLabels.setButtonText(strings.text("settings.showNoteLabels"));
    softwareRendering.setButtonText(strings.text("settings.softwareRendering"));
    uiScaleLabel.setText(strings.text("settings.uiScale"), juce::dontSendNotification);
    theme.changeItemText(1, strings.text("settings.themeDark"));
    theme.changeItemText(2, strings.text("settings.themeLight"));
    audioDeviceLabel.setText(strings.text("settings.audioDevice"), juce::dontSendNotification);
    sampleRateLabel.setText(strings.text("settings.sampleRate"), juce::dontSendNotification);
    bufferSizeLabel.setText(strings.text("settings.bufferSize"), juce::dontSendNotification);
    advancedAudio.setButtonText(strings.text("settings.advancedAudio"));
    gamePathLabel.setText(strings.text("settings.gamePath"), juce::dontSendNotification);
    gameModelLabel.setText(strings.text("settings.gameModel"), juce::dontSendNotification);
    fcpePathLabel.setText(strings.text("settings.fcpePath"), juce::dontSendNotification);
    hifiganPathLabel.setText(strings.text("settings.hifiganPath"), juce::dontSendNotification);
    inferenceLabel.setText(strings.text("settings.inference"), juce::dontSendNotification);
    inferenceDeviceLabel.setText(strings.text("settings.device"), juce::dontSendNotification);
    inference.changeItemText(1, strings.text("settings.auto"));
    inferenceDevice.changeItemText(1, strings.text("settings.auto"));
    utauVoicebankLabel.setText(strings.text("settings.utauVoicebank"), juce::dontSendNotification);
    utauVoicebankLabel.setTooltip(strings.text("settings.utauVoicebankHint"));
    utauWavtoolLabel.setText(strings.text("settings.utauWavtool"), juce::dontSendNotification);
    utauResamplerLabel.setText(strings.text("settings.utauResampler"), juce::dontSendNotification);
    utauOutputEngineLabel.setText(strings.text("settings.utauOutputEngine"), juce::dontSendNotification);
    const auto browseText = strings.text("settings.browse");
    utauVoicebankPath.setBrowseTooltip(browseText);
    utauWavtoolPath.setBrowseTooltip(browseText);
    utauResamplerPath.setBrowseTooltip(browseText);
    shortcutLabel.setText(strings.text("settings.shortcuts"), juce::dontSendNotification);
    spacePlayback.setButtonText(strings.text("settings.spacePlayback"));
    confirmDestructive.setButtonText(strings.text("settings.confirmDestructive"));
    melodyneComposeLabel.setText(strings.text("settings.melodyneCompose"), juce::dontSendNotification);
    melodyneCompose.changeItemText(1, strings.text("settings.composeAsk"));
    melodyneCompose.changeItemText(2, strings.text("settings.composeMelodic"));
    melodyneCompose.changeItemText(3, strings.text("settings.composeAll"));
    melodyneCompose.changeItemText(4, strings.text("settings.composeAudio"));
    melodynePitchLabel.setText(strings.text("settings.melodynePitch"), juce::dontSendNotification);
    melodynePitchSource.changeItemText(1, strings.text("settings.pitchProject"));
    melodynePitchSource.changeItemText(2, strings.text("settings.pitchReanalyse"));
    importedAlgorithmLabel.setText(strings.text("settings.importAlgorithm"), juce::dontSendNotification);
    importedMld.setLabels(strings);
    importedStretchAlgorithmLabel.setText(strings.text("settings.importStretchAlgorithm"),
                                           juce::dontSendNotification);
    refreshImportControls(importedStretchAlgorithm.getSelectedId());
    preserveProjectEdits.setButtonText(strings.text("settings.preserveEdits"));
    locateMediaRecursively.setButtonText(strings.text("settings.recursiveMedia"));
    applyButton.setButtonText(strings.text("dialog.apply"));
    for (const auto& selected : selectedItems)
        if (selected.second > 0) selected.first->setSelectedId(selected.second, juce::dontSendNotification);
    recheckAnalysis.setButtonText(strings.text("settings.analysisRecheck"));
    refreshAnalysisStatus();
}

void SettingsComponent::refreshImportControls(int preferredId)
{
    importedMld.setVisible(importedAlgorithm.getSelectedId() == MldVariantPicker::modeItem);
    importPage.resized();
    const auto previous = preferredId > 0 ? preferredId
                                           : importedStretchAlgorithm.getSelectedId();
    importedStretchAlgorithm.clear(juce::dontSendNotification);
    importedStretchAlgorithm.addItem(strings.text("algo.stretch.melodyneHybrid"), 1);
    if (importedAlgorithm.getSelectedId() == 2)
    {
        importedStretchAlgorithm.addItem(strings.text("algo.stretch.nsfVariableMel"), 2);
        importedStretchAlgorithm.addItem(strings.text("algo.stretch.nsfShiftThenSplice"), 5);
        importedStretchAlgorithm.addItem(strings.text("algo.stretch.hifiShifterMel"), 6);
        importedStretchAlgorithm.addItem(strings.text("algo.stretch.wcsNonLoop"), 7);
    }
    importedStretchAlgorithm.addItem(strings.text("algo.stretch.loop"), 3);
    importedStretchAlgorithm.addItem(strings.text("algo.stretch.soundTouch"), 4);
    const auto canUsePreferred = (previous != 2 && previous != 5 && previous != 6 && previous != 7)
        || importedAlgorithm.getSelectedId() == 2;
    importedStretchAlgorithm.setSelectedId(canUsePreferred && previous > 0 ? previous : 1,
                                             juce::dontSendNotification);
    importedStretchAlgorithm.setTooltip(importedStretchAlgorithm.getSelectedId()==7
        ? strings.text("algo.stretch.wcsNonLoopHelp") : strings.text("algo.stretch"));
}

juce::File SettingsComponent::initialPathFor(const PathPicker& picker,
                                             bool directory) const
{
    const juce::File selected(picker.getText());
    if (directory && selected.isDirectory()) return selected;
    if (!directory && selected.existsAsFile()) return selected;
    if (selected.getParentDirectory().isDirectory()) return selected.getParentDirectory();
    return juce::File::getSpecialLocation(juce::File::userDocumentsDirectory);
}

void SettingsComponent::chooseUtauVoicebank()
{
    VoicebankFolderChooser::open(*this, pathChooser, properties, strings.text("settings.chooseUtauVoicebank"),
        initialPathFor(utauVoicebankPath, true), [safe = juce::Component::SafePointer<SettingsComponent>(this)](const juce::File& bank)
        {
            if (safe != nullptr) safe->utauVoicebankPath.setText(bank.getFullPathName());
        });
}

void SettingsComponent::chooseUtauWavtool()
{
    pathChooser = std::make_unique<juce::FileChooser>(
        strings.text("settings.chooseUtauWavtool"),
        initialPathFor(utauWavtoolPath, false), "*.exe;*.bat;*.cmd");
    juce::Component::SafePointer<SettingsComponent> safe(this);
    pathChooser->launchAsync(juce::FileBrowserComponent::openMode
                                 | juce::FileBrowserComponent::canSelectFiles,
        [safe](const juce::FileChooser& chooser)
        {
            if (safe == nullptr) return;
            const auto file = chooser.getResult();
            if (file.existsAsFile()) safe->utauWavtoolPath.setText(file.getFullPathName());
        });
}

void SettingsComponent::updateUtauResampler(bool picked)
{
    const auto path = utauResamplerPath.getText().unquoted().trim();
    const bool changed = picked || path != observedResamplerPath;
    observedResamplerPath = path;
    // Revalidate even an unchanged path: the executable can disappear while
    // this window stays open. A valid path never overrides a manual HiFisampler
    // choice unless the user changes or explicitly picks the path again.
    const bool usable = AudioEngine::configuredUtauResampler(path) != juce::File{};
    utauOutputEngine.setItemEnabled(1, usable);
    if (!usable || changed)
        utauOutputEngine.setSelectedId(usable ? 1 : 2, juce::dontSendNotification);
}

void SettingsComponent::resamplerPicked(const juce::File& file)
{
    if (!file.existsAsFile()) return;
    utauResamplerPath.setText(file.getFullPathName());
    updateUtauResampler(true);
}

void SettingsComponent::chooseUtauResampler()
{
    pathChooser = std::make_unique<juce::FileChooser>(
        strings.text("settings.chooseUtauResampler"),
        initialPathFor(utauResamplerPath, false), "*.exe;*.bat;*.cmd");
    juce::Component::SafePointer<SettingsComponent> safe(this);
    pathChooser->launchAsync(juce::FileBrowserComponent::openMode
                                 | juce::FileBrowserComponent::canSelectFiles,
        [safe](const juce::FileChooser& chooser)
        {
            if (safe == nullptr) return;
            const auto file = chooser.getResult();
            safe->resamplerPicked(file);
        });
}

void SettingsComponent::resized()
{
    auto area = getLocalBounds().reduced(8);
    auto footer = area.removeFromBottom(40);
    applyButton.setBounds(footer.removeFromRight(120).reduced(4));
    tabs.setBounds(area);
}

void SettingsComponent::refreshAudioValues()
{
    if (auto* device = devices.getCurrentAudioDevice())
    {
        currentAudioDevice.setText(device->getName(), juce::dontSendNotification);
        sampleRate.setText(juce::String(static_cast<int>(std::llround(device->getCurrentSampleRate())))
                           + " Hz", juce::dontSendNotification);
        bufferSize.setText(juce::String(device->getCurrentBufferSizeSamples()),
                           juce::dontSendNotification);
    }
    else
    {
        currentAudioDevice.setText(strings.text("settings.noAudioDevice"),
                                   juce::dontSendNotification);
        sampleRate.setText("48000 Hz", juce::dontSendNotification);
        bufferSize.setText("512", juce::dontSendNotification);
    }
}

void SettingsComponent::applyAudioValues()
{
    if (devices.getCurrentAudioDevice() == nullptr) return;
    auto setup = devices.getAudioDeviceSetup();
    const auto requestedRate = sampleRate.getText().retainCharacters("0123456789.")
        .getDoubleValue();
    const auto requestedBuffer = bufferSize.getText().retainCharacters("0123456789")
        .getIntValue();
    auto changed = false;
    if (requestedRate > 0.0 && std::abs(setup.sampleRate - requestedRate) > 0.5)
    {
        setup.sampleRate = requestedRate;
        changed = true;
    }
    if (requestedBuffer > 0 && setup.bufferSize != requestedBuffer)
    {
        setup.bufferSize = requestedBuffer;
        changed = true;
    }
    if (changed)
    {
        const auto error = devices.setAudioDeviceSetup(setup, true);
        if (error.isNotEmpty())
            juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon,
                strings.text("settings.audio"), error);
    }
    refreshAudioValues();
}

void SettingsComponent::openAdvancedAudioPanel()
{
    auto* selector = new juce::AudioDeviceSelectorComponent(
        devices, 0, 2, 1, 2, true, true, true, false);
    selector->setSize(680, 500);
    juce::DialogWindow::LaunchOptions options;
    options.dialogTitle = strings.text("settings.advancedAudio");
    options.dialogBackgroundColour = Palette::panel;
    options.escapeKeyTriggersCloseButton = true;
    options.useNativeTitleBar = true;
    options.resizable = true;
    options.content.setOwned(selector);
    options.launchAsync();
}
}
