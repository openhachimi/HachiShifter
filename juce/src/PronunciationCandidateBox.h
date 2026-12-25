#pragma once
#include "I18n.h"
#include "CandidateWaveformCache.h"
#include "PronunciationTiming.h"
#include "ProjectModel.h"
#include <map>
#include <set>
#include <juce_gui_basics/juce_gui_basics.h>
#include <functional>
#include <vector>
#include <optional>

namespace hachi
{
struct MaterialPronunciationCandidate
{
    juce::File audio, manifest;
    juce::String audioId, regionId, alias;
    double startSeconds = 0, endSeconds = 0;
    PronunciationKind pronunciationKind = PronunciationKind::normal;
    juce::StringArray regionIds, aliases; // ordered exact chain, empty for legacy single-row choices
    int recommendationOrder = 0x7fffffff; // supplied by the shared native rank, never scored by this widget
    std::optional<double> sourceElasticSeconds,targetElasticSeconds; // clock-derived display facts, not a timing implementation
    // Annotated tone of this row, in semitones from the recording's own centre
    // (oto/OTTO facts only). Absent when the row carries no pitch annotation;
    // never a measured F0 estimate and never something this widget computes.
    std::optional<double> annotatedPitchSemitones;
    double alignmentSeconds=0;
    static juce::String pitchKey(const MaterialPronunciationCandidate& c)
    {return c.manifest.getFullPathName()+"\n"+c.audio.getFullPathName();}
};

// A source-disambiguating native-material picker. Owns no audio device and
// never silently accepts a matching alias, even when only one result remains.
class PronunciationCandidateBox final : public juce::Component,
                                        private juce::ListBoxModel,
                                        private juce::KeyListener,
                                        private juce::Timer
{
public:
    using Candidate = MaterialPronunciationCandidate;
    // Direct fixed chrome: query/list/help/empty, 5 action/page buttons,
    // page label, lookup-mode label, retry and browse. Physical source-focus
    // buttons are separately counted; candidate rows never add direct children.
    static constexpr int fixedControlCount = 14;
    PronunciationCandidateBox(I18n&, std::vector<Candidate>,
        std::function<void(const Candidate&)> onChosen, std::function<void()> onCancelled,
        juce::String initialQuery = {}, bool targetScoped = false);
    ~PronunciationCandidateBox() override;
    void setQuery(juce::String);
    void setCandidates(std::vector<Candidate> sources) { candidates=std::move(sources);filter(); }
    void setLookupStatus(const juce::String&);
    void setLookupMode(const juce::String& text) { lookupMode.setText(text,juce::dontSendNotification); }
    void setLookupActions(bool retry,bool browse);
    void setLookupBusy(bool value) { if(lookupBusy!=value){lookupBusy=value;filter();} }
    std::function<void()> onPollLookup,onRetry,onBrowseAll;
    void diagnosticRetry() { if(onRetry)onRetry(); }
    void diagnosticBrowseAll() { if(onBrowseAll)onBrowseAll(); }
    juce::String diagnosticLookupStatus() const { return empty.getText(); }
    void setSequenceContext(const juce::StringArray& remaining);
    std::optional<Candidate> diagnosticCandidate(int visibleRow) const;
    bool keyPressed(const juce::KeyPress&) override;
    void paint(juce::Graphics&) override;
    void resized() override;
    std::function<void(const Candidate&)> onPreview;
    std::function<void(const Candidate&)> onContextPreview;
    std::function<void(const Candidate&)> onRequestSourcePitch;
    void setSourcePitch(const Candidate& c,std::shared_ptr<const std::vector<NativeSourcePitchPoint>> points)
    {sourcePitch[Candidate::pitchKey(c)]=std::move(points);list.repaint();}
    std::shared_ptr<const std::vector<NativeSourcePitchPoint>> diagnosticSourcePitch(const Candidate& c) const
    {const auto at=sourcePitch.find(Candidate::pitchKey(c));return at==sourcePitch.end()?nullptr:at->second;}
    // Optional host-owned pronunciation requery. setQuery remains filter-only;
    // only actual editor changes debounce a new authoritative lookup.
    std::function<void(const juce::String&)> onQueryChanged,onInputEdited;
    bool hasPendingTextChange() const { return queryDueMs>0; }
    void setSourceFocusChoices(const std::vector<std::pair<juce::String,juce::String>>&,
        std::function<void(const juce::String&)>);
    std::size_t diagnosticSourceFocusCount() const { return sourceFocus.size(); }
    void diagnosticFocusSource(std::size_t i) { if(i<sourceFocus.size())sourceFocus[i]->triggerClick(); }
    juce::TextEditor& queryEditor() { return query; }
    juce::TextEditor& diagnosticQueryEditor() { return query; }
    static constexpr std::size_t pageSize = 128;
    // A note-shaped row needs room for a block, its label and its waveform.
    static constexpr int rowHeight = 46;
    int diagnosticCandidateCount() const { return static_cast<int>(visible.size()); }
    // Waveform seam: recordings opened by painting, and whether the cap held.
    [[nodiscard]] int diagnosticOpenedRecordings() const { return waveforms.openedRecordings(); }
    [[nodiscard]] int diagnosticOpenRecordings() const { return waveforms.currentlyOpenRecordings(); }
    // What one row actually says now: duration in seconds, and the row's note
    // block in list coordinates (empty when the row is not a pitched block).
    [[nodiscard]] juce::String diagnosticRowText(int visibleRow) const;
    [[nodiscard]] juce::Rectangle<int> diagnosticRowBlock(int visibleRow) const;
    // Paints one row into `target` without a peer, so a regression can compare
    // the drawn block against the row's own reported geometry.
    void diagnosticPaintRow(int visibleRow, juce::Graphics&, int width, int height, bool selected) const;
    std::size_t diagnosticTotalCandidateCount() const { return matchingCount; }
    std::size_t diagnosticStoredCandidateCount() const { return candidates.size(); }
    std::size_t diagnosticPage() const { return page; }
    void diagnosticNextPage() { changePage(1); }
    juce::String diagnosticSelectedId() const;
    void diagnosticCommit() { choose(list.getSelectedRow()); }
    void diagnosticSelect(int row) { list.selectRow(row); }
    // Pure row geometry and text, shared with the paint and the regression.
    static juce::Rectangle<int> noteBlockFor(const Candidate&, juce::Rectangle<int> row);
    static juce::String durationText(double seconds);
private:
    int getNumRows() override;
    void paintListBoxItem(int, juce::Graphics&, int, int, bool) override;
    void listBoxItemDoubleClicked(int, const juce::MouseEvent&) override;
    juce::String getTooltipForRow(int) override;
    bool keyPressed(const juce::KeyPress&, juce::Component*) override;
    void timerCallback() override;
    std::vector<std::unique_ptr<juce::TextButton>> sourceFocus;
    void filter(bool resetPage = true);
    void changePage(int);
    void choose(int);
    void cancel();
    void preview(bool context=false);
    juce::String tr(const char* zh, const char* en) const;
    juce::String candidateLabel(const Candidate&) const;
    mutable CandidateWaveformCache waveforms;
    mutable std::set<juce::String> requestedPitch;
    std::map<juce::String,std::shared_ptr<const std::vector<NativeSourcePitchPoint>>> sourcePitch;
    I18n& strings;
    std::vector<Candidate> candidates;
    std::vector<std::size_t> visible;
    std::function<void(const Candidate&)> chosen;
    std::function<void()> cancelled;
    juce::TextEditor query;
    juce::ListBox list;
    juce::Label help, empty,lookupMode;
    juce::TextButton chooseButton, previewButton, contextButton, cancelButton, previousPageButton, nextPageButton,retryButton,browseButton;
    double queryDueMs=0;
    juce::Label pageLabel;
    juce::String targetQuery;
    std::size_t page = 0, matchingCount = 0;
    bool scoped = false, finishing = false,lookupBusy=false;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PronunciationCandidateBox)
};
}
