#pragma once

#include "AudioEngine.h"
#include "ProjectRecovery.h"
#include "I18n.h"
#include "PianoRollComponent.h"
#include "ParameterLaneTabs.h"
#include "SettingsComponent.h"
#include "SampleSettings.h"
#include "VoicebankSettingsComponent.h"
#include "AssetManagerComponent.h"
#include "MaterialPronunciationCatalog.h"
#include "Theme.h"
#include "EditorToolBank.h"
#include "ZoomScrollBar.h"
#include "TimelineComponent.h"
#include "TrackListComponent.h"
#include "backend/MelodyneImporter.h"
#include "backend/MelodyneProvider.h"
#include "backend/AnalysisService.h"
#include <juce_gui_extra/juce_gui_extra.h>
#include <set>
#include <map>
#include <optional>
#include <atomic>

namespace hachi
{
class SpliceEditor;
class OtoWaveformEditorComponent;
class NativeMaterialWaveformEditor;
class AiChatPanel;
class AiChatSession;
class LocalAiPanel;
struct MaterialPronunciationCandidate;
struct MelodyneImportOptimizationOptions;

class EditorViewport final : public juce::Viewport
{
public:
    std::function<void(bool vertical, bool leading)> onZoomBegin;
    std::function<void(bool vertical, double scale)> onZoomDrag;
    std::function<void(int)> onHorizontalPan;
    void visibleAreaChanged(const juce::Rectangle<int>& area) override
    {
        const auto size=getViewedComponent()?getViewedComponent()->getLocalBounds():juce::Rectangle<int>{};
        const bool pan=previousArea.getX()!=area.getX()&&previousArea.getWidth()==area.getWidth()
            &&previousArea.getHeight()==area.getHeight()&&size==previousContent;
        previousArea=area;previousContent=size;
        if(pan&&onHorizontalPan)onHorizontalPan(area.getX());
    }
    void enableZoomHandles() { zoomHandles = true; recreateScrollbars(); }
    std::function<bool(const juce::MouseEvent&, const juce::MouseWheelDetails&)> onWheel;
    void mouseWheelMove(const juce::MouseEvent& event,
                        const juce::MouseWheelDetails& wheel) override
    {
        if (onWheel && onWheel(event, wheel)) return;
        juce::Viewport::mouseWheelMove(event, wheel);
    }
private:
    bool zoomHandles = false;
    juce::Rectangle<int> previousArea,previousContent;
    juce::ScrollBar* createScrollBarComponent(bool vertical) override
    {
        if (!zoomHandles) return juce::Viewport::createScrollBarComponent(vertical);
        auto* bar = new ZoomScrollBar(vertical);
        bar->onResizeBegin = [this, vertical](bool leading)
        { if (onZoomBegin) onZoomBegin(vertical, leading); };
        bar->onResize = [this, vertical](double scale)
        { if (onZoomDrag) onZoomDrag(vertical, scale); };
        return bar;
    }
};

// The bound UTAU heading occupies the track title's slot. Keep button
// semantics for keyboard users and for forwarding from the overflow menu.
class VoicebankHeading final : public juce::TextButton
{
public:
    VoicebankHeading() { setMouseCursor(juce::MouseCursor::PointingHandCursor); }

    int preferredWidth() const
    {
        return juce::roundToInt(titleFont().getStringWidthFloat(getButtonText()))+10;
    }

