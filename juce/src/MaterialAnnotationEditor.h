#pragma once
#include "MaterialMeasuredPitch.h"
#include "SampleSettings.h"
#include "I18n.h"
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <array>
#include <atomic>
#include <functional>
#include <memory>
#include <optional>

namespace hachi
{
class MaterialAnnotationSession;
// Internal overview layer of OtoWaveformEditorComponent, never a separate
// editor entry point. Shares its owner's exact native draft and owns no device.
class MaterialAnnotationEditor final : public juce::Component,
                                        private juce::ListBoxModel,
                                        private juce::ChangeListener
{
public:
    ~MaterialAnnotationEditor() override;
    void setPublicationValidator(std::function<bool(
        const std::vector<SampleRegionSetting>&, juce::String&)> validator);
    void paint(juce::Graphics&) override;
    void resized() override;
    bool keyPressed(const juce::KeyPress&) override;
    [[nodiscard]] juce::String errorText() const { return status.getText(); }
private:
    friend class OtoWaveformEditorComponent;
    friend class NativeMaterialWaveformEditor;
    // Internal overview only. The owning OTO editor supplies the one shared draft.
    MaterialAnnotationEditor(std::shared_ptr<MaterialAnnotationSession>, I18n&,
        std::function<void(const std::vector<SampleRegionSetting>&)> onSaved);
    std::function<void(const juce::String&)> onEditPronunciation;
    std::function<void()> onJapaneseAutoAnnotation;
    std::function<void()> onPreviewPronunciation;
    bool hasUnpublishedFields() const;
    bool edgeFieldsChanged(const SampleRegionSetting&) const;
    void showEdgeFields(const SampleRegionSetting*);
    void edgeFieldsEdited();
    void updateEdgeSummary();
    static bool applyEdgeFields(SampleRegionSetting&,bool,const juce::String&,const juce::String&,juce::String&);

    juce::Component& overviewWaveform();
    std::optional<juce::Point<float>> overviewEdgeKnob(bool entry) const; // waveform-local centre
    void openDetail(const juce::String& id);
    void createRangeAlias();
    void cancelAlias();
    void listBoxItemDoubleClicked(int, const juce::MouseEvent&) override;
    class Waveform;
    // Melodyne-style registration view: the SAME session rows drawn as note
    // blobs (time x measured pitch). It owns no data and no writer: clicking a
    // blob selects the same list row, double-clicking opens the same detail
    // editor, so both views stay equivalent by construction.
    class NoteView;
    using MeasuredPitchPoint = MaterialMeasuredPitchPoint; // one shared registered-pitch authority
    void setNoteViewVisible(bool);
    void requestMeasuredPitch();
    // Median measured MIDI of one row's voiced frames; empty if none measured.
    std::optional<float> measuredRowPitch(const SampleRegionSetting&) const;
    // Thin wrappers so the owning editor can drive the view in tests.
    int noteViewBlobCount() const;
    std::optional<juce::Point<float>> noteViewBlobCentre(int row) const; // noteView-local
    std::optional<float> noteViewBlobPitch(int row) const;
    juce::Component* noteViewComponent();
    bool noteViewHasMeasuredPitch() const { return measuredPitch && !measuredPitch->empty(); }
    int getNumRows() override;
    void paintListBoxItem(int, juce::Graphics&, int, int, bool) override;
    void selectedRowsChanged(int) override;
    void changeListenerCallback(juce::ChangeBroadcaster*) override;
    juce::String tr(const char* zh, const char* en) const;
    std::vector<juce::String> selectedIds() const;
    const SampleRegionSetting* activeRow() const;
    void refresh(const std::vector<juce::String>& select = {});
    void showFields();
    bool commitFields();
    void showError(const juce::String&);
    void splitAtText();
    void splitAt(double);
    void selectAt(double);
    void selectSourceRange(juce::Range<double>);
    void save();
    void history(bool undo);

    I18n& strings;
    std::function<void(const std::vector<SampleRegionSetting>&)> onSaved;
    std::shared_ptr<MaterialAnnotationSession> session;
    bool rangeSelected = false, selectedRangeBefore = false;
    juce::String selectedRangeAnchor;
    double selectedRangeStart = 0, selectedRangeEnd = 0;
    juce::AudioFormatManager formats;
    juce::AudioThumbnailCache thumbnailCache { 4 };
    juce::AudioThumbnail thumbnail { 512, formats, thumbnailCache };
    std::unique_ptr<Waveform> waveform;
    std::unique_ptr<NoteView> noteView;
    juce::TextButton noteViewToggle;
    bool noteViewVisible = false;
    // Registered GAME/FCPE contour, read through the validated analysis cache
    // (full source SHA). Empty = not measured; never replaced by a guess.
    std::shared_ptr<const std::vector<MeasuredPitchPoint>> measuredPitch;
    juce::String measuredPitchStatus;
    std::shared_ptr<std::atomic<int>> measuredPitchGeneration = std::make_shared<std::atomic<int>>(0);
    juce::ListBox list;
    juce::Label title, status, aliasLabel, extraLabel, cutLabel, batchLabel, segmentLabel, pronunciationKindLabel;
    juce::TextEditor alias, extraAliases, cuts, batchAliases, segmentEditor;
    juce::String segmentBaseline;
    std::array<juce::Label, 5> timingLabels;
    std::array<juce::TextEditor, 5> timings;
    juce::ComboBox pronunciationKindChoice;
    juce::ToggleButton adjacentPronunciation;
    juce::ToggleButton edgeEnabled;
    juce::Label edgeEntryLabel,edgeExitLabel,edgeSummary;
    juce::TextEditor edgeEntry,edgeExit;

    juce::TextButton applyButton, splitButton, renameButton, mergeButton, deleteButton;
    juce::TextButton undoButton, redoButton, saveButton, createAliasButton, cancelAliasButton, detailButton, japaneseAutoButton, previewButton;
    juce::String activeId;
    bool refreshing = false, fieldsDirty = false;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MaterialAnnotationEditor)
};
}
