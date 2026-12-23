#include "PronunciationCandidateBox.h"
#include "Theme.h"
#include "NativeMaterialContinuity.h"
#include <algorithm>

namespace hachi
{
juce::String PronunciationCandidateBox::tr(const char* zh, const char* en) const
{
    return I18n::pairText(zh, en, strings.getLanguage());
}

PronunciationCandidateBox::PronunciationCandidateBox(I18n& i18n, std::vector<Candidate> sources,
    std::function<void(const Candidate&)> selected, std::function<void()> dismissed,
    juce::String initialQuery, bool targetScoped)
    : strings(i18n), candidates(std::move(sources)), chosen(std::move(selected)), cancelled(std::move(dismissed)),
      targetQuery(initialQuery.trim()), scoped(targetScoped)
{
    juce::Component::SafePointer<PronunciationCandidateBox> safe(this);
    waveforms.setOnChanged([safe]{if(safe)safe->repaint();});
    setWantsKeyboardFocus(true);
    juce::Component* const fixedControls[]{&query, &list, &help, &empty,
         &chooseButton, &previewButton, &contextButton, &cancelButton, &previousPageButton, &nextPageButton, &pageLabel,&lookupMode,&retryButton,&browseButton};
    static_assert(sizeof(fixedControls)/sizeof(fixedControls[0])==fixedControlCount,"Update the explicit fixed-chrome inventory, not candidate-dependent children");
    for(auto* component:fixedControls)addAndMakeVisible(component);
    retryButton.setButtonText(strings.text("material.lookupRetry"));browseButton.setButtonText(strings.text("material.browseAll"));
    retryButton.onClick=[this]{if(onRetry)onRetry();};browseButton.onClick=[this]{if(onBrowseAll)onBrowseAll();};
    retryButton.setVisible(false);browseButton.setVisible(false);lookupMode.setColour(juce::Label::textColourId,Palette::textMuted);
    query.setTextToShowWhenEmpty(tr("输入发音别名；选择明确的录音来源", "Type an alias; choose its recording source"), Palette::textMuted);
    query.onTextChange = [this] { filter(); if(onQueryChanged){queryDueMs=juce::Time::getMillisecondCounterHiRes()+350.;if(onInputEdited)onInputEdited(query.getText().trim());lookupMode.setText(strings.text("material.searchingInput").replace("{query}",query.getText()),juce::dontSendNotification);pageLabel.setText("…",juce::dontSendNotification);} };
    // TextEditor receives text/IME handling first. Number keys remain ordinary
    // text here; Alt+1..9 selects while typing, or 1..9 when the list has focus.
    query.onReturnKey = [this] { choose(list.getSelectedRow()); };
    query.onEscapeKey = [this] { cancel(); };
    query.addKeyListener(this);
    list.setModel(this); list.setRowHeight(rowHeight); list.setMultipleSelectionEnabled(false);
    list.addKeyListener(this);
    empty.setText(tr("没有匹配的发音。请更改输入或取消。", "No matching pronunciation. Change the query or cancel."), juce::dontSendNotification);
    empty.setJustificationType(juce::Justification::centred);
    empty.setColour(juce::Label::textColourId, Palette::textMuted);
    empty.setInterceptsMouseClicks(false, false);
    help.setText(tr("↑↓ 选择 · Enter 确认 · Esc 取消 · 列表中 1–9 / 输入时 Alt+1–9",
        "↑↓ select · Enter accept · Esc cancel · 1–9 in list / Alt+1–9 while typing"), juce::dontSendNotification);
    help.setColour(juce::Label::textColourId, Palette::textMuted);
    chooseButton.setButtonText(tr("选择", "Choose"));
    previewButton.setButtonText(tr("试听", "Preview"));
    previewButton.setComponentID("material.candidate.preview");
    // Stable identity for the real acceptance control: the automated regression
    // must click THIS button, not reach into a callback.
    chooseButton.setComponentID("material.candidate.choose");
    previewButton.setTooltip(tr("由宿主提供原音试听，不启动音频设备。", "Recording preview is provided by the host; no audio device is opened here."));
    cancelButton.setButtonText(strings.text("dialog.cancel"));
    chooseButton.onClick = [this] { choose(list.getSelectedRow()); };
    previewButton.onClick = [this] { preview(); };
    contextButton.setComponentID("material.candidate.context");contextButton.setButtonText(strings.text("material.contextListen"));
    contextButton.onClick=[this]{preview(true);};contextButton.setVisible(false);
    cancelButton.onClick = [this] { cancel(); };
    previousPageButton.setButtonText(juce::String::fromUTF8("‹"));
    nextPageButton.setButtonText(juce::String::fromUTF8("›"));
    previousPageButton.onClick = [this] { changePage(-1); };
    nextPageButton.onClick = [this] { changePage(1); };
    pageLabel.setJustificationType(juce::Justification::centred);
    pageLabel.setColour(juce::Label::textColourId, Palette::textMuted);
    // Establish the initial query BEFORE the first filter. In particular, never
    // transiently expose a whole library while the host installs a target query.
    query.setText(initialQuery, false);
    filter();
    setSize(560, 420);startTimer(100);
}

PronunciationCandidateBox::~PronunciationCandidateBox()
{
    query.removeKeyListener(this); list.removeKeyListener(this); list.setModel(nullptr);
}

void PronunciationCandidateBox::setLookupStatus(const juce::String& text)
{
    empty.setText(text.isEmpty()?tr("没有匹配的发音。请更改输入或取消。", "No matching pronunciation. Change the query or cancel."):text,juce::dontSendNotification);
}
void PronunciationCandidateBox::setLookupActions(bool retry,bool browse)
{
    if(retryButton.isVisible()==retry&&browseButton.isVisible()==browse)return;
    retryButton.setVisible(retry);browseButton.setVisible(browse);resized();
}
void PronunciationCandidateBox::timerCallback()
{
    juce::Component::SafePointer<PronunciationCandidateBox> safe(this);
    if(onPollLookup)onPollLookup();if(!safe)return;
    if(queryDueMs>0){lookupMode.setText(strings.text("material.searchingInput").replace("{query}",query.getText()),juce::dontSendNotification);pageLabel.setText("…",juce::dontSendNotification);}
    if(queryDueMs>0&&juce::Time::getMillisecondCounterHiRes()>=queryDueMs)
    {
        queryDueMs=0;filter();const auto text=query.getText().trim();const auto callback=onQueryChanged;
        if(!finishing&&callback)callback(text); // callback may destroy this widget
    }
}
void PronunciationCandidateBox::setSourceFocusChoices(
    const std::vector<std::pair<juce::String,juce::String>>& choices,
    std::function<void(const juce::String&)> selected)
{
    sourceFocus.clear();
    for(const auto& [id,label]:choices)
    {
        auto button=std::make_unique<juce::TextButton>(label);
        button->onClick=[selected,id]{if(selected)selected(id);};
        addAndMakeVisible(*button);sourceFocus.push_back(std::move(button));
    }
    resized();
}
void PronunciationCandidateBox::setQuery(juce::String text)
{
    queryDueMs=0;query.setText(text, false);
    filter();
}

void PronunciationCandidateBox::setSequenceContext(const juce::StringArray& remaining)
{if(remaining.size()>1)help.setText(remaining.joinIntoString(" → "),juce::dontSendNotification);}
std::optional<PronunciationCandidateBox::Candidate> PronunciationCandidateBox::diagnosticCandidate(int row) const
{if(!juce::isPositiveAndBelow(row,static_cast<int>(visible.size())))return {};return candidates[visible[std::size_t(row)]];}

void PronunciationCandidateBox::filter(bool resetPage)
{
    if (resetPage) page = 0;
    const auto text = query.getText().trim();
    // For replacement the host supplies ONLY canonical, target-qualified source
    // identities in authoritative recommendation order. Search may narrow that
    // scope, never widen it or reorder it by textual resemblance. The displayed
    // target query includes normalized aliases (- a, a a, kana, etc.).
    const bool entireScope = text.isEmpty() || (scoped && text == targetQuery);
    const auto textRank = [&](const Candidate& candidate)
    {
        if (entireScope) return 0;
        if (!scoped && candidate.alias.equalsIgnoreCase(text)) return 0;
        if (!scoped && candidate.alias.startsWithIgnoreCase(text)) return 1;
        if (candidate.alias.containsIgnoreCase(text)) return scoped ? 0 : 2;
        for (const auto& alias : candidate.aliases) if (alias.containsIgnoreCase(text)) return scoped ? 0 : 2;
        return -1;
    };
    visible.clear(); matchingCount = 0;
    const auto begin = page * pageSize;
    // Only this page's integer indices are materialized. No whole-result sort,
    // joined alias/label cache, or offscreen row Components are constructed.
    // Free insertion retains its legacy exact/prefix/contains preference using
    // three allocation-free passes; target-scoped recommendations use ONE pass.
    for (int bucket = 0; bucket < (scoped || entireScope ? 1 : 3); ++bucket)
        for (std::size_t i = 0; i < candidates.size(); ++i) if (textRank(candidates[i]) == bucket)
        {
            if (matchingCount >= begin && visible.size() < pageSize) visible.push_back(i);
            ++matchingCount;
        }
    if (page && begin >= matchingCount) { page = 0; filter(false); return; }
    previousPageButton.setEnabled(page > 0);
    nextPageButton.setEnabled((page + 1) * pageSize < matchingCount);
    const auto pages = std::max<std::size_t>(1, (matchingCount + pageSize - 1) / pageSize);
    pageLabel.setText(juce::String(juce::int64(page + 1)) + "/" + juce::String(juce::int64(pages))
        + "  (" + juce::String(juce::int64(matchingCount)) + ")", juce::dontSendNotification);
    if(lookupBusy)pageLabel.setText("…",juce::dontSendNotification);
    list.updateContent();
    if (visible.empty()) list.deselectAllRows();
    else { list.selectRow(0); list.scrollToEnsureRowIsOnscreen(0); }
    empty.setVisible(visible.empty());
    chooseButton.setEnabled(!lookupBusy&&!visible.empty()); previewButton.setEnabled(!lookupBusy&&!visible.empty() && static_cast<bool>(onPreview));
    list.repaint();
}

void PronunciationCandidateBox::changePage(int direction)
{
    if (direction < 0 && page) --page;
    else if (direction > 0 && (page + 1) * pageSize < matchingCount) ++page;
    else return;
    filter(false);
}

int PronunciationCandidateBox::getNumRows() { return static_cast<int>(visible.size()); }

juce::String PronunciationCandidateBox::candidateLabel(const Candidate& candidate) const
{
    auto label=(candidate.aliases.isEmpty()?candidate.alias:candidate.aliases.joinIntoString(" → "))
        + juce::String::fromUTF8(" — ") + candidate.audio.getFileName() + " ("
        + candidate.audio.getParentDirectory().getFullPathName() + ")  "
        + durationText(candidate.endSeconds - candidate.startSeconds);
    if(candidate.annotatedPitchSemitones)label+="  "+juce::String(*candidate.annotatedPitchSemitones,2)+" st";
    return label + (candidate.pronunciationKind == PronunciationKind::transition ? " [T]"
        : candidate.pronunciationKind == PronunciationKind::breath ? " [B]" : "");
}

juce::String PronunciationCandidateBox::durationText(double seconds)
{
    // The row states how long the material is, not where it sits in its file:
    // a source offset range says nothing about the sound the user is choosing.
    if (!std::isfinite(seconds) || seconds < 0.0) return {};
    return juce::String(seconds, seconds < 10.0 ? 2 : 1) + " s";
}

juce::Rectangle<int> PronunciationCandidateBox::noteBlockFor(const Candidate& candidate,
                                                            juce::Rectangle<int> row)
{
    // Match the piano-roll note language: noteFill body, noteLight edge and a
    // long readable body for the waveform. Leave a stable text area after the
    // body so the alias and duration are never painted on top of the waveform.
    const auto duration = std::max(0.0, candidate.endSeconds - candidate.startSeconds);
    const auto available = std::max(56, row.getWidth() - 12);
    const auto waveMaximum = std::max(42, static_cast<int>(available * .72f));
    const auto scaled = 150+static_cast<int>(std::lround(duration * 240.0));
    const auto width = juce::jlimit(42, waveMaximum, scaled);
    return { row.getX() + 6, row.getY() + 2, width, row.getHeight() - 4 };
}

void PronunciationCandidateBox::paintListBoxItem(int row, juce::Graphics& g, int width, int height, bool selected)
{
    if (!juce::isPositiveAndBelow(row, static_cast<int>(visible.size()))) return;
    diagnosticPaintRow(row, g, width, height, selected);
}

void PronunciationCandidateBox::diagnosticPaintRow(int row, juce::Graphics& g, int width, int height, bool selected) const
{
    if (!juce::isPositiveAndBelow(row, static_cast<int>(visible.size()))) return;
    const auto& candidate = candidates[visible[static_cast<std::size_t>(row)]];
    if (selected) g.fillAll(Palette::accent.withAlpha(0.23f));
    const auto block = noteBlockFor(candidate, {0, 0, width, height});
    const auto transition = candidate.pronunciationKind == PronunciationKind::transition;
    const auto breath = candidate.pronunciationKind == PronunciationKind::breath;
    // Use the very same native waveform gradient as the piano roll. The old
    // solid teal noteFill body was the wrong branch of the roll's design.
    const auto phase=nativeNotePhaseColour(false,transition,selected);
    g.setColour(phase.withAlpha(.12f));g.fillRoundedRectangle(block.toFloat(),3.f);
    const auto duration=std::max(1.e-9,candidate.endSeconds-candidate.startSeconds);
    const auto preP=transition?0.:juce::jlimit(0.,1.,(candidate.alignmentSeconds-candidate.startSeconds)/duration);
    if(preP>0){g.setColour(nativeNotePhaseColour(true,transition,selected).withAlpha(.60f));g.fillRect(block.toFloat().withWidth(float(preP)*block.getWidth()));}
    const auto waveBounds=block.toFloat().reduced(3.0f,4.0f);
    waveforms.draw(g,candidate.audio,candidate.startSeconds,candidate.endSeconds,waveBounds,phase);
    if(preP>0)
    {
        juce::Graphics::ScopedSaveState onset(g);
        g.reduceClipRegion(block.toFloat().withWidth(float(preP)*block.getWidth()).toNearestInt());
        const auto yellow=nativeNotePhaseColour(true,transition,selected);
        waveforms.draw(g,candidate.audio,candidate.startSeconds,candidate.endSeconds,waveBounds,yellow);
        g.setColour(yellow);g.drawRoundedRectangle(block.toFloat().reduced(.5f),3.f,1.2f);
    }
    const auto key=Candidate::pitchKey(candidate);
    if(onRequestSourcePitch&&requestedPitch.insert(key).second)onRequestSourcePitch(candidate);
    const auto facts=diagnosticSourcePitch(candidate);
    bool hasPitch=false;
    if(facts)
    {
        float low=128,high=-1;
        for(const auto& p:*facts)if(p.sourceSeconds>=candidate.startSeconds&&p.sourceSeconds<=candidate.endSeconds&&p.voiced&&std::isfinite(p.midi))
        {low=std::min(low,p.midi);high=std::max(high,p.midi);}
        if(high>=low)
        {
            hasPitch=true;const auto centre=(low+high)*.5f,range=std::max(2.f,high-low+1.f);
            juce::Path path;bool pen=false;double previous=-1;
            for(const auto& p:*facts)
            {
                if(p.sourceSeconds<candidate.startSeconds||p.sourceSeconds>candidate.endSeconds)continue;
                if(!p.voiced||!std::isfinite(p.midi)){pen=false;continue;}
                const auto x=waveBounds.getX()+float((p.sourceSeconds-candidate.startSeconds)/duration)*waveBounds.getWidth();
                const auto y=waveBounds.getCentreY()-(p.midi-centre)/range*waveBounds.getHeight()*.90f;
                if(!pen||p.sourceSeconds-previous>.030)path.startNewSubPath(x,y);else path.lineTo(x,y);
                pen=true;previous=p.sourceSeconds;
            }
            g.setColour(Palette::accentLight);g.strokePath(path,juce::PathStrokeType(2.f,juce::PathStrokeType::curved));
        }
    }
    g.setColour(phase.withAlpha(.90f));g.drawRoundedRectangle(block.toFloat().reduced(.5f),3.f,selected?1.8f:1.2f);
    // Alias and duration are AFTER the waveform, matching the requested layout.
    const auto display=candidate.aliases.isEmpty()?candidate.alias:candidate.aliases.joinIntoString(" → ");
    auto text=block.getRight()+10;const auto textWidth=std::max(0,width-text-6);if(textWidth<=0)return;
    auto summary=display+"  ·  "+durationText(candidate.endSeconds-candidate.startSeconds);
    if(!hasPitch)summary+="  "+tr(facts?"无可用源音高":"音高读取中",facts?"Source pitch unavailable":"Loading pitch");
    if(transition)summary+="  [T]";else if(breath)summary+="  [B]";
    g.setColour(Palette::text);g.setFont(juce::Font(juce::jlimit(10.5f,13.0f,block.getHeight()*.34f)).boldened());
    g.drawFittedText(summary,text,block.getY(),textWidth,19,juce::Justification::centredLeft,1);
    g.setColour(Palette::textMuted);g.setFont(10.5f);
    g.drawText(candidate.audio.getFileName()+"  "+candidate.audioId+"/"+(candidate.regionIds.isEmpty()?candidate.regionId:candidate.regionIds.joinIntoString(" → ")),
        text,block.getY()+19,textWidth,std::max(1,block.getHeight()-19),juce::Justification::centredLeft,true);
}

juce::String PronunciationCandidateBox::diagnosticRowText(int row) const
{
    if (!juce::isPositiveAndBelow(row, static_cast<int>(visible.size()))) return {};
    const auto& candidate = candidates[visible[static_cast<std::size_t>(row)]];
    return durationText(candidate.endSeconds - candidate.startSeconds);
}

juce::Rectangle<int> PronunciationCandidateBox::diagnosticRowBlock(int row) const
{
    if (!juce::isPositiveAndBelow(row, static_cast<int>(visible.size()))) return {};
    return noteBlockFor(candidates[visible[static_cast<std::size_t>(row)]],
                        {0, 0, std::max(40, list.getWidth()), rowHeight});
}

juce::String PronunciationCandidateBox::getTooltipForRow(int row)
{
    if (!juce::isPositiveAndBelow(row, static_cast<int>(visible.size()))) return {};
    const auto& candidate = candidates[visible[static_cast<std::size_t>(row)]];
    auto tooltip=candidateLabel(candidate)+"\n"+candidate.audioId+"/"+candidate.regionId;
    if(candidate.sourceElasticSeconds&&candidate.targetElasticSeconds)
    {tooltip+="\nV "+juce::String(*candidate.sourceElasticSeconds*1000.,1)+" → "+juce::String(*candidate.targetElasticSeconds*1000.,1)+" ms";
     if(*candidate.sourceElasticSeconds>1.e-8)tooltip+=" ["+juce::String(*candidate.targetElasticSeconds/ *candidate.sourceElasticSeconds,2)+"×]";}
    return tooltip;
}

void PronunciationCandidateBox::listBoxItemDoubleClicked(int row, const juce::MouseEvent&) { choose(row); }

void PronunciationCandidateBox::choose(int row)
{
    // lookupBusy used to block the click while a background re-query was running,
    // so a listing the user could see and audition did nothing when clicked. The
    // host re-resolves the chosen row with full SHA checks, so a visible row is
    // always a legitimate choice; only a genuinely finishing widget refuses.
    if (finishing || !juce::isPositiveAndBelow(row, static_cast<int>(visible.size()))) return;
    finishing = true;
    const auto result = candidates[visible[static_cast<std::size_t>(row)]];
    const auto callback = chosen;
    // The host may dismiss the CallOutBox/delete us. If it did NOT, the click
    // was not accepted (e.g. the request is still resolving) and the picker must
    // stay usable instead of becoming permanently inert after one attempt.
    juce::Component::SafePointer<PronunciationCandidateBox> self(this);
    if (callback) callback(result);
    if (self != nullptr) finishing = false;
}

void PronunciationCandidateBox::cancel()
{
    if (finishing) return;
    finishing = true;
    const auto callback = cancelled;
    if (callback) callback();
}

void PronunciationCandidateBox::preview(bool context)
{
    auto row = list.getSelectedRow();
    // Preview must never look dead: with a visible listing but no explicit
    // selection, audition the first row instead of silently doing nothing.
    if (finishing || lookupBusy || visible.empty()) return;
    if (!juce::isPositiveAndBelow(row, static_cast<int>(visible.size())))
    {
        row = 0;
        list.selectRow(0);
    }
    const auto result = candidates[visible[static_cast<std::size_t>(row)]];
    const auto callback = context?onContextPreview:onPreview;
    if (callback) callback(result);
}

juce::String PronunciationCandidateBox::diagnosticSelectedId() const
{
    const auto row = list.getSelectedRow();
    return juce::isPositiveAndBelow(row, static_cast<int>(visible.size()))
        ? candidates[visible[static_cast<std::size_t>(row)]].regionId : juce::String();
}

bool PronunciationCandidateBox::keyPressed(const juce::KeyPress& key)
{
    if (key.getKeyCode() == juce::KeyPress::escapeKey) { cancel(); return true; }
    if (key.getKeyCode() == juce::KeyPress::returnKey) { choose(list.getSelectedRow()); return true; }
    if (key.getKeyCode() == juce::KeyPress::upKey || key.getKeyCode() == juce::KeyPress::downKey)
    {
        if (!visible.empty())
        {
            const int direction = key.getKeyCode() == juce::KeyPress::upKey ? -1 : 1;
            const int row = juce::jlimit(0, static_cast<int>(visible.size()) - 1,
                std::max(0, list.getSelectedRow()) + direction);
            list.selectRow(row); list.scrollToEnsureRowIsOnscreen(row);
        }
        return true;
    }
    const auto ch = key.getKeyCode();
    if (ch >= '1' && ch <= '9' && !key.getModifiers().isCommandDown())
    { choose(static_cast<int>(ch - '1')); return true; }
    return false;
}

bool PronunciationCandidateBox::keyPressed(const juce::KeyPress& key, juce::Component* origin)
{
    if (origin == &query)
    {
        const auto code = key.getKeyCode();
        if (code == juce::KeyPress::upKey || code == juce::KeyPress::downKey) return keyPressed(key);
        if (key.getModifiers().isAltDown() && code >= '1' && code <= '9')
            return keyPressed(key);
        return false; // TextEditor retains typing, IME, Enter and Esc handling.
    }
    return keyPressed(key);
}

void PronunciationCandidateBox::paint(juce::Graphics& g) { g.fillAll(Palette::panel); }

void PronunciationCandidateBox::resized()
{
    auto area = getLocalBounds().reduced(8);
    if(!sourceFocus.empty())
    {
        auto focus=area.removeFromTop(26);const auto width=focus.getWidth()/int(sourceFocus.size());
        for(auto& button:sourceFocus)button->setBounds(focus.removeFromLeft(width).reduced(1));
        area.removeFromTop(4);
    }
    query.setBounds(area.removeFromTop(26)); area.removeFromTop(4);
    lookupMode.setBounds(area.removeFromTop(32));
    if(retryButton.isVisible()||browseButton.isVisible())
    {auto actions=area.removeFromBottom(26);retryButton.setBounds(actions.removeFromLeft(retryButton.isVisible()?90:0));browseButton.setBounds(actions);area.removeFromBottom(3);}
    auto buttons = area.removeFromBottom(26);
    cancelButton.setBounds(buttons.removeFromRight(80)); buttons.removeFromRight(4);
    chooseButton.setBounds(buttons.removeFromRight(80)); buttons.removeFromRight(4);
    previewButton.setBounds(buttons.removeFromRight(80));
    contextButton.setVisible(bool(onContextPreview));
    if(onContextPreview){buttons.removeFromRight(4);contextButton.setBounds(buttons.removeFromRight(112));}
    help.setBounds(area.removeFromBottom(24));
    auto paging = area.removeFromBottom(24);
    previousPageButton.setBounds(paging.removeFromLeft(28));
    nextPageButton.setBounds(paging.removeFromRight(28));
    pageLabel.setBounds(paging);
    list.setBounds(area); empty.setBounds(area.reduced(8));
}
}
