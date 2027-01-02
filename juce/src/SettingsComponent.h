#pragma once

#include "I18n.h"
#include "Theme.h"
#include "backend/DiffSingerOptions.h"
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_gui_extra/juce_gui_extra.h>
#include <functional>
#include <memory>
#include <vector>

namespace hachi
{
class SettingsComponent final : public juce::Component
{
public:
    using Applied = std::function<void()>;
    std::function<void()> onPitchDetectorChanged;

    SettingsComponent(I18n& stringsToUse, juce::AudioDeviceManager& devicesToUse,
                      juce::PropertiesFile& propertiesToUse, Applied appliedToUse);
    ~SettingsComponent() override;
    void resized() override;
    void paint(juce::Graphics& g) override { g.fillAll(Palette::panel); }
    void lookAndFeelChanged() override;
    void selectPage(int page) { tabs.setCurrentTabIndex(page, false); }
    void updateUtauResampler(bool picked=false);
    static bool diagnosticOutputSelection(const juce::File& folder);
    static bool diagnosticResamplerSelection(const juce::File& file);
    [[nodiscard]] int diagnosticTabCount() const { return tabs.getNumTabs(); }
    [[nodiscard]] int diagnosticImportedAlgorithmItem() const { return importedAlgorithm.getSelectedId(); }
    [[nodiscard]] int diagnosticImportedStretchAlgorithmItem() const { return importedStretchAlgorithm.getSelectedId(); }
    [[nodiscard]] int diagnosticInferenceDeviceCount() const
    {
        return inferenceDevice.getNumItems();
    }
    [[nodiscard]] int diagnosticCurrentPageChildCount() const
    {
        if (const auto* page = tabs.getCurrentContentComponent())
            return page->getNumChildComponents();
        return 0;
    }
    // The algorithm page's read-only self-check: what the window says about the
    // configuration that is typed into it right now.
    [[nodiscard]] juce::String diagnosticAnalysisStatusText() const { return analysisStatus.getText(); }
    [[nodiscard]] bool diagnosticAnalysisStatusReady() const { return analysisStatusReady; }

private:
    void resamplerPicked(const juce::File& file);
    class PathPicker final : public juce::Component
    {
    public:
        PathPicker();
        void resized() override;
        void setText(const juce::String& text);
        [[nodiscard]] juce::String getText() const;
        void setBrowseTooltip(const juce::String& text);
        void onEdit(std::function<void()> callback){editor.onTextChange=std::move(callback);}
        std::function<void()> onBrowse;

    private:
        juce::TextEditor editor;
        juce::TextButton browseButton { "..." };
    };

    class FormPage final : public juce::Component
    {
    public:
        void paint(juce::Graphics& g) override { g.fillAll(Palette::panel); }
        void addRow(juce::Label& label, juce::Component& editor);
        void addWide(juce::Component& component, int height = 28);
        void resized() override;
    private:
        struct Row { juce::Label* label = nullptr; juce::Component* editor = nullptr; int height = 28; };
        std::vector<Row> rows;
    };

    static juce::Colour colourFromText(const juce::String& text, juce::Colour fallback);
    void loadValues();
    void saveValues();
    void refreshDiffSingerControls();
    void setTexts();
    void refreshAudioValues();
    void applyAudioValues();
    void openAdvancedAudioPanel();
    void refreshImportedStretchItems(int preferredId = 0);
    void chooseUtauVoicebank();
    void chooseUtauWavtool();
    void chooseUtauResampler();
    juce::String observedResamplerPath;
    [[nodiscard]] juce::File initialPathFor(const PathPicker& picker,
                                             bool directory) const;

    I18n& strings;
    juce::AudioDeviceManager& devices;
    juce::PropertiesFile& properties;
    Applied onApplied;
    juce::TabbedComponent tabs { juce::TabbedButtonBar::TabsAtTop };
    FormPage interfacePage;
    FormPage algorithmPage;
    FormPage operationPage;
    FormPage importPage;
    FormPage audioPage;
    FormPage diffSingerPage;
    juce::Label dsBackendLabel, dsDeviceLabel, dsPreviewLabel, dsExportLabel,
                dsAcousticLabel, dsPitchLabel, dsVarianceLabel, dsDepthLabel, dsHelp, dsStatus;
    juce::ComboBox dsBackend, dsDevice, dsPreview, dsExport;
    juce::Slider dsAcoustic, dsPitch, dsVariance, dsDepth;

    juce::Label languageLabel, themeLabel, accentLabel, accentLightLabel, noteColourLabel, noteStyleLabel;
    juce::ComboBox language, theme, noteStyle;
    bool themeEdited=false;
    juce::TextEditor accent, accentLight, noteColour;
    juce::ToggleButton showNoteLabels, softwareRendering;
    juce::Label uiScaleLabel;
    juce::Slider uiScale;
    juce::Label translationLabel, translationReloadLabel, translationStatus;
    juce::TextButton openTranslations, reloadTranslations;

    juce::Label audioDeviceLabel, sampleRateLabel, bufferSizeLabel, currentAudioDevice;
    juce::ComboBox sampleRate, bufferSize;
    juce::TextButton advancedAudio;

    juce::Label gamePathLabel, gameModelLabel, fcpePathLabel, hifiganPathLabel, inferenceLabel,
                inferenceDeviceLabel, utauVoicebankLabel, utauWavtoolLabel,
                utauResamplerLabel;
    juce::TextEditor gamePath, fcpePath, hifiganPath;
    PathPicker utauVoicebankPath, utauWavtoolPath, utauResamplerPath;
    juce::Label pitchDetectorLabel;
    juce::ComboBox pitchDetector, gameModel, inference, inferenceDevice, utauOutputEngine;
    juce::Label utauOutputEngineLabel;
    std::unique_ptr<juce::FileChooser> pathChooser;

    juce::Label shortcutLabel;
    juce::ComboBox shortcutPreset;
    juce::ToggleButton spacePlayback, confirmDestructive;
    juce::ToggleButton showAiButton, injectAiGuide;
    void storeAiPreferences();

    // Read-only answer to "will this configuration run?".  It calls
    // backend::AnalysisService::status() -- the same check the MCP
    // analysis_status command runs -- and prints the result; it probes nothing
    // of its own.
    juce::Label analysisStatus;
    juce::TextButton recheckAnalysis;
    bool analysisStatusReady = false;
    void refreshAnalysisStatus();
    [[nodiscard]] static bool analysisStatusEnabled();

    juce::Label melodyneComposeLabel, melodynePitchLabel, importedAlgorithmLabel,
                importedStretchAlgorithmLabel;
    juce::ComboBox melodyneCompose, melodynePitchSource, importedAlgorithm,
                   importedStretchAlgorithm;
    juce::ToggleButton preserveProjectEdits, locateMediaRecursively, autoRegisterTransitions;
    juce::ToggleButton autoVirtualConnections, autoVirtualPitch, autoMergeConsonants;

    juce::TextButton applyButton;
};
}
