#include "SettingsComponent.h"
#include "FbfqLabels.h"
#include "WindowLayout.h"
#include "AudioEngine.h"
#include "VoicebankFolderChooser.h"
#include "ProjectModel.h"
#include "backend/DiffSingerRenderer.h"
#include "backend/AnalysisService.h"
#include <cmath>

namespace hachi
{
namespace
{
// The inference picker's ids, the ones saveValues() writes:
// 1 auto, 2 CPU, 3 DirectML, 4 CUDA, 5 CoreML.  Kept here so the self-check can
// ask about the choice on screen before Apply has written it.
backend::InferenceBackend inferenceFromPickerId(int id)
{
    if (id == 2) return backend::InferenceBackend::cpu;
    if (id == 3) return backend::InferenceBackend::directML;
    if (id == 4) return backend::InferenceBackend::cuda;
    if (id == 5) return backend::InferenceBackend::coreML;
    return backend::InferenceBackend::automatic;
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

void SettingsComponent::FormPage::addRow(juce::Label& label, juce::Component& editor)
{
    addAndMakeVisible(label);
    addAndMakeVisible(editor);
    rows.push_back({ &label, &editor, 30 });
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
    theme.addItem("Dark", 1);
    theme.addItem("Light", 2);
    theme.setComponentID("settings-theme");
    noteStyle.setComponentID("settings-note-style");
    noteStyle.addItem(strings.text("algo.pitch.fbfq"), 1);
    noteStyle.addItem("rep", 2);
    interfacePage.addRow(languageLabel, language);
    interfacePage.addRow(themeLabel, theme);
    interfacePage.addRow(accentLabel, accent);
    interfacePage.addRow(accentLightLabel, accentLight);
    interfacePage.addRow(noteColourLabel, noteColour);
    interfacePage.addRow(noteStyleLabel, noteStyle);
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
    inference.onChange = refreshInferenceDevice;
    algorithmPage.addRow(gamePathLabel, gamePath);
    algorithmPage.addRow(gameModelLabel, gameModel);
    pitchDetector.setComponentID("settings-f0");
    pitchDetector.addItem("AstraF0",1);pitchDetector.addItem("FCPE",2);
    algorithmPage.addRow(pitchDetectorLabel,pitchDetector);
    algorithmPage.addRow(fcpePathLabel, fcpePath);
    algorithmPage.addRow(hifiganPathLabel, hifiganPath);
    algorithmPage.addRow(inferenceLabel, inference);
    algorithmPage.addRow(inferenceDeviceLabel, inferenceDevice);
    // Read-only self-check under the algorithm choices: whether the GAME pack,
    // the FCPE model and the inference runtime this configuration names are
    // actually there, so a missing model visible here rather than half way
    // through an import.  With HACHI_UI_SETTINGS_ANALYSIS_STATUS=0 the rows are
    // never added, so the page is the one it was before they existed.
    if (analysisStatusEnabled())
    {
        analysisStatus.setJustificationType(juce::Justification::centredLeft);
        analysisStatus.setComponentID("settings-analysis-status");
        algorithmPage.addWide(analysisStatus, 34);
        recheckAnalysis.setComponentID("settings-analysis-recheck");
        recheckAnalysis.onClick = [this] { refreshAnalysisStatus(); };
        algorithmPage.addWide(recheckAnalysis, 26);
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
    utauResamplerPath.onEdit([this]{updateUtauResampler();});

    shortcutPreset.addItem("HachiShifter", 1);
    shortcutPreset.addItem("Melodyne", 2);
    shortcutPreset.addItem("UTAU", 3);
    // The wheel-action choice is gone: the wheel scrolls and ctrl zooms, so
    // there is no longer a decision to offer.  Leaving the box would be a
    // control that changes nothing, which is worse than one less setting.
    operationPage.addRow(shortcutLabel, shortcutPreset);
    operationPage.addWide(spacePlayback);
    operationPage.addWide(confirmDestructive);
    // Full rows leave room for translated captions without crowding the
    // interface page. A click must not apply other unfinished form edits.
    showAiButton.setComponentID("settings.showAiButton");
    injectAiGuide.setComponentID("settings.injectAiGuide");
    operationPage.addWide(showAiButton);
    operationPage.addWide(injectAiGuide);
    showAiButton.onClick = injectAiGuide.onClick = [this]
    {
        storeAiPreferences();
        properties.saveIfNeeded();
        if (onApplied) onApplied();
    };

    melodyneCompose.addItem("Ask", 1);
    melodyneCompose.addItem("Melodic tracks", 2);
    melodyneCompose.addItem("All tracks", 3);
    melodyneCompose.addItem("Audio only", 4);
    melodynePitchSource.addItem("Project data", 1);
    melodynePitchSource.addItem("GAME + FCPE / Native fallback", 2);
    fbfq::updateChoices(importedAlgorithm, strings);
    importedAlgorithm.addItem("nsf-hifigan", 2);
    importedAlgorithm.addItem("WORLD", 3);
    importedAlgorithm.addItem("PSOLA", psolaItem);
    importedAlgorithm.addItem(strings.text("algo.pitch.speech"), speechItem);
    for(auto& c:nativeWcsChoices)if(visibleWcs(c.algorithm))importedAlgorithm.addItem(c.label,c.id);
    refreshImportedStretchItems(properties.getIntValue("import.stretchAlgorithm", 1));
    importedAlgorithm.onChange = [this]
    {
        refreshImportedStretchItems(importedStretchAlgorithm.getSelectedId());
    };
    importPage.addRow(melodyneComposeLabel, melodyneCompose);
    importPage.addRow(melodynePitchLabel, melodynePitchSource);
    importPage.addRow(importedAlgorithmLabel, importedAlgorithm);
    importPage.addRow(importedStretchAlgorithmLabel, importedStretchAlgorithm);
    importPage.addWide(preserveProjectEdits);
    autoRegisterTransitions.setToggleState(properties.getBoolValue("import.autoRegisterTransitions",true),juce::dontSendNotification);
    autoVirtualConnections.setToggleState(properties.getBoolValue("import.autoVirtualConnections",false),juce::dontSendNotification);
    autoVirtualPitch.setToggleState(properties.getBoolValue("import.autoVirtualPitch",false),juce::dontSendNotification);
    autoMergeConsonants.setToggleState(properties.getBoolValue("import.autoMergeConsonants",false),juce::dontSendNotification);
    autoRegisterTransitions.setButtonText(strings.text("settings.autoRegisterTransitions"));
    autoRegisterTransitions.setComponentID("settings-auto-register-transitions");
    importPage.addWide(autoRegisterTransitions);
    autoVirtualConnections.setComponentID("settings-auto-virtual-connections");
    autoVirtualPitch.setComponentID("settings-auto-virtual-pitch");
    importPage.addWide(autoVirtualConnections);importPage.addWide(autoVirtualPitch);
    autoMergeConsonants.setComponentID("settings-auto-merge-consonants");importPage.addWide(autoMergeConsonants);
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
    pitchDetector.onChange=[this]{
        const bool astra=pitchDetector.getSelectedId()==1;
        const juce::String id=astra?"astraf0":"fcpe";
        if(properties.getValue("algorithm.f0","astraf0")==id)return;
        properties.setValue("algorithm.f0",id);
        properties.setValue("algorithm.fcpePath",fcpePath.getText());
        properties.saveIfNeeded();refreshAnalysisStatus();
        if(onPitchDetectorChanged)onPitchDetectorChanged();
    };
    if(!properties.containsKey("import.autoRegisterTransitions"))autoRegisterTransitions.setToggleState(true,juce::dontSendNotification);
    theme.onChange=[this]{themeEdited=true;};
    refreshInferenceDevice();
    setTexts();
    lookAndFeelChanged();
    applyButton.onClick = [this]
    {
        saveValues();
        setTexts();
        if (onApplied) onApplied();
        sendLookAndFeelChange();
        repaint();
    };
    setSize(720, 630);
}

SettingsComponent::~SettingsComponent()
{
    const auto priorEngine=properties.getValue("algorithm.utauOutputEngine","resampler");
    const auto priorPath=properties.getValue("algorithm.utauResampler");
    const auto priorWavtool=properties.getValue("algorithm.utauWavtool");
    saveValues();
    if(onApplied&&(priorEngine!=properties.getValue("algorithm.utauOutputEngine")
        ||priorPath!=properties.getValue("algorithm.utauResampler")||priorWavtool!=properties.getValue("algorithm.utauWavtool")))onApplied();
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
    noteStyle.setSelectedId(properties.getValue("ui.noteStyle", "mld") == "rep" ? 2 : 1,
                            juce::dontSendNotification);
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
    pitchDetector.setSelectedId(analysisConfig.useAstra?1:2,juce::dontSendNotification);
    hifiganPath.setText(properties.getValue("algorithm.hifiganPath"), false);
    inference.setSelectedId(properties.getIntValue("algorithm.inference", 1), juce::dontSendNotification);
    inferenceDevice.setSelectedId(properties.getIntValue("algorithm.device", 1), juce::dontSendNotification);
    utauVoicebankPath.setText(properties.getValue("algorithm.utauVoicebank"));
    utauWavtoolPath.setText(properties.getValue("algorithm.utauWavtool"));
    utauResamplerPath.setText(properties.getValue("algorithm.utauResampler"));
    observedResamplerPath=utauResamplerPath.getText().trim().unquoted().trim();
    utauOutputEngine.setSelectedId(properties.getValue("algorithm.utauOutputEngine") == "pc-nsf-hifigan" ? 2 : 1,
                                  juce::dontSendNotification);
    updateUtauResampler();
    shortcutPreset.setSelectedId(properties.getIntValue("operation.shortcutPreset", 1), juce::dontSendNotification);
    spacePlayback.setToggleState(properties.getBoolValue("operation.spacePlayback", true), juce::dontSendNotification);
    confirmDestructive.setToggleState(properties.getBoolValue("operation.confirmDestructive", true), juce::dontSendNotification);
    showAiButton.setToggleState(properties.getBoolValue("ui.showAiButton", true), juce::dontSendNotification);
    injectAiGuide.setToggleState(properties.getBoolValue("ui.injectAiGuide", false), juce::dontSendNotification);
    melodyneCompose.setSelectedId(juce::jlimit(1, 4,
        properties.getIntValue("import.melodyneCompose", 1)), juce::dontSendNotification);
    melodynePitchSource.setSelectedId(properties.getIntValue("import.melodynePitchSource", 1), juce::dontSendNotification);
    const auto imported=defaultImportedPitchAlgorithm(&properties);
    if(legacyWcs(imported))importedAlgorithm.setTextWhenNothingSelected("WCSNDM");
    importedAlgorithm.setSelectedId(legacyWcs(imported)?0:pitchAlgorithmPickerItem(imported),
                                    juce::dontSendNotification);
    refreshImportedStretchItems(properties.getIntValue("import.stretchAlgorithm", 1));
    preserveProjectEdits.setToggleState(properties.getBoolValue("import.preserveEdits", true), juce::dontSendNotification);
    autoRegisterTransitions.setToggleState(properties.getBoolValue("import.autoRegisterTransitions",true),juce::dontSendNotification);
    autoVirtualConnections.setToggleState(properties.getBoolValue("import.autoVirtualConnections",false),juce::dontSendNotification);
    autoVirtualPitch.setToggleState(properties.getBoolValue("import.autoVirtualPitch",false),juce::dontSendNotification);
    autoMergeConsonants.setToggleState(properties.getBoolValue("import.autoMergeConsonants",false),juce::dontSendNotification);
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

void SettingsComponent::lookAndFeelChanged()
{
    if(auto* themed=dynamic_cast<HachiLookAndFeel*>(&getLookAndFeel()))themed->refreshColours();
    if(!themeEdited)theme.setSelectedId(properties.getValue("ui.theme",theme.getSelectedId()==2?"light":"dark")=="light"?2:1,juce::dontSendNotification);
    for(int i=0;i<tabs.getNumTabs();++i)tabs.setTabBackgroundColour(i,Palette::panel);
    currentAudioDevice.setColour(juce::Label::backgroundColourId,Palette::background);
    currentAudioDevice.setColour(juce::Label::outlineColourId,Palette::border);
    currentAudioDevice.setColour(juce::Label::textColourId,Palette::text);
    const auto refreshEditors=[&](auto&& self,juce::Component& component)->void
    {
        if(auto* editor=dynamic_cast<juce::TextEditor*>(&component))
        {
            editor->setColour(juce::TextEditor::backgroundColourId,Palette::base);
            editor->setColour(juce::TextEditor::textColourId,Palette::text);
            editor->setColour(juce::TextEditor::highlightColourId,Palette::selection);
            editor->setColour(juce::TextEditor::highlightedTextColourId,Palette::contrastingText(Palette::selection));
            editor->setColour(juce::TextEditor::outlineColourId,Palette::border);
            editor->setColour(juce::TextEditor::focusedOutlineColourId,Palette::accent);
            // TextEditor stores colour on existing glyph runs, not only LAF IDs.
            editor->applyColourToAllText(Palette::text,false);
        }
        for(int i=0;i<component.getNumChildComponents();++i)self(self,*component.getChildComponent(i));
    };
    refreshEditors(refreshEditors,*this);
    if(auto* dialog=findParentComponentOfClass<juce::DialogWindow>()){dialog->setBackgroundColour(Palette::panel);dialog->repaint();}
    repaint();
}

bool SettingsComponent::analysisStatusEnabled()
{
    // HACHI_UI_SETTINGS_ANALYSIS_STATUS=0 removes the read-only self-check row,
    // which is what the page had before: three path boxes and no answer about
    // whether they point at a working configuration.
    static const bool enabled = []
    {
        const auto value = juce::SystemStats::getEnvironmentVariable(
            "HACHI_UI_SETTINGS_ANALYSIS_STATUS", {});
        return !(value == "0" || value.equalsIgnoreCase("false") || value == "off");
    }();
    return enabled;
}

void SettingsComponent::refreshAnalysisStatus()
{
    const auto enabled = analysisStatusEnabled();
    if (!enabled) { analysisStatusReady = false; return; }
    recheckAnalysis.setButtonText(strings.text("settings.analysisRecheck"));
    // The values on screen, not only the saved ones: a path typed here can be
    // checked before Apply writes it.  The keys and picker ids are the ones
    // saveValues() writes and AnalysisService::configFromProperties() reads.
    backend::AnalysisConfig config;
    config.useAstra=pitchDetector.getSelectedId()==1;
    const auto game = gamePath.getText().trim();
    const auto fcpe = fcpePath.getText().trim();
    if (game.isNotEmpty()) config.gameModelDirectory = juce::File(game);
    if (fcpe.isNotEmpty()) config.fcpeModelPath = juce::File(fcpe);
    config.gameModel = gameModel.getSelectedId() == 2 ? "small"
        : gameModel.getSelectedId() == 1 ? "large" : "medium";
    config.inference = inferenceFromPickerId(inference.getSelectedId());
    config.deviceIndex = inferenceDevice.getSelectedId() <= 1
        ? -1 : inferenceDevice.getSelectedId() - 2;
    // The check itself is the one behind the MCP analysis_status command.
    const auto status = backend::AnalysisService::status(config);
    const bool missingAstra=config.useAstra&&!status.fcpeModelPath.getFileName().equalsIgnoreCase("astraf0.onnx");
    analysisStatusReady = status.gameModelReady && status.fcpeModelReady && status.onnxRuntimeReady&&!missingAstra;
    if (analysisStatusReady)
        analysisStatus.setText(strings.text("settings.analysisReady")
                .replace("FCPE",config.useAstra?"AstraF0":"FCPE")
                .replace("{variant}", status.gameModel)
                .replace("{inference}", status.activeInference),
            juce::dontSendNotification);
    else
    {
        juce::StringArray missing;
        if (!status.gameModelReady) missing.add("GAME " + status.gameModel);
        if(missingAstra)missing.add("models/astraf0/astraf0.onnx");
        else if (!status.fcpeModelReady) missing.add("FCPE");
        if (!status.onnxRuntimeReady) missing.add("ONNX");
        analysisStatus.setText(strings.text("settings.analysisMissing")
                .replace("{items}", missing.joinIntoString(" / ")),
            juce::dontSendNotification);
    }
    // Missing parts take the palette's alarm ink, which is the readable warning
    // colour on either theme, and stay bold; the resolved paths are in the
    // tooltip, so the row itself stays one line.
    analysisStatus.setColour(juce::Label::textColourId,
        analysisStatusReady ? Palette::contrastingText(Palette::panel)
                            : Palette::warningInk(Palette::panel));
    analysisStatus.setFont(juce::FontOptions(13.0f,
        analysisStatusReady ? juce::Font::plain : juce::Font::bold));
    analysisStatus.setTooltip(status.message + "\n"
        + status.gameModelDirectory.getFullPathName() + "\n"
        + status.fcpeModelPath.getFullPathName());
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

void SettingsComponent::storeAiPreferences()
{
    properties.setValue("ui.showAiButton", showAiButton.getToggleState());
    properties.setValue("ui.injectAiGuide", injectAiGuide.getToggleState());
}

void SettingsComponent::saveValues()
{
    applyAudioValues();
    properties.setValue("ui.language", language.getSelectedId());
    // An unrelated style change (or closing a stale modeless window) must not
    // overwrite a newer theme selected elsewhere with this combo's old value.
    const auto selectedTheme=themeEdited?(theme.getSelectedId()==2?juce::String("light"):juce::String("dark"))
        :properties.getValue("ui.theme",theme.getSelectedId()==2?"light":"dark");
    properties.setValue("ui.theme",selectedTheme);
    theme.setSelectedId(selectedTheme=="light"?2:1,juce::dontSendNotification);themeEdited=false;
    properties.setValue("ui.accent", accent.getText().trim());
    properties.setValue("ui.accentLight", accentLight.getText().trim());
    properties.setValue("ui.noteColour", noteColour.getText().trim());
    properties.setValue("ui.noteStyle", noteStyle.getSelectedId() == 2 ? "rep" : "mld");
    properties.setValue("ui.showNoteLabels", showNoteLabels.getToggleState());
    properties.setValue("ui.softwareRendering", softwareRendering.getToggleState());
    properties.setValue("ui.uiScale", uiScale.getValue());
    properties.setValue("algorithm.gamePath", gamePath.getText());
    properties.setValue("algorithm.gameModel", gameModel.getSelectedId() == 2 ? "small"
        : gameModel.getSelectedId() == 1 ? "large" : "medium");
    properties.setValue("algorithm.fcpePath", fcpePath.getText());
    properties.setValue("algorithm.hifiganPath", hifiganPath.getText());
    properties.setValue("algorithm.inference", inference.getSelectedId());
    properties.setValue("algorithm.device", inferenceDevice.getSelectedId());
    properties.setValue("algorithm.utauVoicebank", utauVoicebankPath.getText());
    properties.setValue("algorithm.utauWavtool", utauWavtoolPath.getText());
    updateUtauResampler();
    properties.setValue("algorithm.utauResampler",observedResamplerPath);
    properties.setValue("algorithm.utauOutputEngine", utauOutputEngine.getSelectedId() == 2 ? "pc-nsf-hifigan" : "resampler");
    properties.setValue("operation.shortcutPreset", shortcutPreset.getSelectedId());
    properties.setValue("operation.spacePlayback", spacePlayback.getToggleState());
    properties.setValue("operation.confirmDestructive", confirmDestructive.getToggleState());
    storeAiPreferences();
    properties.setValue("import.melodyneCompose", juce::jlimit(1, 4, melodyneCompose.getSelectedId()));
    properties.setValue("import.melodynePitchSource", melodynePitchSource.getSelectedId());
    properties.setValue("import.algorithm", importedAlgorithm.getSelectedId() > 0
        ? importedAlgorithm.getSelectedId() : pitchAlgorithmPickerItem(defaultImportedPitchAlgorithm(&properties)));
    properties.setValue("import.stretchAlgorithm", importedStretchAlgorithm.getSelectedId());
    properties.setValue("import.preserveEdits", preserveProjectEdits.getToggleState());
    properties.setValue("import.autoRegisterTransitions",autoRegisterTransitions.getToggleState());
    properties.setValue("import.autoVirtualConnections",autoVirtualConnections.getToggleState());
    properties.setValue("import.autoVirtualPitch",autoVirtualPitch.getToggleState());
    properties.setValue("import.autoMergeConsonants",autoMergeConsonants.getToggleState());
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

void SettingsComponent::setTexts()
{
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
    noteStyleLabel.setText(strings.text("settings.noteStyle"), juce::dontSendNotification);
    showNoteLabels.setButtonText(strings.text("settings.showNoteLabels"));
    showAiButton.setButtonText(strings.text("localAi.showButton"));
    injectAiGuide.setButtonText(strings.text("localAi.injectGuide"));
    showAiButton.setTooltip(showAiButton.getButtonText());
    injectAiGuide.setTooltip(injectAiGuide.getButtonText());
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
    pitchDetectorLabel.setText(strings.text("settings.f0"),juce::dontSendNotification);
    fcpePathLabel.setText(strings.text("settings.fcpePath"), juce::dontSendNotification);
    hifiganPathLabel.setText(strings.text("settings.hifiganPath"), juce::dontSendNotification);
    inferenceLabel.setText(strings.text("settings.inference"), juce::dontSendNotification);
    inferenceDeviceLabel.setText(strings.text("settings.device"), juce::dontSendNotification);
    inference.changeItemText(1, strings.text("settings.auto"));
    inferenceDevice.changeItemText(1, strings.text("settings.auto"));
    utauVoicebankLabel.setText(strings.text("settings.utauVoicebank"), juce::dontSendNotification);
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
    fbfq::updateChoices(importedAlgorithm, strings);
    noteStyle.changeItemText(1, strings.text("algo.pitch.fbfq"));
    importedStretchAlgorithmLabel.setText(strings.text("settings.importStretchAlgorithm"),
                                           juce::dontSendNotification);
    refreshImportedStretchItems(importedStretchAlgorithm.getSelectedId());
    preserveProjectEdits.setButtonText(strings.text("settings.preserveEdits"));
    autoRegisterTransitions.setTooltip(strings.text("settings.autoRegisterTransitionsHelp"));
    autoVirtualConnections.setButtonText(strings.text("settings.autoVirtualConnections"));
    autoVirtualPitch.setButtonText(strings.text("settings.autoVirtualPitch"));
    autoMergeConsonants.setButtonText(strings.text("settings.autoMergeConsonants"));autoMergeConsonants.setTooltip(strings.text("settings.autoMergeConsonantsHelp"));
    autoVirtualConnections.setTooltip(strings.text("settings.autoVirtualHelp"));autoVirtualPitch.setTooltip(strings.text("settings.autoVirtualPitchHelp"));
    translationLabel.setText(strings.text("settings.translationFile"), juce::dontSendNotification);
    translationReloadLabel.setText({}, juce::dontSendNotification);
    openTranslations.setButtonText(strings.text("settings.openTranslations"));
    openTranslations.setTooltip(strings.text("settings.openTranslationsTip"));
    reloadTranslations.setButtonText(strings.text("settings.reloadTranslations"));
    locateMediaRecursively.setButtonText(strings.text("settings.recursiveMedia"));
    applyButton.setButtonText(strings.text("dialog.apply"));
    refreshAnalysisStatus();
}

void SettingsComponent::refreshImportedStretchItems(int preferredId)
{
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
    juce::Component::SafePointer<SettingsComponent> safe(this);
    VoicebankFolderChooser::open(*this,pathChooser,properties,strings.text("settings.chooseUtauVoicebank"),
        initialPathFor(utauVoicebankPath,true),[safe](const juce::File& directory)
        {
            if (safe == nullptr) return;
            if (directory.isDirectory()) safe->utauVoicebankPath.setText(directory.getFullPathName());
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
    const auto path=utauResamplerPath.getText().trim().unquoted().trim();
    const bool changed=picked||path!=observedResamplerPath;
    observedResamplerPath=path;
    const bool usable=AudioEngine::configuredUtauResampler(path)!=juce::File{};
    utauOutputEngine.setItemEnabled(1,usable);
    if(!usable||changed)utauOutputEngine.setSelectedId(usable?1:2,juce::dontSendNotification);
}

void SettingsComponent::resamplerPicked(const juce::File& file)
{
    if(!file.existsAsFile())return;
    utauResamplerPath.setText(file.getFullPathName());updateUtauResampler(true);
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
    options.componentToCentreAround=this;
    windowLayout::launchDialog(options);
}
}