    void paintButton(juce::Graphics& g, bool highlighted, bool down) override
    {
        auto font=titleFont();
        font.setUnderline(isEnabled() && (highlighted || down || hasKeyboardFocus(false)));
        g.setFont(font);
        g.setColour(Palette::accentLight.withMultipliedAlpha(isEnabled() ? (down ? 0.75f : 1.0f) : 0.5f));
        g.drawText(getButtonText(),getLocalBounds().reduced(5,0),juce::Justification::centredLeft,true);
    }

private:
    static juce::Font titleFont() { return juce::Font(14.0f,juce::Font::bold); }
};

// A button that opens a menu, and says so with the same chevron the mode
// switcher shows.  The text is drawn clear of the arrow's column rather than
// centred over the whole button, so a longer name cannot run into it.
class DropdownButton final : public juce::TextButton
{
public:
    void paintButton(juce::Graphics& g, bool highlighted, bool down) override;
    // Where the text goes, given the whole button.  Pure and static so a check
    // can ask whether a label fits without painting anything.
    [[nodiscard]] static juce::Rectangle<int> textAreaFor(juce::Rectangle<int> bounds);
};

// A tool button that answers the right button too, so a tool can carry its
// own settings without taking a second slot in a row that has none to spare.
class ToolButton final : public juce::TextButton
{
public:
    std::function<void(juce::Point<int>)> onSecondaryClick;
    void mouseDown(const juce::MouseEvent& event) override
    {
        if (event.mods.isPopupMenu() && onSecondaryClick)
        {
            onSecondaryClick(event.getScreenPosition());
            return;
        }
        juce::TextButton::mouseDown(event);
    }
};

class PronunciationCandidateBox;
class MainComponent final : public juce::Component,
                            public juce::FileDragAndDropTarget,
                            public juce::DragAndDropContainer,
                            public juce::DragAndDropTarget,
                            private juce::ChangeListener,
                            private juce::ComponentListener,
                            private juce::Label::Listener,
                            private juce::Timer,
                            private juce::MenuBarModel
{
public:
    bool diagnosticHamood(const juce::File& directory);
    bool diagnosticLocalAi(const juce::File& directory);
    bool diagnosticAiToolContract(const juce::File& directory);
    void applyRenderingPreference();
    void startLiveMcp();
    void stopLiveMcp();
    void pollLiveMcp();
    void checkLiveDsJobs();
    void cancelPendingMcpPlayback();
    void stopEditorTransport(bool rewind);
    bool mcpExportInProgress() const;
    void liveMcpDocumentChanged();
    void showDiffSingerError(const juce::String& message);
    juce::String validateDsScope(bool whole,const juce::String& noteId={}) const;
    void requestDsGeneration(bool pitch,bool whole,const juce::String& noteId={});
    juce::var handleLiveMcp(const juce::var&, bool& respond);
    juce::var liveMcpStatus() const;
    juce::var liveMcpNotes(const juce::var& args, bool selectionOnly) const;
    void finishMcpDiffSinger(bool ok, const juce::String& message = {});
    bool reportMcpDiffSingerError(const juce::String& message);
    struct McpState;
    std::shared_ptr<McpState> mcp;


    // Where a paste lands when nothing says otherwise.  Carried to another
    // track it goes to the moment it was taken from, which is the point of
    // carrying it; dropped back on its own track that would be on top of
    // itself, so there it goes to the playhead, as it always did.  Pure, so
    // the rule can be checked without a window.
    //
    // The pointer comes before the selection because after a copy the
    // selection is what was copied: pasting there put the copy exactly on top
    // of its own original, and off a UTAU track notes are placed rather than
    // pushed along, so nothing appeared to happen at all.
    // Where a copied piece of material lands.
    //
    // The lane under the pointer when there is one, which is the only way to
    // name another track: clicking an empty lane reports no clip and does not
    // say whose lane it was, so before this a paste could only ever go to the
    // track already in hand.  Failing that, the track in hand and the
    // playhead, and if the playhead is not past the original, immediately
    // after it -- so a plain copy-paste still stacks copies end to end.
    struct ClipPasteTarget { juce::String trackId; double seconds = 0.0; };
    [[nodiscard]] static ClipPasteTarget clipPasteTargetFor(
        const juce::String& pointerTrackId, std::optional<double> pointerSeconds,
        const juce::String& trackInHand, double playheadSeconds,
        double sourceStartSeconds, double sourceDurationSeconds);
    // Which clip on a track a phrase goes into: the one covering the moment
    // asked for, else the track's first.  Notes are held relative to their
    // clip, so which clip is chosen decides what their times mean.  Pure, and
    // public so a check can follow the whole chain without a window.
    // The clip a pasted phrase goes into, and what to do when there is
    // none.  A melodic track starts with no clips at all and every
    // note-making path needs one, so pasting onto a track just made did
    // nothing, silently -- the first paste makes the clip, as the first
    // stroke of the draw tool does, and from the same place: the start of
    // the timeline, so the bars before it stay reachable.  One bar is only a
    // seed; a clip with no recording behind it stretches to fit.
    struct PasteClipPlan
    {
        juce::String clipId;      // empty when one has to be made
        bool makeOne = false;     // false and empty means there is nowhere
        // From the start of the timeline, so the bars before the pasted
        // phrase stay reachable.  Carried here rather than written at the
        // call, so it is part of the rule a check can read.
        double startSeconds = 0.0;
        double seedSeconds = 0.0;
    };
    [[nodiscard]] static PasteClipPlan pasteClipPlanFor(const ProjectData& data,
                                                        const juce::String& trackId,
                                                        double atSeconds);
    [[nodiscard]] static juce::String pasteTargetClipIn(const ProjectData& data,
                                                        const juce::String& trackId,
                                                        double atSeconds);
    // Whether importing a UST has to ask which way: with a song already open
    // the choice between opening the new one and laying it beside the old one
    // is the user's, and with nothing open there is no choice to make.
    [[nodiscard]] static bool ustImportNeedsChoice(const ProjectData& data)
    {
        return !data.tracks.empty();
    }
    [[nodiscard]] static double pasteTargetSeconds(
        bool sameTrack, double playheadSeconds, double originSeconds,
        std::optional<double> selectionStartSeconds,
        std::optional<double> askedFor,
        std::optional<double> pointerSeconds);
    // Where a panel should scroll to while playing, or nothing to leave it be.
    // A run that fits the window is shown whole and then held still; anything
    // longer is paged after, as before.  Pure, so it can be checked directly.
    // Where the roll should look after a request to leave source-edit mode.
    // Leaving it really does move the view back to what the timeline is
    // showing; a request that changes nothing must not move it at all, since
    // both the loudness lane and the point tool ask for it on every click.
    // Seconds, not pixels: the two views run at different scales.  Pure.
    // Which stretch clocks a pitch algorithm actually reaches, as picker item
    // ids in display order.  Only two backends read the choice: the neural
    // decoder, which takes it as a splice order, and vslib, which *is* the
    // Signalsmith stretcher this configures.  mld5, mld3, WORLD and llsm2
    // stretch from the time map inside their own renderers and never receive
    // the value -- it is dropped at the dispatch.  Empty means the picker
    // would do nothing and is hidden instead of sitting there inert.
    // What the wheel does in the editors.  The wheel scrolls and the
    // modifiers zoom, which is the way round every other editor of this kind
    // works.  Pure, and public so a check reads the same mapping the handler
    // dispatches on.
    using WheelAction = EditorWheelAction;
    [[nodiscard]] static WheelAction wheelActionFor(const juce::ModifierKeys& modifiers);

    // The two envelope lanes at the bottom of the roll.  Only one can be open:
    // they occupy the same strip and drag the same way, so with both believing
    // they were open a drag went to whichever the roll's tool happened to be
    // while the buttons said something else.
    using EnvelopeLane=EditorLane;
    // Clicking the button for a lane opens it, or closes it if it was already
    // the open one.  Pure, and public so a check reads the same rule the
    // buttons act on.
    [[nodiscard]] static EnvelopeLane nextEnvelopeLane(EnvelopeLane open,
                                                       EnvelopeLane clicked);
    void setEnvelopeLane(EnvelopeLane lane);
    void closeEnvelopeLanes();
    [[nodiscard]] EnvelopeLane openEnvelopeLane() const { return envelopeLane; }

    [[nodiscard]] static std::vector<int> stretchAlgorithmItemsFor(int pitchAlgorithmItemId);

    // What Delete removes.  The piano roll deletes notes and knows nothing of
    // clips, so an imported clip -- which arrives with no notes at all until
    // its analysis finishes -- could not be removed by keyboard: the key was
    // simply not handled, and the material stayed with its waveform showing.
    //
    // Notes first, since a selection of them is the more specific thing to
    // have asked for.  The same order Ctrl+C already uses.
    enum class DeleteTarget { nothing, notes, clip };
    [[nodiscard]] static DeleteTarget deleteTargetFor(bool notesSelected, bool clipSelected);
    void deleteSelectedClip();

    // What the roll draws over the notes, behind one dropdown.  Both switches
    // are looked at while tuning but flipped rarely, so a pair of permanent
    // buttons in the tool row cost more room than they earned.
    struct ViewOptions
    {
        bool noteRange = true;   // the orange box around each note's real extent
        bool envelope = false;   // the note's own amplitude shape, drawn on it
        // The peaks of what was actually synthesised, per note.  Off unless
        // asked for: they exist only for notes that have been rendered and
        // not touched since, so most of the time there is nothing to draw.
        bool utauWaveform = false;
        bool nativeRenderedWaveform = false;
        bool nativeWaveform = true; // warped source preview, available before synthesis
        bool tuningWaves = true; // independent master; source/rendered choices survive hiding
        // The line the note is sung along.  On by default: without it the
        // roll shows where notes are but not what they do.
        bool pitchLine = true;
        bool originalPitchLine = true; // unedited source pitch, drawn as a dashed reference
        bool consonantPitchDashed = false; // optional source-aperiodicity evidence on the target line
        bool lyrics = true;
        bool phonemeInfo = false;
        bool scoreReference = true;
        bool intendedNotes = false; // paint-only, independent of the reference track and detail mode
        bool cleanRange=false,cleanEnvelope=false,cleanOriginal=false;
        bool cleanNotes = true;
        bool followPlayback = false;
    };
    // The settings keys are the ones the two buttons already used, so a
    // project opened after this change still shows what it showed before.
    // Pure, and public so a check reads the same names the application writes.
    [[nodiscard]] static ViewOptions viewOptionsFrom(const juce::PropertySet& properties);
    static void storeViewOptions(juce::PropertySet& properties, const ViewOptions& options);
    // Stable choices share one table for menu presentation and dispatch. Gaps
    // are reserved for the existing track/scope/overlap commands.
    [[nodiscard]] static ViewOptions afterViewMenuChoice(ViewOptions options, int chosen, bool utauEditorActive = true);
    // Semantic track capabilities, shared by menu presentation and invocation.
    // Boolean overloads retain the legacy Hachi/UTAU test/API mapping.
    [[nodiscard]] static ViewOptions afterViewMenuChoice(ViewOptions options, int chosen, TrackType type);
    [[nodiscard]] static bool viewMenuItemEnabled(int chosen, TrackType type);
    [[nodiscard]] static bool viewMenuItemEnabled(int chosen, bool utauEditorActive);
    [[nodiscard]] TrackType selectedEditorTrackType() const;
    bool diagnosticEngineViewCapabilities(const juce::File& output);
    static constexpr int trackPitchScopeMenuItem = 612; // 610/611 belong to track creation.



    // The menu the space around the tracks offers, and the one place a track
    // is made from a menu -- the Track menu's own items come through here too.
    // What the draw tool offers on its own button: the step a drawn note
    // grows by, which is otherwise invisible and unreachable.
    juce::PopupMenu pitchPointModeMenu() const;
    void selectPitchPointMode(int chosen);
    void showPitchPointModeMenu(juce::Point<int> screenPosition);
    juce::PopupMenu flagEditModeMenu() const;
    juce::PopupMenu autoCrossfadeModeMenu() const;
    void selectAutoCrossfadeMode(int chosen);
    void showFlagEditModeMenu(juce::Point<int> screenPosition);
    void selectFlagEditMode(int chosen);
    void showDrawSettingsMenu(juce::Point<int> screenPosition);
    void setDrawLengthDivision(int division);
    void showTrackAreaMenu(juce::Point<int> screenPosition, std::optional<TimelineComponent::Anchor> anchor = {});
    // Its items as they stand, and what choosing one does.
    [[nodiscard]] juce::PopupMenu trackAreaMenu(std::optional<TimelineComponent::Anchor> anchor = {});
    void trackAreaMenuItemChosen(int chosen, std::optional<TimelineComponent::Anchor> anchor = {});
    void addTrackFromMenu(TrackType type);
    void addTrackFromMenu(bool compose); // compatibility entry; delegates typed Hachi or existing audio action
    void refreshTrackEditingInterface(const TrackData* track);
    void refreshTrackPitchItems(const TrackData* track);
    juce::String trackInterfaceOwner;
    TrackType displayedTrackType = TrackType::hachi;
    bool projectedTrackEditable = false;
    bool updatingTrackInterface = false;
    void addReferenceTrackFromMenu();
    void addAccompanimentTrackFromMenu();
    bool selectedTrackIsAccompaniment() const;
    // 导入 MIDI 轨道: a file, then -- when it has more than one track with
    // notes on it -- which of them, then that one as a new track.
    void importMidiTrack();
    void importMidiTrackFrom(const juce::File& file);
    void addMidiTrackFrom(const juce::File& file, int trackIndex);
    // The one way the engine is told about the project.  It carries the track
    // being worked on with it, because a material track's audibility depends
    // on that and the engine decides it while syncing -- sending one without
    // the other would leave the two disagreeing. Returns the preparation
    // generation this sync asked for, which is the exact token an export waits
    // for (a later generation completing satisfies it too).
    std::uint64_t syncAudio(ProjectData data);
    std::uint64_t syncAudioSnapshot(std::shared_ptr<const ProjectData>);
    // A factor-only edit (modulation, velocity, gain, breath, tension, formant,
    // attack) changes how a note is rendered, but not which sources the engine
    // loads. Rebuilding every clip for it stalled large projects. This digest
    // covers exactly the fields rebuildLoadedClips reads, so an unchanged digest
    // can skip the rebuild.
    [[nodiscard]] static juce::String audioInputDigest(const ProjectData& data);

    void rememberDiffSingerParameters();
    std::shared_ptr<const std::vector<UtauNoteWaveform>> rememberedParameterWaveforms;
    juce::String auditionTrackAtLastSync;
    bool deferredSongSync=false, legacyTrackKernel=false;
    std::uint64_t syncedDocument=0;
    std::uint64_t observedDocument=0,observedRevision=0;
    std::uint64_t displayedLevelRevision=0;
    void flushStoppedSong();
    void deleteSelectedTrack();

    // Which track the selection moves to once the one at this index is gone:
    // the one that takes its place, or the one before it when it was last,
    // and none at all when it was the only one.  Left where it was, the
    // selection names a track that no longer exists and every item that acts
    // on "the selected track" stays enabled and does nothing.  Pure, and
    // public so a check reads the same rule the deletion uses.
    [[nodiscard]] static juce::String selectionAfterRemoving(
        const std::vector<TrackData>& tracks, const juce::String& removedId);

    [[nodiscard]] static std::optional<double> viewSecondsLeavingSourceEdit(
        bool wasEnabled, bool nowEnabled, double timelineSeconds);
    [[nodiscard]] static std::optional<int> followViewPosition(
        int viewLeft, int viewWidth, int playheadX, int leftMargin,
        const std::optional<juce::Range<int>>& run);
    // The tracks an export writes, in project order, with the file each goes
    // to.  A track that would not sound -- muted, or unsoloed while something
    // else is soloed -- is left out rather than written as silence, and so is
    // one with no clips.  Naming: the chosen file itself for a single track,
    // "<stem> - <track>.wav" beside it when every track is being written.
    // Pure, so the rule can be checked without a window.
    // Where the export chooser opens.  The folder last exported to, if it is
    // still there; Documents the first time, or if that folder has since been
    // moved or removed.  Pure, so the rule can be checked without a window.
    [[nodiscard]] static juce::File exportStartFile(const juce::File& remembered,
                                                    const juce::String& suggestedName);
    struct ExportTarget { juce::String trackId, trackName; juce::File file; };
    [[nodiscard]] static std::vector<ExportTarget> exportTargets(
        const ProjectData& project, const juce::File& destination,
        const juce::String& onlyTrackId, const juce::String& untitledName,const juce::String& auditionTrackId={});
    MainComponent();
    ~MainComponent() override;

    void paint(juce::Graphics& g) override;
    // Draws after the children: the arrangement lane needs the same "waveforms
    // are being re-measured" notice the roll has, and it owns no such widget.
    void paintOverChildren(juce::Graphics& g) override;
    // The exact caption the arrangement-lane notice draws, or an empty string
    // while it is hidden. One implementation for paint and for a check, so what
    // a check reads is what is drawn.
    [[nodiscard]] juce::String waveformRefreshNoticeText(
        const AudioEngine::NativeWaveformRefreshStatus& refresh) const;
    void resized() override;
    void mouseDown(const juce::MouseEvent& event) override;
    void mouseDrag(const juce::MouseEvent& event) override;
    void mouseUp(const juce::MouseEvent& event) override;
    void mouseDoubleClick(const juce::MouseEvent& event) override;
    // Startup notices (e.g. translation file problems) stay readable: the
    // render-progress timer respects the same hold used for DiffSinger status.
    void showStatusText(const juce::String& text, double holdMilliseconds = 20000.0)
    { statusLabel.setText(text, juce::dontSendNotification); statusLabel.setTooltip(text); diffSingerStatusUntil = juce::Time::getMillisecondCounterHiRes() + holdMilliseconds; }
    // Main-window placement is a view preference, never project state.
    void restoreWindowPlacement(juce::DocumentWindow& window);
    void saveWindowPlacement(juce::DocumentWindow& window);
    void setTrackSettingsVisible(bool visible);
    [[nodiscard]] bool trackSettingsShown() const { return trackSettingsVisible; }
    [[nodiscard]] juce::Rectangle<int> diagnosticPianoBounds() const { return pianoViewport.getBounds(); }
    [[nodiscard]] juce::Rectangle<int> diagnosticTrackAreaBounds() const { return timelineViewport.getBounds(); }
    [[nodiscard]] juce::StringArray diagnosticOverflowItems() const;
    [[nodiscard]] int diagnosticEditBarRows() const { return editBarRows; }
    // GUI198 layout gate: languages x themes x sizes at the current app scale.
    bool diagnosticGui198Layout(const juce::File& directory, juce::String& report);
    bool diagnosticFileOnlyTranslationUi(const juce::File& directory);
    [[nodiscard]] bool diagnosticRegistrationInfoBarShown() const { return registrationInfoBar.isVisible(); }
    void openExternalFile(const juce::File& file);
    void requestClose(std::function<void()> approved);
    void startProjectRecovery();
    bool keyPressed(const juce::KeyPress& key) override;
    bool keyStateChanged(bool isKeyDown) override;
    bool isInterestedInFileDrag(const juce::StringArray& files) override;
    void filesDropped(const juce::StringArray& files, int x, int y) override;
    bool isInterestedInDragSource(const juce::DragAndDropTarget::SourceDetails&) override;
    void itemDropped(const juce::DragAndDropTarget::SourceDetails&) override;
    bool shouldDropFilesWhenDraggedExternally(const juce::DragAndDropTarget::SourceDetails&,
                                             juce::StringArray&, bool&) override;
    // Which tool is in hand, and what a layout pass does to it.  A rule in
    // resized() used to take the point tool away again, so no pure function
    // could have caught it: a check has to press the button on a real window
    // and then let the window lay itself out, as every selection does.
    void diagnosticPressTool(PianoRollComponent::Tool wanted);
    // Edit > 汉字转拼音.
    static constexpr int hanziToPinyinMenuItem = 52;
    // The edit menu as it is built right now: whether it offers an item, and
    // if it does, whether the item is enabled.
    [[nodiscard]] std::optional<bool> diagnosticEditMenuItemEnabled(int itemId);
    void diagnosticChooseMenuItem(int itemId);
    void diagnosticSelectTrack(const juce::String& trackId);
    // The track area's 导入 MIDI 轨道.
    static constexpr int importMidiTrackMenuItem = 4;
    static constexpr int accompanimentTrackMenuItem = 610;
    static constexpr int emptyTuningClipMenuItem = 611;
    static constexpr int duplicateTrackMenuItem=897;
    static constexpr int editorTypeFirst=940,editorTypeLast=944, switchToUtau=945, switchToDiffSinger=946;
    bool canChangeEditor(const TrackData&) const;
    void addEditorTypeMenu(juce::PopupMenu&,const TrackData&);
    void selectTrackEditor(const juce::String&,int);
    void duplicateTrackFromMenu(const juce::String&);
    // Track menu: selected MLD5 track's rendering grid.
    static constexpr int mld5NativeGridMenuItem = 870;
    static constexpr int editingMixFirstMenuItem = 871;
    static constexpr int editingMixLastMenuItem = 873;
    static constexpr int editingMixFaderMenuItem = 874;
    // Track menu: measure this track's source F0 again from its own media and
    // write the contours back as one undo step.
    static constexpr int reanalyseSourcePitchMenuItem = 877;
    struct MenuItemState
    {
        int id = 0;
        juce::String text;
        bool enabled = false;
    };
    [[nodiscard]] std::vector<MenuItemState> diagnosticTrackAreaMenu();
    [[nodiscard]] juce::String diagnosticSelectedTrack() const { return selectedTrackId; }
    void diagnosticSelectNotes(const std::vector<juce::String>& ids) { pianoRoll.setSelectedNoteIds(ids); }
    [[nodiscard]] juce::String diagnosticStatusText() const { return statusLabel.getText(); }
    [[nodiscard]] ProjectModel& diagnosticProject() { return project; }
    void diagnosticAssetAudio(const juce::File& output, const juce::File& source,
                              std::function<void(bool)> completed);
    void diagnosticOtoAudio(const juce::File& output, std::function<void(bool)> completed);
    [[nodiscard]] PianoRollComponent& diagnosticPianoRoll() { return pianoRoll; }
    [[nodiscard]] TimelineComponent& diagnosticTimeline() { return timeline; }
    [[nodiscard]] PianoRollComponent::Tool diagnosticTool() const;
    void diagnosticRefreshControls();
    [[nodiscard]] juce::ToggleButton& diagnosticNativeAudioOverlapButton() { return nativeAudioOverlapButton; }
    bool diagnosticDiffSingerExpressionLane();
    void diagnosticLoadDiffSingerBank(const juce::String& trackId, const juce::File& directory);
    bool diagnosticPitchPersistence(const juce::File& original, const juce::File& output, bool reopenOnly);
    bool diagnosticPitchRestore(const juce::File& output);
    bool diagnosticPitchOffset(const juce::File& output);
    bool diagnosticAccompaniment(const juce::File& output);
    void diagnosticAccompanimentTempo(const juce::File& output, const juce::File& audioFile,
                                      std::function<void(bool)> completed);
    void diagnosticWavExport(const juce::File& output, std::function<void(bool)> done);
    void diagnosticIsolatedExport(const juce::File&,std::function<void(bool)>);
    // Export-queue acceptance: proves an export asked for while the song's
    // audio is still being prepared is queued and writes the same bytes as a
    // settled export of the same content, and that HACHI_EXPORT_PREP_QUEUE=0
    // still reproduces the old immediate refusal. Needs a real project file for
    // the window-level half; the engine-level half runs without one.
    void diagnosticExportPreparationQueue(const juce::File& output,
                                          juce::File projectFile,
                                          std::function<void(bool)> done);
    void diagnosticParameterRetake(const juce::File& output, const juce::File& bank, std::function<void(bool)> done);
    bool diagnosticContinuousFlag(const juce::File& output);
    bool diagnosticClassicFlagLane(const juce::File& output);
    // The real preset picker, its entries, and neighboring toolbar bounds.
    struct EnvelopePresetLayout
    {
        juce::StringArray items;
        juce::Rectangle<int> picker;
        juce::Rectangle<int> viewMenu;
        int rightControlsStart = 0;
    };
    [[nodiscard]] EnvelopePresetLayout diagnosticEnvelopePresetLayout(juce::Image* preview = nullptr);
    // The texts refreshed again, as closing the settings does.
    void diagnosticRefreshTexts();
    bool diagnosticHasEditorViewItems();
    bool diagnosticSingleEntryUi(const juce::File& output);
    bool diagnosticTrackEditingInterfacesUi(const juce::File& output);
    bool diagnosticNativeWorkflow(const juce::File& output, const juce::File& nsfModel);
    bool diagnosticMaterialSourceReplacementUi(const juce::File& output, const juce::File& nsfModel);
    bool diagnosticMaterialCycleUi(const juce::File& output);
    // Operate the real widgets/picker on a real project: parameter sliders,
    // painted pitch line vs prepared request, and continuous-material replace.
    bool diagnosticNativeThreeSliderUi(const juce::File& output, const juce::File& projectFile,
        const juce::File& libraryRoot);
    // Operate the real picker on the TRUE middle note of one continuous physical
    // owner: replacement must change the binding or report a concrete error,
    // never silently return.
    bool diagnosticContinuousMiddleReplaceUi(const juce::File& output, const juce::File& projectFile,
        const juce::File& libraryRoot);
    bool diagnosticNativePitchEditingUi(const juce::File& input,const juce::File& output);
    bool diagnosticAsyncProjectOpenUi(const juce::File& input,const juce::File& output);
    juce::String diagnosticMaterialCycleSnapshot() const;
    bool diagnosticMaterialPickerScopeUi(const juce::File& output, const juce::File& readOnlyLibrary = {});
    PronunciationCandidateBox* diagnosticMaterialPicker() const;
    bool diagnosticMaterialPickerReady() const;
    juce::String diagnosticMaterialPickerQuery() const;
    bool diagnosticMaterialWheelActive() const;
    int diagnosticMaterialInventoryBuilds() const;
    std::uint64_t diagnosticMaterialInventoryToken() const;
    juce::String diagnosticMaterialPickerPhase() const;
    juce::String diagnosticMaterialPickerQueryStatus() const;
    juce::String diagnosticMaterialPickerMode() const;
    juce::String diagnosticMaterialPickerReason() const;
    int diagnosticMaterialPickerCandidateCount() const;
    double diagnosticMaterialPickerBusyStartedMs() const;
    double diagnosticMaterialPickerElapsedMs() const;
    juce::var diagnosticMaterialPickerQueryEvidence() const;
    void diagnosticMaterialPickerExpireLookupForTest();
    bool diagnosticMaterialVariantHandoffUi(const juce::File& output);
    bool diagnosticSpliceEditing(const juce::File& output,const juce::File& song);
    bool diagnosticSplicePitch(const juce::File& output,const juce::File& song,const juce::StringArray& recordings);
    bool diagnosticWrenchSync(const juce::File& output,const juce::File& song={});
    bool diagnosticProjectRegistrationUi(const juce::File& output);
    bool diagnosticRegistrationJapaneseChoiceUi(const juce::File& output);
    bool diagnosticSourcePreviewUi(const juce::File& output);
    bool diagnosticNativeMaterialOverlapUi(const juce::File& output);
    bool diagnosticNativeScoreReplacementUi(const juce::File& output, const juce::File& nsfModel);
    bool diagnosticNativeModulationInspectorUi(const juce::File& output);
    bool diagnosticJapanesePronunciationUi(const juce::File& output);
    bool diagnosticRealMultiBridgeWindow(const juce::File& projectFile,const juce::File& output);
    // End-to-end message-thread cost of the real open/select/edit/undo paths.
    bool diagnosticInteractionProfile(const juce::File& projectFile,const juce::File& output);
    // Prints the roots the material manager itself considers registered, using
    // the real preferences (no HACHI_TEST_SETTINGS_DIR). Read-only.
    void diagnosticPrintRegisteredMaterialRoots() const;
    bool diagnosticNativeForceConnectionUi(const juce::File& output);
    // Drives the real piano-roll note menu (capture / apply / remove tuning
    // favourites) through MainComponent's own handlers. Isolated settings only.
    bool diagnosticTuningFragmentUi(const juce::File& output);
    // Delivered project in a real native window: layers, pitch line, favourites,
    // the actual wrench button + note view, save -> cold reopen.
    bool diagnosticDeliverableWindow(const juce::File& project, const juce::File& output);
    void diagnosticCommunityDatasetImportUi(const juce::File& output, std::function<void(bool)> finished);
    void diagnosticMaterialLanguageUi(const juce::File&,std::function<void(bool)>);
    void diagnosticAutomaticMaterialSelectionUi(const juce::File& output, std::function<void(bool)> finished);
    void diagnosticMaterialOperationsProfile(const juce::File& bank,const juce::File& output,std::function<void(bool)> finished);
    void diagnosticJapaneseAutoAnnotationUi(const juce::File& output, const juce::File& modelRoot,
        const juce::File& recording, std::function<void(bool)> finished);
    [[nodiscard]] bool diagnosticRenderOrderPicker();
    [[nodiscard]] bool diagnosticIntegratedLayout(const juce::File& directory);
    [[nodiscard]] bool diagnosticScrollZoom(const juce::File& directory);
    [[nodiscard]] bool diagnosticClipSplit(const juce::File& directory);
    [[nodiscard]] bool diagnosticClipTrim(const juce::File& directory);
    [[nodiscard]] bool diagnosticTimelineSelection(const juce::File& directory);
    [[nodiscard]] bool diagnosticClipMerge(const juce::File& directory);
    [[nodiscard]] bool diagnosticClipGainKnob(const juce::File& directory);
    [[nodiscard]] bool diagnosticNativeRenderedWaveform(const juce::File& directory, const juce::File& modelDirectory = {});
    [[nodiscard]] bool diagnosticNativeWaveformPreview(const juce::File& directory);
    [[nodiscard]] bool diagnosticNativeNoteMove(const juce::File& directory);
    [[nodiscard]] bool diagnosticNativeNoteCopyPaste(const juce::File& directory);
    [[nodiscard]] bool diagnosticNativeSourcePitch(const juce::File& directory,
                                                   const juce::File& models);
    [[nodiscard]] bool diagnosticTimelineNotes(const juce::File& directory);
    [[nodiscard]] bool diagnosticTrackGainEnvelope(const juce::File& directory);
    [[nodiscard]] bool diagnosticAdvancedEnvelope(const juce::File& directory);
    [[nodiscard]] bool diagnosticModelessOto(const juce::File& directory);
    [[nodiscard]] bool diagnosticOtoContinuity(const juce::File& directory,const juce::File& profileBank = {});
    [[nodiscard]] bool diagnosticAdvancedEnvelopePanel(const juce::File& directory);
    [[nodiscard]] bool diagnosticNativeEnvelope(const juce::File& directory);
    [[nodiscard]] bool diagnosticEmptyTuningClip(const juce::File& directory);
    [[nodiscard]] bool diagnosticClipEditorScope(const juce::File& directory);
    [[nodiscard]] bool diagnosticNoteHints(const juce::File& directory);
    [[nodiscard]] bool diagnosticCrossRegionEditing(const juce::File& directory);
    [[nodiscard]] bool diagnosticHamoodPersistence(const juce::File& directory);
    [[nodiscard]] bool diagnosticProjectSafety(const juce::File& directory);
    bool diagnosticTrackViews(const juce::File&);
    bool diagnosticTrackReorder(const juce::File&);
    bool diagnosticDecibelInput(const juce::File&);
    bool diagnosticPanelSplit(bool restore);
    bool diagnosticClipLength(const juce::File&);
    bool diagnosticMaterialOwner(const juce::File&);
    void diagnosticAnalysisDelivery(const juce::File&,std::function<void(bool)>);
    void diagnosticResumeAnalysis(const juce::File&,const juce::File&,std::function<void(bool)>,int poll=0);
    bool diagnosticDsScope();
    bool diagnosticDiffSingerHistoryPlayback(const juce::File&,const juce::File&);
    bool diagnosticUtauSelectionScope(const juce::File&);
    bool diagnosticUtauSelectionPlayback(const juce::File&,const juce::File&);
    bool diagnosticPianoTransport(const juce::File&,const juce::File&);
    bool diagnosticSelectionTransport();
    bool diagnosticMcpTransport(const juce::File&);
    bool diagnosticDsJobs();
    void diagnosticSavePoint(const juce::File&,std::function<void(bool)>);
    [[nodiscard]] bool diagnosticNormalDisplay(const juce::File& directory);
    [[nodiscard]] bool diagnosticIndependentZoom();
    [[nodiscard]] bool diagnosticNsfPicker();
    [[nodiscard]] bool diagnosticMld5Picker(const juce::File& output);
    [[nodiscard]] bool diagnosticMld5RenderOrderUi(const juce::File& output);
    [[nodiscard]] bool diagnosticEditingMixMenu(const juce::File& fixture,const juce::File& output);
    [[nodiscard]] bool diagnosticVoicebankSelection(const juce::File& output, const juce::File& bank);
    void diagnosticNativeVibrato(const juce::File& folder, std::function<void(bool)> finished);
    [[nodiscard]] bool diagnosticOutputEngine(const juce::File& folder, const juce::File& modelFolder, const juce::File& wavtool);
    [[nodiscard]] bool diagnosticChineseCvvc(const juce::File& folder, const juce::File& modelFolder);

private:
    friend bool runSpliceSmoke(const juce::File&);
    void updatePlaybackFollow(double seconds,bool playing);
    [[nodiscard]] juce::PopupMenu clipContextMenu(const juce::String& clipId, double seconds);
    void clipContextMenuItemChosen(int result, const juce::String& clipId, double seconds);
    std::unique_ptr<juce::AlertWindow> makeClipLengthDialog(const juce::String&);
    bool applyClipLengthText(const juce::String&,const juce::String&);
    bool applyClipEditDialog(const juce::String&,const juce::AlertWindow&,juce::String&);
    void showClipLengthDialog(const juce::String&);
    void showAccompanimentTempo(const juce::String& clipId);
    static constexpr int recogniseTempoMenuItem = 6;
    void addOutputEngineMenu(juce::PopupMenu& menu, const juce::String& trackId);
    juce::PopupMenu phonemizerMenu(const TrackData& track);
    void showPhonemizerMenu();
    bool outputEngineItemChosen(int result, const juce::String& trackId);
    void showOutputEngineMenu(const juce::String& trackId, juce::Point<int> at);
    void showTrackResamplerSettings(const juce::String& trackId);
    void changeListenerCallback(juce::ChangeBroadcaster* source) override;
    void timerCallback() override;
    void updateNoteDanceKeys();
    bool noteDanceF8WasDown = false;
    struct ScrollZoomAnchor
    {
        double zoom = 1.0, anchor = 0.0, pixelOffset = 0.0;
        bool leading = false;
    } scrollZoomAnchor, timelineScrollZoomAnchor;
    juce::StringArray getMenuBarNames() override;
    juce::PopupMenu getMenuForIndex(int topLevelMenuIndex,
                                    const juce::String& menuName) override;
    void menuItemSelected(int menuItemID, int topLevelMenuIndex) override;
    void refreshTexts();
    void refreshProjectControls(const ProjectData* reuseSnapshot = nullptr);
    void refreshSelectedNoteParameter();
    void applySelectedNoteParameter();
    [[nodiscard]] bool selectedTrackIsUtau() const;
    void adjustHorizontalZoom(double factor, bool upperPane = false);
    void adjustVerticalZoom(double factor, bool upperPane = false);
    double timelineHorizontalZoom = 140.0;
    double timelineVerticalZoom = 1.0;
    void refreshStretchAlgorithmItems(int preferredId = 0);
    void chooseUtauVoicebank();
    bool selectVoicebank(const juce::String& trackId, const juce::File& directory);
    void showVoicebankSettings();
    // Crossfades the shared boundaries of the selected adjacent notes.
    void spliceSelectedNotes();
    void refreshSpliceButton();
    // Open the oto / four-region editor straight on the entry a note uses,
    // without going through the voicebank list.  Empty noteId uses the
    // current selection.
    void showRegionEditorForNote(const juce::String& noteId = {});
    // 单独OTO编辑: the same editor, working on one note's own copy of its entry.
    void showNoteOtoEditorForNote(const juce::String& noteId);
    // 播放原音 in either OTO window: this window's output device, with the
    // song stopped before the recording starts.
    void attachOtoPlayback(OtoWaveformEditorComponent& editor);
    void attachOtoPlayback(NativeMaterialWaveformEditor& editor);
    void stopOtoPreviews();
    void startPreparedPlayback();
    void refreshAfterVoicebankChange();
    std::uint64_t seenVoicebankFilesRevision = SampleSettings::voicebankFilesRevision();
    ModelessWindows voicebankWindows, noteOtoWindows, tempoWindows, settingsWindows;
    std::vector<juce::Component::SafePointer<NativeMaterialWaveformEditor>> otoPreviews;
    std::vector<juce::Component::SafePointer<OtoWaveformEditorComponent>> voicePreviews;
    bool bindDefaultUtauVoicebank(const juce::String& trackId);
    void noteLabelCommitted(const juce::String& noteId);
    void commitNoteAlias();
    void commitNoteFlags();
    void commitNoteConsonantVelocity();
    void setToolButton(juce::Button& selected);
    // Mirrors the roll’s current tool onto the tool row.
    void syncToolButtonsToRoll();
    // Mirrors the piano roll's current tool onto the tool row, so F6, the Edit
    // menu and the buttons always agree.
    void togglePlayback(std::optional<double> auditionStart={});
    void requestEditingMixPlayback(float position, std::optional<double> seek = {});
    void setEditingMixPosition(float position);
    void showEditingMixFader();
    void finishPendingEditingMixPlayback();
    void armSelectionPlayback(std::optional<double> auditionStart={});
    std::optional<double> pendingAuditionStart;
    struct PlaybackRequestScope {
        std::uint64_t document=0,revision=0;
        juce::String track,clip;
        std::vector<juce::String> notes;
        bool operator==(const PlaybackRequestScope&) const = default;
    } pendingPlaybackScope;
    PlaybackRequestScope playbackRequestScope() const;
    void cancelSupersededPlayback();
    void setTracksCollapsed(bool collapsed);
    void refreshCollapseIcon();
    void newProject();
    void openProject();
    void replaceImportedProject(ProjectData replacement);
    bool loadProjectFile(const juce::File& file, bool recovering = false, bool offerRegistration = true);
    void loadProjectFileAsync(const juce::File& file);
    bool finishProjectLoad(const juce::File& file,bool recovering,bool offerRegistration,const juce::String& warning);
    juce::ThreadPool projectOpenPool{1};
    std::shared_ptr<std::atomic<std::uint64_t>> projectOpenSerial=std::make_shared<std::atomic<std::uint64_t>>(0);
    void showRecoveryDialog(bool automatic = false);
    void discardProjectRecovery();
    void askToKeepTtsMaterials(std::function<void()> proceed);
    void finishTtsMaterialChoice(juce::File target,juce::File pending,ProjectModel::SavePoint point,
                                 std::function<void()> proceed,std::function<void(juce::String)> stopped);
    void diagnosticMaterialSwitch(const juce::File&,std::function<void(bool)>);
    juce::File pendingTtsMaterials() const;
    juce::String closedTtsSession;
    bool restoreProjectRecovery(const ProjectRecovery::Entry& entry);
    void saveProject(std::function<void(bool)> completion = {});
    void saveProjectAs(std::function<void(bool)> completion = {});
    bool saveProjectTo(const juce::File& file);
    bool saveProjectWithMaterials(const juce::File&,bool& cacheSaved,juce::String& error);
    bool projectSavePending=false;
    void saveProjectAsync(juce::File,std::function<void(bool)>);
    bool finishProjectSave(const juce::File&,std::uint64_t revision,ProjectModel::SavePoint);
    bool hasUnsavedProject() const {return project.savePoint()!=savedPoint;}
    void markCurrentSaved(){savedPoint=project.savePoint();savedProjectRevision=project.revisionNumber();}
    ProjectModel::SavePoint savedPoint;
    juce::Component::SafePointer<juce::AlertWindow> unsavedProjectDialog;
    bool unsavedCheckPending=false;
    void performWithUnsavedCheck(std::function<void()> action);
    void commitPendingProjectEdits();
    void addRecentProject(const juce::File& file);
    void restoreRecentProjects();
    void exportMixdown();
    void requestTrackExport(const juce::String& trackId);
    void chooseExportDestination(const juce::String& trackId, WavExportOptions options,
                                 const std::vector<juce::String>& scopeNoteIds = {},
                                 juce::Range<double> range = {});
    void exportLastRender();
    void rememberExportDirectory(const juce::File& directory);
    juce::File lastExportDirectory;
    void showWavExportOptions(std::function<void(WavExportOptions)> confirmed,
                              const juce::String& trackId = {},
                              const std::vector<juce::String>& scopeNoteIds = {},
                              juce::Range<double> range = {});
    void startExport(std::vector<ExportTarget> targets,
                     const std::vector<juce::String>& scopeNoteIds,
                     juce::Range<double> range, WavExportOptions options);
    void finishExport();
    // Mixing a whole song is minutes of work, and doing it inside a timer tick
    // froze the window -- no repaint, no progress, no cancel, audio device
    // detached for the duration. The same work now runs on this Main-owned
    // single writer instead, and only the status and the teardown come back to
    // the message thread. exportWav itself still pins preparationMutex, so an
    // edit cannot mix two project generations; exportWaitingForRender stays
    // true for the whole write so every existing "an export is running" guard
    // (in this file and the other Main translation units) still refuses edits.
    struct ExportWriteJob;
    void beginAsyncExport();
    // Reaches into the owned writer from the message thread (the type is only
    // complete in the implementation file, so the tick cannot use it directly).
    void requestExportWriteCancel();
    // `cancelled`: the writer stopped because the user asked it to, which is
    // not a failure and must not open an error dialog. A cancelled run deletes
    // the files it wrote, so a cancelled export never leaves a half set behind.
    void finishAsyncExport(bool ok, const juce::String& error, int written,
                           bool cancelled = false);
    void stopExportWriter();
    // The one teardown of a finished export, for either entry: state machine,
    // status text, error dialog, audition scope and trace line are decided once
    // (finishExport has the older, inline entry).
    void finishExportOutcome(bool ok, const juce::String& error, int written, bool cancelled,
                             double startedMs, const char* traceTag);
    // HACHI_UI_EXPORT_SINGLE_PATH=0 restores the old dispatch: the tick picks
    // between the owned writer and the message-thread inline loop according to
    // HACHI_UI_EXPORT_WORKER, and the inline loop waits for preparation inside
    // exportWav without any cancel. At the default the writer is the only entry
    // the tick can reach, so there is one GUI path to an export.
    [[nodiscard]] static bool uiSingleExportPath();
    // ONE answer to "an export is holding this project, so a project edit may
    // not start". The condition used to be spelled out at every gate in this
    // file and in the other Main translation units (ExportWaitAuthority.h has
    // the definition and HACHI_UI_EXPORT_WAIT_AUTHORITY=0 for the old inline
    // read). Callers keep their own extra conditions; this answers only the
    // export part, identically everywhere.
    [[nodiscard]] bool exportBlocksProjectEdits() const;
    [[nodiscard]] static bool uiExportWorkerEnabled();
    // HACHI_UI_EXPORT_CANCEL_WRITER=0 restores the exact old behaviour: the
    // cancel control disappears as soon as the writer owns the pass and a click
    // in that window is silently dropped.
    [[nodiscard]] static bool uiExportWriterCancelEnabled();
    // HACHI_UI_WAVE_BANNER=0 restores the banner that reused the render key and
    // showed no counts (and no indicator on the arrangement lane).
    [[nodiscard]] static bool uiWaveBannerEnabled();
    // HACHI_UI_RENDER_CANCEL=0 restores "a whole-song pre-render cannot be
    // stopped": no control, no engine entry point, no cancelled status.
    [[nodiscard]] static bool uiRenderCancelEnabled();
    std::unique_ptr<AudioEngine> exportSession;
    juce::ThreadPool retiredExports{1};
    void releaseExportSession();
    std::unique_ptr<ExportWriteJob> exportWriteJob;
    std::function<void(bool,const juce::String&,bool)> exportMcpCompletion;
    bool exportWriting = false;
    std::shared_ptr<std::atomic<int>> exportWriteDone = std::make_shared<std::atomic<int>>(0);
    double exportWriteStartedMs = 0.0;
    // A queued export waits for the engine's preparation completion signal,
    // never on the message thread: the 30 Hz tick reports the wait with elapsed
    // seconds and keeps the cancel affordance live. Nothing here blocks a tick.
    std::uint64_t pendingExportGeneration = 0;
    double exportWaitStartedMs = 0.0;
    int exportWaitShownTenths = -1;
    bool exportCancelRequested = false;
    // True once that click has been handed to the owned writer; the status then
    // says "cancelling" instead of "waiting", so the control and the message can
    // never disagree about which phase the export is in.
    bool exportWriteCancelForwarded = false;
    [[nodiscard]] int exportWaitElapsedTenths() const;
    void cancelQueuedExport();
    // A short-lived status line that outlives the tick that produced it (via the
    // existing showStatusText hold): a cancel is only useful if the user can read
    // that it happened, and the ordinary 30 Hz status would replace it 33 ms later.
    // --- cancelling a whole-song pre-render --------------------------------
    // The pre-render is the one long operation with no other control while it
    // runs; this is its entry point. The request goes to the engine's own
    // preparation thread and that thread settles the clips it abandoned, so the
    // window only ever observes "preparing" or "not preparing".
    // (The control itself is cancelRenderButton, declared with the other footer
    // widgets.)
    bool renderCancelPending = false;
    double renderCancelRequestedMs = 0.0;
    // How long the song has been visibly pre-rendering, so a render that takes
    // one tick does not make a control appear and disappear.
    double renderProgressSinceMs = 0.0;
    void cancelPrerender();
    // Diagnostic-only (HACHI_UI_TICK_TRACE): one line per 30 Hz tick with the
    // tick total and its two heavy sub-costs, so the UI heartbeat while an
    // export writes can be read from the timestamps. Empty in normal runs.
    juce::String uiTickTracePath =
        juce::SystemStats::getEnvironmentVariable("HACHI_UI_TICK_TRACE", {});
    juce::String uiExportBenchTarget =
        juce::SystemStats::getEnvironmentVariable("HACHI_UI_BENCH_EXPORT", {});
    bool uiExportBenchDone = false;
    double uiBenchOpenedMs = 0.0;
    ProjectData projectForExport(const ProjectData& data, const std::vector<ExportTarget>& targets,
                                 juce::Range<double> range) const;
    // The marquee that was last set going.  Kept from the moment play starts,
    // so pausing partway through does not shorten it.
    std::vector<juce::String> lastRenderedNoteIds;
    juce::Range<double> lastRenderedSpan;
    void importAudio();
    juce::String addAnalysedAudioFile(const juce::File& file, double durationSeconds,
                              double startSeconds = 0.0,
                              const juce::String& targetTrackId = {},
                              const VoicebankOtoEntry* oto = nullptr,
                              UtauMode otoMode = UtauMode::classic);
    std::pair<double, juce::String> audioDropTarget(int x, int y) const;
    void importAssetAudio(const juce::File& file, const juce::File& root, int otoKind,
                          double startSeconds, const juce::String& trackId,
                          juce::Point<int> menuScreenPosition, const juce::String& audioVariantId = {});
    enum class MaterialInputAction { insert, replace };
    enum class MaterialInputCompletion { uiDismissal, sourceCommitted };
    struct MaterialInputSession;
    struct MaterialPickerInventoryCache;
    std::shared_ptr<MaterialPickerInventoryCache> materialPickerInventoryCache;
    [[nodiscard]] std::vector<MaterialPronunciationCatalog::Root> collectMaterialCatalogRoots(const ProjectData&) const;
    std::optional<std::vector<MaterialPronunciationCatalog::Root>> materialCatalogRootsForTest; // isolated synthetic diagnostic only
    [[nodiscard]] bool automaticMaterialSelectionAvailable() const;
    struct AutoMaterialSelectionState;
    std::shared_ptr<AutoMaterialSelectionState> autoMaterialSelectionState;
    ModelessWindows autoMaterialSelectionWindows;
    void showAutomaticMaterialSelection(const std::vector<juce::String>& noteIds = {}, bool explicitScope = false);
    // Tuning favourites: library beside the preferences file (so it honours
    // HACHI_TEST_SETTINGS_DIR), payload = project codec bytes. These are the
    // only writers the piano-roll menu reaches.
    [[nodiscard]] juce::File tuningFragmentLibraryFile() const;
    [[nodiscard]] const TrackData* trackOfNote(const ProjectData&, const juce::String& noteId) const;
    bool captureTuningFragmentNamed(const std::vector<juce::String>& noteIds, const juce::String& name, juce::String& error);
    bool applyTuningFragmentById(const juce::String& fragmentId, const juce::String& contextNoteId, double atSeconds, juce::String& error);
    bool removeTuningFragmentById(const juce::String& fragmentId, juce::String& error);
    void promptCaptureTuningFragment(const std::vector<juce::String>& noteIds);
    void refreshMaterialCollections();
    std::shared_ptr<std::atomic_bool> collectionPreviewCancel;
    void placeMaterialCollection(juce::String id,juce::String lane,double seconds);
    void previewAutomaticMaterialSelection(const std::shared_ptr<AutoMaterialSelectionState>&);
    void applyAutomaticMaterialSelection(const std::shared_ptr<AutoMaterialSelectionState>&);
    void cancelAutomaticMaterialSelection(); // shutdown: cancel, drain accepted worker, then release this owner's gate
    void showMaterialPronunciationInput(MaterialInputAction action = MaterialInputAction::insert,
        const juce::String& targetNoteId = {}, const juce::String& initialQuery = {},
        const std::vector<juce::String>& sequenceNoteIds = {},int cycleSteps = 0, bool explicitQuery = false,
        std::shared_ptr<MaterialInputSession> previousQuery = {}, bool browseAll = false,bool liveQuery=false);
    void cycleMaterialSource(const juce::String& noteId,int steps);
    bool materialViewCurrent(const std::shared_ptr<MaterialInputSession>&) const;
    void presentMaterialPronunciationInput(const std::shared_ptr<MaterialInputSession>&);
    juce::String materialPickerStatusText(const std::shared_ptr<MaterialInputSession>&) const;
    juce::String materialPickerModeText(const std::shared_ptr<MaterialInputSession>&) const;
    void pollMaterialPronunciationInput(const std::shared_ptr<MaterialInputSession>&);
    void chooseMaterialPronunciation(const std::shared_ptr<MaterialInputSession>&, const MaterialPronunciationCandidate&,bool contextOnly=false);
    void finishMaterialPronunciationInput(bool accepted,const juce::String& error={},
        MaterialInputCompletion completion=MaterialInputCompletion::uiDismissal);
    void dismissMaterialPronunciationInput();
    juce::var liveMaterialChoice(const juce::String&,const juce::var&,juce::String&);
    juce::String livePickerToken,livePickerResult,livePickerError;
    std::uint64_t livePickerSerial=0,livePickerDocument=0;
    void componentVisibilityChanged(juce::Component&) override;
    void componentBeingDeleted(juce::Component&) override;
    juce::Component::SafePointer<juce::CallOutBox> materialPronunciationPopup;
    juce::Component::SafePointer<juce::Component> materialPopupParentForTest; // diagnostic peerless embed only; production stays null
    juce::Component* materialPronunciationObserved = nullptr;
    std::shared_ptr<MaterialInputSession> materialInputSession;
    std::uint64_t materialInputSerial = 0;
    juce::String materialLastPickerDiagnostic; // bounded last finish facts, never owns a session/worker
    int materialPickerRefreshCount = 0; // GUI198: open picker re-indexed after material changes
    int materialRecommendationBuildCount=0,materialCycleCommitCount=0; // diagnostic actual actions, not a cache authority
    std::set<juce::String> materialAliasResumes;
    void openSelectedMaterialEditor(bool quick, const juce::String& noteId = {});
    // One resolver for "the selected note's source recording + manifest + IDs";
    // the quick/manager editors and the wrench registration mode all use it.
    std::uint64_t materialSourceOpenSerial=0;
    void resolveSelectedMaterial(const juce::String& noteId,
        std::function<void(const juce::File&, const juce::File&, const juce::String&, const juce::String&,juce::Range<double>)> then);
    bool checkMaterialIdentity(const juce::File& source, const juce::File& manifest,
        const juce::String& pronunciationId, const juce::String& audioVariantId);
    // Wrench = Melodyne-style registration mode in the piano roll itself.
    void toggleRegistrationView();
    void enterRegistrationView(const juce::File& source, const juce::File& manifest,
        const juce::String& pronunciationId, const juce::String& audioVariantId,juce::Range<double> range={});
    void requestRegistrationExit(bool allowCancel,std::function<void()> afterExit={});
    void refreshUntouchedRegistration(const juce::File& source);
    void stopRegistrationAudition();
    void auditionRegistration();
    std::shared_ptr<std::atomic_bool> registrationAuditionCancel;
    void finishRegistrationExit();
    // The wrench as a live view of one placement's notes (MainRegistrationView.inc).
    bool showPlacementInRegistration(const std::vector<ClipData>& clips,juce::String& error,bool withUnpitched=true);
    void updateRegistrationParents(const std::vector<ClipData>& clips);
    // All clips holding pieces cut from the same take as `clipId`.
    std::vector<ClipData> registrationPieces(const ProjectData& data,const juce::String& clipId) const;
    static bool rawRegistrationClip(const TrackData& track,const ClipData& clip);
    std::vector<juce::String> registrationClipIds;
    void commitRegistrationEdit();
    void refreshRegistrationFromProject();
    void syncRegistrationSelectionToNotes();
    void selectRegistrationNotes(const std::vector<juce::String>& noteIds);
    bool registrationLive=false;
    std::uint64_t registrationSeenRevision=0;
    ProjectModel::WrenchPlacement registrationBinding;
    std::vector<SampleRegionSetting> registrationLibraryRows;
    bool saveRegistration(juce::String& error);
    void openRegistrationInClassicView();
    void reloadRegistrationAfterPublication(const juce::File& changed);
    std::shared_ptr<juce::String> registrationAudioScope;
    juce::File registrationManifest;
    juce::String registrationPlacement,registrationSourceSHA;
    std::uint64_t registrationDocument=0;
    bool registrationExitPrompt = false;
    void openMaterialEditor(const juce::File& source, const juce::File& manifest, bool quick,
                            const juce::String& pronunciationId = {}, const juce::String& audioVariantId = {},juce::Range<double> range={});
    bool preflightMaterialPublication(const juce::File&, const std::vector<SampleRegionSetting>&, juce::String&, const juce::String& audioVariantScope = {});
    void materialPublicationCompleted(const juce::File&, const std::vector<SampleRegionSetting>&, const juce::String& audioVariantScope = {});
    void importMaterialPronunciations(const juce::File& file, const juce::File& manifest,
        const juce::StringArray& regionIds, double startSeconds, const juce::String& trackId,
        const juce::String& chosenAlias = {}, const juce::String& audioVariantId = {},
        bool allowUnannotatedAudio = false);
    struct NativeAnalysisTask;
    void linkCopiedAnalysis(const std::map<juce::String,juce::String>&);
    void deliverCopiedAnalysis(const std::shared_ptr<NativeAnalysisTask>&,size_t,
        std::shared_ptr<const std::vector<NoteData>>,std::function<void(bool,bool)>,bool applied=false);
    struct RegisteredAnalysisBatch;
    std::shared_ptr<RegisteredAnalysisBatch> makeRegisteredAnalysisBatch() const;
    void scheduleAnalysis(const juce::File& file, const juce::String& clipId,
        std::optional<ProjectModel::MaterialSourceBindingTicket> sourceTicket = std::nullopt, bool explicitRetry = false,
        std::shared_ptr<RegisteredAnalysisBatch> registeredBatch = {}, bool resumeSegmentation = false);
    bool originalSourceAnalysisPending(const juce::String& parentClipId, const juce::File& source) const;
    void scheduleNativeTrimSourceAnalysis(const ProjectData& data);
    void importMidi();
    void exportMidi();
    void exportUst();
    // A UTAU project file, which arrives as a plain UTAU track.
    void importUst();
    void loadUstFile(const juce::File& file);
    void importUstFileAsync(const juce::File& file, ProjectModel::UstImportMode mode, int encoding, TrackType type);
    void finishUstImport(bool replacing, const juce::String& importedTrack, const juce::StringArray& warnings,
                         const juce::String& firstLane = {}, const juce::String& promptLane = {});
    void focusImportedLane(const juce::String& firstLane, const juce::String& promptLane);
    void importUstFile(const juce::File& file, ProjectModel::UstImportMode mode, int encoding = 0,
                       TrackType destinationType = TrackType::hachi);
    static bool layerImportedScore(ProjectModel& staged, const std::vector<juce::String>& previousIds,
                                   juce::String& firstLane, juce::String& promptLane, juce::String& error);
    // True when an imported lane carries lyric text worth offering the material
    // selector for. A pure MIDI import with no lyrics has nothing to pronounce.
    [[nodiscard]] static bool trackHasImportableScore(const TrackData& track);
    void importMelodyne();
    void showSettings(int page = 0);
    void applyPreferences();
    void refreshMissingResampler();
    double nextOutputCheckMs=0;
    void applyUiScale();
    void loadSampleSettings();
    void refreshSampleEditors();
    void commitSampleEditors();
    void saveSampleSettings();
    void importOto();
    void exportOto();
    // HACHI_UI_SINGLE_OTO_ENTRY=0 restores the sampling panel's own
    // 导出 oto file chooser.  On (the default) the panel only opens the material
    // manager on this member, so there is one authority for the write.
    [[nodiscard]] static bool uiSingleOtoEntryEnabled();
    bool revealOtoMemberInAssetManager(const juce::File& member);
    // HACHI_UI_REANALYSE_SOURCE_PITCH=0 hides the Track menu entry and makes
    // the dispatch inert; the capability itself (AnalysisService) is untouched.
    [[nodiscard]] static bool uiReanalyseSourcePitchEnabled();
    // Measure the selected track's source F0 again with the same authority MCP
    // and the Melodyne import use, then publish it as one undo step.  Overwrites
    // measured pitch data, so it always asks first.
    void reanalyseSelectedTrackSourcePitch();
    void pitchDetectorChanged();
    void showAssetManager();
    void setAssetManagerVisible(bool visible);
    // Single lazy creation point for the docked material manager. Registration
    // and browsing share this one authority; showing it is a separate act.
    void ensureAssetManager();
    void showClipGainDialog();
    void showTrackMixDialog(const juce::String& id,bool pan);
    void showRenameTrackDialog();
    void showHamood();
    void showTransposeNotesDialog();
    void showSetNotesPitchDialog();
    void copySelectedNotes(bool cut);
    // Nothing said: back at the moment it was copied from.  A time given:
    // there instead.
    void pasteCopiedNotes(std::optional<double> atSeconds = {});
    // Which clip a paste at this moment lands in, on the track in front.
    [[nodiscard]] juce::String pasteTargetTrack() const;
    [[nodiscard]] juce::String pasteTargetClipUnused(const juce::String& trackId,
                                               double atSeconds) const;
    void pasteCopiedNotesInto(const juce::String& clipId, double atSeconds,
                              const std::vector<juce::String>& replacing);
    void copySelectedClip();
    void pasteCopiedClip();
    void duplicateSelectedClip();
    void confirmDestructive(const juce::String& title, std::function<void()> action,
                            const juce::String& body = {},
                            const juce::String& confirmLabel = {});
    // HACHI_UI_DESTRUCTIVE_DETAIL=0 makes every destructive confirmation fall
    // back to the single generic sentence and the generic Delete button, which
    // is what deleting a track and deleting a clip shared before.
    [[nodiscard]] static bool uiDestructiveDetailEnabled();
    void loadMelodyneFile(const juce::File& file);
    void presentMelodyneComposeSelection(backend::MelodyneImportResult imported);
    void optimiseImportedVirtualConnections(ProjectData& imported,const std::vector<NativeSplitTransitionEvidence>& sourceJoins,
                                             const MelodyneImportOptimizationOptions* selectedOptions = nullptr);
    struct JapaneseAutoAnnotationState;
    std::shared_ptr<JapaneseAutoAnnotationState> japaneseAutoAnnotationState;
    ModelessWindows japaneseAutoAnnotationWindows;
    void showJapaneseAutoAnnotation(const juce::File& root, const juce::File& currentAudio = {}, NativeMaterialWaveformEditor* origin = nullptr);
    void cancelJapaneseAutoAnnotation();
    void registerJapaneseMaterialLanguage(const juce::File&,const juce::File&,const juce::String&);
    std::shared_ptr<std::atomic_bool> materialLanguageCancel;
    std::unique_ptr<juce::AlertWindow> materialLanguageDialog;
    std::function<void(std::function<void()>)> ownedAnnotationExecutor();
    void drainAnnotationWorker();
    bool startSourcePreview(juce::Component* owner,const juce::File&,double start,double end);
    void stopSourcePreview(juce::Component* owner = nullptr);
    bool sourcePreviewActive = false, sourcePreviewOfflineForTest = false;
    juce::Component::SafePointer<juce::Component> sourcePreviewOwner;
    double sourcePreviewPreviousPosition = 0;
    juce::File sourcePreviewPreviousAudition;

    bool setAnnotationPublicationGate(const juce::String& owner, bool acquiring);
    bool annotationPublicationGateHeldBy(const juce::String& owner) const;
    struct CommunityDatasetImportState;
    std::shared_ptr<CommunityDatasetImportState> communityDatasetImportState;
    ModelessWindows communityDatasetImportWindows;
    void showCommunityDatasetImport(const juce::File& initialRoot = {});
    void cancelCommunityDatasetImport();
    bool communityDatasetImportBlocksProjectEdits() const;
    struct ProjectRegistrationOperation;
    std::shared_ptr<ProjectRegistrationOperation> projectRegistrationOperation;
    // Registering, not merely offering to: the strip shown after opening a
    // project with unregistered recordings waits for the user and blocks nothing.
    bool projectRegistrationBusy() const;
    // Optional diagnostic host override; normal runs read only the dedicated
    // Japanese model-root preference and never borrow algorithm.hifiganPath.
    std::function<juce::File()> projectRegistrationJapaneseModelRootForTest;
    std::unique_ptr<juce::FileChooser> projectRegistrationChooser;
    std::vector<juce::File> projectRegistrationRetryRoots;
    juce::String projectRegistrationTrace;
    // Diagnostic host seams drive the SAME folder-result/prefs handlers; never
    // bypass the confirmation, planner, owned lease or model commit.
    std::function<void(std::function<void(const juce::File&)>)> projectRegistrationFolderPickerForTest;
    std::function<bool(const juce::File&,juce::String&)> projectRegistrationRootWriterForTest;
    void cancelProjectMaterialRegistration();
    void offerMaterialFolderForImport(const ProjectData& imported, bool explicitRequest = false);
    // 198 single material-change fan-out. Every successful annotation write
    // reports here; it refreshes manager nodes, open editors, project bindings
    // (via the existing applySourceSettingsWithReport) and the roll.
    void materialSourcesChanged(const juce::StringArray& sourcesOrRoots, bool rebindProject);
    void revealNoteMaterial(const juce::String& noteId);
    void highlightMaterialUses(const juce::File& audio, const juce::String& audioId, const juce::StringArray& regionIds);
    void checkExternalManifestChanges(bool rebindProject = true);
    std::map<juce::String, juce::Time> manifestStamps;
    bool windowWasActive = true;
    void confirmProjectMaterialRegistration(const std::shared_ptr<ProjectRegistrationOperation>&);
    void chooseProjectMaterialRegistrationDestination(const std::shared_ptr<ProjectRegistrationOperation>&);
    void stageProjectMaterialRegistration(const std::shared_ptr<ProjectRegistrationOperation>&, const juce::File&);
    void publishProjectMaterialRegistration(const std::shared_ptr<ProjectRegistrationOperation>&);
    bool registerRetainedMaterialRoot(const juce::File&, juce::String& error);
    void retryProjectMaterialRootRegistration();
    void focusClip(const juce::String& clipId,const ProjectData* current=nullptr);
    void focusNote(const juce::String& noteId);
    void updateUtauRenderSelection();
    void setSourceEditMode(bool enabled);
    void showError(const juce::String& message);

    HachiLookAndFeel lookAndFeel;
    I18n strings;
    ProjectModel project;
    AudioEngine audio;
    juce::TooltipWindow tooltipWindow;

    juce::MenuBarComponent menuBar;
    juce::Label bpmCaption;
    juce::Label bpmEditor;
    juce::Label beatsCaption;
    juce::Label beatsEditor;
    juce::Label denominatorLabel;
    juce::Label gridCaption;
    juce::ComboBox gridSelector;
    juce::Label stretchCaption;
    juce::ComboBox stretchSelector;
    juce::Label scaleCaption;
    juce::ComboBox scaleSelector;
    juce::TextButton collapseTracksButton;
    juce::TextButton playButton;
    juce::TextButton followButton;
    juce::TextButton stopButton;
    juce::TextButton noteEditButton;
    juce::TextButton wrenchButton;
    juce::TextButton drawNoteButton;
    ToolButton drawButton;
    juce::TextButton lineButton;
    ToolButton pointButton;
    juce::TextButton trimButton;
    juce::TextButton timeHandleButton;
    juce::TextButton connectButton;
    juce::TextButton pitchParamButton;
    juce::TextButton driftParamButton;
    juce::TextButton attackParamButton;
    juce::TextButton breathParamButton;
    juce::TextButton tensionParamButton;
    juce::TextButton formantParamButton;
    ToolButton volumeParamButton;
    // Per-frame flags for the selected notes, and the lane that draws the
    // curve.  The lane is only reachable once the notes are switched over:
    // with flags held as a single number there is no curve to show.
    ToolButton flagCurveButton, flagEnvelopeButton;
    // Melodyne separation tools live in the same tool row as the other edit
    // tools instead of being reachable only by F6 or the Edit menu.
    ToolButton separationButton, separationTypeButton;
    juce::TextButton advancedEnvelopeButton;
    void showAdvancedEnvelopeMenu();
    DropdownButton phonemizerButton;
    juce::ToggleButton pianoPreviewButton;
    juce::ToggleButton nativeAudioOverlapButton;
    juce::ToggleButton nsfPitchTransitionsButton;
    juce::ToggleButton nsfNoiseProtectionButton;
    juce::ToggleButton nsfHnsepButton;
    juce::TextButton nativeVibratoButton;
    juce::TextButton wcsToneButton;
    ViewOptions viewOptions;
    void appendEditorViewItems(juce::PopupMenu& menu);
    void refreshPitchScopeTitle();
    void applyEditorViewChoice(int chosen);
    void applyViewOptions();
    juce::ComboBox envelopePresetMenu;
    juce::ToggleButton robustPitchCurveButton;
    juce::ComboBox pitchAlgorithm;
    juce::ComboBox stretchAlgorithm;
    // Only the neural decoder can render a phrase in one pass, so this picker
    // is shown only when that decoder is the one selected.
    juce::ComboBox renderOrder;
    juce::Label pitchLabel;
    juce::Label stretchLabel;
    juce::Label renderOrderLabel;
    juce::Label statusLabel;
    juce::Label selectionSummaryLabel;
    // Live only while an export is queued behind audio preparation: the wait is
    // user-visible and must be user-cancellable, otherwise "queued" would just
    // be a longer way of hanging.
    juce::TextButton cancelExportButton;
    // Live while the whole song is pre-rendering. It is the only control that
    // can stop that pass, and it is hidden while an export owns the status bar
    // (the export has its own cancel, which also stops this pass).
    juce::TextButton cancelRenderButton;
    void refreshSelectionSummary();
    std::vector<juce::String> selectionSummaryIds;
    std::uint64_t selectionSummaryRevision=std::numeric_limits<std::uint64_t>::max();
    juce::Label sourceEditHint;
    juce::ComboBox sampleRegionSelector;
    juce::TextEditor sampleAliasEditor;
    juce::TextEditor sampleStartEditor;
    juce::TextEditor sampleEndEditor;
    juce::TextEditor sampleAlignmentEditor;
    juce::TextEditor sampleFixedEditor;
    juce::Label sampleAliasLabel, sampleStartLabel, sampleEndLabel,
                sampleAlignmentLabel, sampleFixedLabel;
    juce::TextButton sampleSaveButton, otoImportButton, otoExportButton;
    juce::Label noteAliasLabel, noteConsonantVelocityLabel, noteFlagsLabel;
    VoicebankHeading utauVoicebankHeading;
    juce::TextButton spliceButton, utauVoicebankButton;
    ToolButton autoCrossfadeButton;
    bool autoCrossfadeCurve = false;
    juce::TextEditor noteAliasEditor, noteConsonantVelocityEditor, noteFlagsEditor;
    // Continuous handle for the same value as noteConsonantVelocityEditor; the
    // numeric field remains for exact entry and keyboard access.
    juce::Slider noteConsonantVelocitySlider;
    bool updatingVelocitySlider = false, velocitySliderDragging = false;
    bool noteConsonantVelocityMixed = false;
    bool noteConsonantVelocityDirty = false;
    bool noteFlagsMixed = false;
    bool noteFlagsDirty = false;
    juce::Label parameterTitle;
    juce::Label trackEditingHeading, diffSingerContextLabel;
    juce::TextButton diffSingerModelButton, diffSingerTimingButton, diffSingerPronunciationButton,
                     diffSingerPitchButton, diffSingerParametersButton, diffSingerSettingsButton;
    juce::Label smoothCaption;
    juce::Slider smoothSlider;
    // Dedicated drift control, always visible next to modulation. Switching the
    // mode button made drift look absent, so the three user-facing parameters
    // (modulation, drift, consonant velocity) each own a permanent slider.
    juce::Label driftCaption;
    juce::Slider driftSlider;
    juce::Slider zoomSlider;
    juce::Slider vZoomSlider;
    bool showWaveforms = true;
    double progress = 0.0;
    juce::ProgressBar progressBar;
    bool importInProgress = false;
    bool closingUI = false;
    // An export waits for every note in the song to render before it writes,
    // and the wait is done by the timer rather than by blocking the message
    // thread: a whole song of UTAU notes can take minutes.
    std::vector<ExportTarget> pendingExport;
    juce::Range<double> pendingExportRange;
    WavExportOptions pendingExportOptions;
    bool exportWaitingForRender = false;
    bool showingRenderProgress = false;
    // The 30 Hz status tick rewrites statusLabel from project state, so a
    // finished background job's own sentence would be erased before it could be
    // read.  A hold keeps that sentence up for a moment; zero is no hold, which
    // is exactly the old behaviour.
    double statusHoldUntilMs = 0.0;
    juce::String statusHoldText;
    void holdStatusText(const juce::String& text, double milliseconds);
    // renderCapabilityWarnings needs the whole ProjectData, and the 30 Hz status
    // timer asked for it every tick just to build one string. It depends only on
    // project content and the default UTAU output engine, so those two are the
    // cache key. Bumped in applyPreferences so a settings change cannot leave a
    // stale warning on screen.
    int capabilityWarningsRevision = -1;
    int capabilityWarningsEngine = -1;
    juce::String capabilityWarningsCache;
    bool playWhenRenderReady = false;
    bool editingMixOfflineForTest = false;
    float editingMixPosition = .5f; // local monitoring only; never saved in a song
    juce::Component::SafePointer<juce::CallOutBox> editingMixFaderPopup;
    juce::Component::SafePointer<juce::Slider> editingMixFader;
    juce::String pendingEditingMixTrack;
    std::uint64_t pendingEditingMixDocument=0, pendingEditingMixRevision=0;
    int activeUtauSelectionCount = 0;
    int pendingNativeAnalyses = 0;
    std::uint64_t nativeAnalysisSerial = 0;
    bool materialOperationsProfiling=false;
    double materialProfileSyncMaxMs=0,materialProfileSyncTotalMs=0;
    int materialProfileSyncCalls=0;
    std::shared_ptr<std::atomic<bool>> nativeImportCancel=std::make_shared<std::atomic<bool>>(false);
    std::map<juce::String, std::shared_ptr<NativeAnalysisTask>> nativeAnalysisTasks;
    std::map<juce::String, int> nativeAnalysisFailures;
    std::set<juce::String> nativeAnalysisRetryScheduled;
    double nativeAnalysisProgress = 0.0;
    juce::String nativeAnalysisName;
    juce::String lastNativeAnalysisBackend; // actual completed service, including cache-warming stale jobs
    juce::String lastNativeAnalysisTrace; // resolved backend/model paths + actual worker warnings/errors

    TrackListComponent trackList;
    TimelineComponent timeline;
    PianoRollComponent pianoRoll;
    std::unique_ptr<SpliceEditor> spliceEditor;
    juce::TextButton tuneViewButton,spliceViewButton;
    std::array<EditorToolBank,6> toolBanks;
    EditorToolPalette toolPalette;
    void configureNativeTools();
    void reflectNativeTools();
    int expressionSlot=0;
    bool spliceView=false;
    void setSpliceView(bool);
    void syncSpliceToolbar();
    std::map<juce::Component*,bool> tuningToolbarEnabled;
    EditorViewport trackViewport;
    EditorViewport timelineViewport;
    EditorViewport pianoViewport;
    ParameterLaneTabs laneTabs;
    juce::Component panelSplitter;
    // The material manager, docked on the right of the main window so it can be
    // operated while editing.  Hidden until its menu item is chosen; its width
    // is drag-resizable via the edge on its left and remembered.
    std::unique_ptr<AssetManagerComponent> assetManager;
    std::unique_ptr<juce::ResizableEdgeComponent> assetManagerResizer;
    // Records the width the drag handle settles on and re-lays the window, so
    // the panel keeps whatever width the user drags it to.
    struct AssetManagerConstrainer final : juce::ComponentBoundsConstrainer
    {
        std::function<void(int)> onWidth;
        void checkBounds(juce::Rectangle<int>& bounds,
                         const juce::Rectangle<int>& previous,
                         const juce::Rectangle<int>& limits,
                         bool isStretchingTop, bool isStretchingLeft,
                         bool isStretchingBottom, bool isStretchingRight) override
        {
            juce::ComponentBoundsConstrainer::checkBounds(bounds, previous, limits,
                isStretchingTop, isStretchingLeft, isStretchingBottom, isStretchingRight);
            if (onWidth) onWidth(bounds.getWidth());
        }
    };
    AssetManagerConstrainer assetManagerConstrainer;
    juce::TextButton aiChatButton;
    AssetManagerConstrainer aiChatConstrainer;
    std::unique_ptr<AiChatPanel> aiChat;
    std::unique_ptr<LocalAiPanel> aiDock;
    std::unique_ptr<juce::ResizableEdgeComponent> aiChatResizer;
    std::shared_ptr<AiChatSession> aiSession;
    int aiChatWidth=410;
    void toggleAiChat();
    void resetAiConversation();
    bool assetManagerVisible = false;
    int assetManagerWidth = 320;
    std::unique_ptr<juce::FileChooser> chooser;
    std::unique_ptr<juce::PropertiesFile> preferences;
    int lastTimelineX = 0;
    int lastPianoX = 0;
    // Arrangement folded away, leaving the whole window to the tuning editor.
    bool tracksCollapsed = false;
    // What this run of playback covers, when it was started for a selection.
    std::optional<juce::Range<double>> playbackRun;
    int lastTimelineY = 0;
    int lastTrackY = 0;
    bool syncingScroll = false;
    bool pianoInitialScrollSet = false;
    void rememberTrackEditorView();
    void restoreTrackEditorView(const juce::String&);
    void applyPendingTrackEditorView();
    void restoreTrackSelection(const juce::String&);
    std::uint64_t editorViewDocument=0;
    juce::String editorViewTrackId;
    std::optional<TrackEditorView> pendingTrackEditorView;
    bool restoringTrackEditorView=false;
    std::map<juce::String,std::vector<juce::String>> trackSelections;
    bool sourceEditActive = false;
    juce::File sampleSettingsFile;
    std::vector<SampleRegionSetting> sampleSettingsRows;
    int activeSampleSetting = 0;
    juce::String selectedClipId;
    juce::String selectedTrackId;
    juce::String selectedNoteId;
    std::unordered_set<std::string> accumulatedUtauNoteIds;
    juce::String copiedClipId;
    std::vector<juce::String> copiedBlock;
    std::uint64_t copiedBlockDocument=0;
    bool placeClipBlock(const std::vector<juce::String>&,double,const juce::String&);
    std::vector<NoteData> copiedNotes;
    std::vector<ClipData> copiedNativeClips;
    std::vector<NativeConnection> copiedNativeConnections;
    std::vector<NativeVirtualGroup> copiedNativeGroups;
    std::vector<NativeLogicalTransition> copiedNativeTransitions;
    // Where the copied block sat on the timeline.  Pasting without saying
    // where puts it back at the same moment, on whichever track is in front.
    double copiedOriginSeconds = 0.0;
    // The track it was copied from.  Pasting back onto that same track means
    // something different from carrying it across to another one.
    juce::String copiedTrackId;
    std::unique_ptr<ProjectRecovery> projectRecovery;
    juce::String lastRecoveryError;
    juce::File currentProjectFile;
    juce::StringArray recentProjectPaths;
    std::uint64_t savedProjectRevision = 0;
    enum class ParameterMode { pitchSmooth, pitchDrift, attackSpeed, breath, tension, formant, volume };
    ParameterMode parameterMode = ParameterMode::pitchSmooth;
    bool updatingSmoothSlider = false;
    bool updatingRobustPitchCurve = false;
    bool smoothSliderDragging = false;
    bool modulationSelectionMixed = false;
    void labelTextChanged(juce::Label*) override;
    bool smoothGestureChanged = false;
    std::vector<juce::String> smoothGestureNoteIds;
    std::uint64_t smoothGestureRevision = 0;
    ParameterMode smoothGestureMode = ParameterMode::pitchSmooth;
    // Independent gesture state for the permanent drift slider, so a modulation
    // drag and a drift drag can never share a stale revision or id list.
    bool updatingDriftSlider = false;
    bool driftSliderDragging = false;
    bool driftGestureChanged = false;
    bool driftSelectionMixed = false;
    std::vector<juce::String> driftGestureNoteIds;
    std::uint64_t driftGestureRevision = 0;
    void commitDriftSlider(bool gestureEnd);
    bool focusingNote = false;
    juce::String focusingNoteId;
    bool focusingClip = false;
    juce::String focusingClipId;
    // Both UTAU selector items -- plain (7) and four-region (8) -- must light
    // up every UTAU affordance.  Testing the id against 7 alone silently
    // hides the voicebank bar, its settings button, the point tool and the
    // amplitude envelope from the four-region mode.
    bool isUtauAlgorithmSelected() const;
    void loadDiffSingerVoicebank(const juce::String& trackId, const juce::File& directory);
    void generateDiffSingerParameters(bool wholeTrack = false, const juce::String& noteId = {});
    void showDiffSingerParameterLane();
    void generateDiffSingerPitch(bool wholeTrack = false, const juce::String& noteId = {});
    void showDiffSingerPronunciationEditor(const juce::String& noteId = {});
    bool japanesePronunciationAvailable() const;
    void showJapanesePronunciation(bool systemReading);
    // Melodyne-style reference/tuned pairing and partial-cut alignment. Both are
    // explicit menu actions over the existing Model transactions; neither copies
    // audio, invents a cut, nor changes either track's stored performance.
    void pairReferenceTrackForTuning();
    void alignSelectedNotesToPlayhead();
    void showDiffSingerPhonemeEditor(const juce::String& trackId = {}, const juce::String& noteId = {});
    void showDiffSingerSettings(const TrackData& track);
    bool refreshDiffSingerFlagContext();
    std::map<juce::String, juce::var> diffSingerCapabilities;
    juce::String diffSingerParameterLanePendingBank;
    std::set<juce::String> diffSingerCapabilityPending;
    std::shared_ptr<std::atomic<bool>> diffSingerCapabilityCancel = std::make_shared<std::atomic<bool>>(false);
    bool diffSingerBusy = false;
    double diffSingerStatusUntil = 0.0;
    std::shared_ptr<std::atomic<bool>> diffSingerCancel = std::make_shared<std::atomic<bool>>(false);
    // Kept in step with envelopeLane, which is what opens and closes it.
    bool utauAmplitudeEnvelopeActive = false;
    EnvelopeLane envelopeLane = EnvelopeLane::none;
    bool draggingPanelSplitter = false;
    int panelSplitterDragScreenY = 0;
    float panelSplitterDragRatio = 0.60f;
    float panelSplitRatio = 0.60f;
    // 198: the arrangement height follows its track count until the user
    // drags the splitter; that explicit ratio is then remembered.
    bool panelSplitManual = false;
    int displayedTrackCount = 1;
    juce::Label positionLabel;
    ProjectData tempoView; // tempo/metre only; never tracks
    void updatePositionLabel();
    void refreshWindowTitle();
    juce::String shownWindowTitle;
    // One-row edit bar: actions that do not fit are reachable from "More".
    juce::TextButton moreActionsButton, trackSettingsButton;
    std::vector<juce::Component*> overflowComponents;
    std::vector<juce::Component*> hiddenEditBarComponents; // optional labels dropped from the single row
    std::vector<juce::Component*> placedEditBarComponents;
    int editBarRows = 1;
    void showMoreActionsMenu();
    juce::TextButton zoomOutHButton, zoomInHButton, zoomOutVButton, zoomInVButton, zoomFitButton;
    // Right dock shared with the material manager.
    juce::Component trackSettingsPanel;
    juce::Label trackSettingsHeading;
    // The two per-track switches the header draws as "A" and "N".  They lived
    // only there, in a single letter explained by a tooltip; these are the same
    // two operations with the label the letter never had.  The header squares
    // stay as shortcuts.
    juce::ToggleButton trackSmoothOverlapsToggle, trackMatchLevelToggle;
    juce::TextButton dockAssetsTab, dockTrackTab;
    bool trackSettingsVisible = false;
    bool dockShowsTrack = false;
    void layoutTrackSettingsPanel();
    // Non-modal offer replacing the automatic registration dialog on open.
    juce::Component registrationInfoBar;
    juce::Label registrationInfoText;
    juce::TextButton registrationInfoRegister, registrationInfoLater, registrationInfoNever;
};
}
