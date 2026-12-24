#pragma once

#include "I18n.h"
#include "Theme.h"
#include <functional>
#include <utility>
#include <vector>

namespace hachi
{
// The panel only displays messages and forwards explicit choices. The window
// owns the session, its document guards, and all background work.
class AiChatPanel final : public juce::Component, private juce::ListBoxModel
{
public:
    std::function<void(juce::String)> onSend;
    std::function<void()> onCancel, onNewChat, onClose;
    enum class Approval { reject, once, all };
    std::function<void(Approval)> onApproval;
    std::function<void(const juce::File&)> onAudition;
    std::function<void()> onListThreads, onUnlinkThread;
    std::function<void(juce::String)> onLinkThread;

    std::function<void()> onOlderMessages;
    void setOlderAvailable(bool available)
    {
        if (available == olderAvailable) return;
        olderAvailable = available;
        updateControls();
    }

    // Side-panel history is a projection of public user/assistant messages.
    // Build it once per page. No input callback, pending prompt or draft is touched.
    void replaceTranscript(const std::vector<std::pair<juce::String,juce::String>>& roleTexts,
                           bool prependPage = false)
    {
        juce::String transcript;
        for (const auto& [role, body] : roleTexts)
        {
            const bool user = role == "user" || role == "desktop_user";
            const bool assistant = role == "assistant" || role == "desktop_assistant";
            if (body.isEmpty() || (!user && !assistant)) continue;
            if (transcript.isNotEmpty()) transcript << "\n\n";
            transcript << (user ? strings.text("aiChat.panel.you") : juce::String("Codex"));
            if (role.startsWith("desktop_")) transcript << " " << linkText("desktop");
            transcript << "\n" << body;
        }
        if (transcript == history.getText()) return;
        const auto selected = history.getHighlightedRegion();
        const auto first = history.getTextIndexAt(2,2);
        const bool follow = history.isEmpty() || (selected.isEmpty() && history.getTextIndexAt(
            history.getWidth(),history.getHeight()) >= history.getTotalNumChars());
        history.setScrollToShowCursor(false);
        history.setFont(juce::FontOptions(15.5f));
        history.setColour(juce::TextEditor::textColourId, Palette::text);
        history.setText(transcript,false);
        updateControls();
        if (prependPage)
        {
            history.setCaretPosition(0);
            history.scrollEditorToPositionCaret(0,0);
        }
        else if (follow)
        {
            history.moveCaretToEnd();
            history.scrollEditorToPositionCaret(0,history.getHeight() - 24);
        }
        else
        {
            history.setCaretPosition(first);
            history.scrollEditorToPositionCaret(0,0);
            if (!selected.isEmpty()) history.setHighlightedRegion(selected);
        }
        history.setScrollToShowCursor(true);
    }

    bool linkPageVisible() const { return choosing; }
    void showLinkPage(bool show)
    {
        if (show == choosing || (show && busy)) return;
        choosing = show;
        linkMessage.clear();
        search.setText({}, false);
        threadId.setText({}, false);
        filterThreads();
        updateControls();
        if (show) requestThreadList();
    }

    void setThreadChoices(const std::vector<std::pair<juce::String, juce::String>>& idTitles)
    {
        threads = idTitles;
        linkMessage.clear();
        filterThreads();
        updateLinkText();
    }

    void setSuggestedThread(const juce::String& id)
    {
        suggestedId = id.trim();
        updateLinkText();
        updateControls();
    }

    void setLinkedThread(const juce::String& id, const juce::String& title)
    {
        linkedId = id.trim();
        linkedTitle = title.trim();
        updateLinkText();
        if (choosing) showLinkPage(false);
        else updateControls();
    }

    void setLinkMessage(const juce::String& text)
    {
        linkMessage = text;
        repaint();
    }

    void setAuditions(juce::File first = {}, juce::File second = {})
    {
        original = first;
        proposed = second;
        updateControls();
    }

    explicit AiChatPanel(I18n& i18n) : strings(i18n)
    {
        setOpaque(true);
        setComponentID("aiChat.panel");
        setFocusContainerType(FocusContainerType::keyboardFocusContainer);
        for (auto* button : { &newChat, &close, &send, &stop, &approve, &reject, &inspect, &compare })
        {
            button->setMouseClickGrabsKeyboardFocus(false);
            addAndMakeVisible(*button);
        }
        autoTune.setComponentID("aiChat.autoTune");
        autoTune.setMouseClickGrabsKeyboardFocus(false);
        autoTune.onClick = [this] { repaint(notice); };
        addAndMakeVisible(autoTune);
        allowAll.setComponentID("aiChat.allowAll");
        allowAll.setMouseClickGrabsKeyboardFocus(false);
        allowAll.onClick = [this]
        {
            if (!allowsAll()) return updateControls();
            takeAutoTune();
            answer(Approval::all);
        };
        addAndMakeVisible(allowAll);
        for (auto* button : { &listenA, &listenB, &listenStop })
        {
            button->setMouseClickGrabsKeyboardFocus(false);
            addChildComponent(button);
        }
        listenA.setComponentID("aiChat.before");
        listenB.setComponentID("aiChat.after");
        listenStop.setComponentID("aiChat.listenStop");
        listenA.onClick = [this] { if (onAudition) onAudition(original); };
        listenB.onClick = [this] { if (onAudition) onAudition(proposed); };
        listenStop.onClick = [this] { if (onAudition) onAudition({}); };
        newChat.setComponentID("aiChat.new");
        close.setComponentID("aiChat.close");
        send.setComponentID("aiChat.send");
        stop.setComponentID("aiChat.stop");
        approve.setComponentID("aiChat.approve");
        reject.setComponentID("aiChat.reject");
        close.setButtonText(juce::String::charToString(0x00d7));
        send.setToggleState(true, juce::dontSendNotification);
        approve.setToggleState(true, juce::dontSendNotification);

        auto configure = [this](juce::TextEditor& field, const char* id, bool readOnly)
        {
            field.setComponentID(id);
            field.setMultiLine(true, true);
            field.setReadOnly(readOnly);
            field.setCaretVisible(!readOnly);
            field.setScrollbarsShown(true);
            field.setScrollBarThickness(9);
            field.setLineSpacing(1.22f);
            field.setFont(juce::FontOptions(15.5f));
            field.setColour(juce::TextEditor::backgroundColourId, juce::Colours::transparentBlack);
            field.setColour(juce::TextEditor::outlineColourId, juce::Colours::transparentBlack);
            field.setColour(juce::TextEditor::focusedOutlineColourId, juce::Colours::transparentBlack);
            addAndMakeVisible(field);
        };
        configure(history, "aiChat.history", true);
        configure(input, "aiChat.input", false);
        configure(summary, "aiChat.summary", true);
        input.setReturnKeyStartsNewLine(false);
        input.onReturnKey = [this] { sendDraft(); };
        input.onTextChange = [this] { updateButtons(); };
        inspect.onClick = [this] { fillExample("aiChat.panel.inspectPrompt"); };
        compare.onClick = [this] { fillExample("aiChat.panel.comparePrompt"); };
        send.onClick = [this] { sendDraft(); };
        stop.onClick = [this] { if (busy && onCancel) onCancel(); };
        newChat.onClick = [this]
        {
            if (busy) return;
            if (linkedId.isNotEmpty() && onUnlinkThread) onUnlinkThread();
            else if (onNewChat) onNewChat();
        };
        close.onClick = [this] { if (onClose) onClose(); };
        approve.onClick = [this] { answer(Approval::once); };
        reject.onClick = [this] { answer(Approval::reject); };
        setupLinkControls();
        refreshStrings();
        updateControls();
    }

    void refreshStrings()
    {
        updateLinkText();
        back.setButtonText(linkText("back"));
        reload.setButtonText(linkText("refresh"));
        confirm.setButtonText(linkText("confirm"));
        unlink.setButtonText(linkText("unlink"));
        current.setTitle(linkText("current"));
        search.setTitle(linkText("search"));
        threadId.setTitle(linkText("paste"));
        list.setTitle(linkText("recent"));
        updateLinkColours();
        listenA.setButtonText(strings.text("aiChat.before"));
        listenB.setButtonText(strings.text("aiChat.after"));
        listenStop.setButtonText(strings.text("aiChat.panel.stop"));
        autoTune.setButtonText(strings.text("aiChat.panel.autoTune"));
        autoTune.setTooltip(strings.text("aiChat.panel.autoTuneHint"));
        allowAll.setButtonText(strings.text("aiChat.panel.allowAll"));
        allowAll.setTooltip(strings.text("aiChat.panel.allowAllHint"));
        close.setTitle(strings.text("aiChat.panel.close"));
        close.setTooltip(close.getTitle());
        send.setButtonText(strings.text("aiChat.panel.send"));
        stop.setButtonText(strings.text("aiChat.panel.stop"));
        approve.setButtonText(strings.text("aiChat.panel.approve"));
        reject.setButtonText(strings.text("aiChat.panel.reject"));
        inspect.setButtonText(strings.text("aiChat.panel.inspect"));
        compare.setButtonText(strings.text("aiChat.panel.compare"));
        history.setTitle(strings.text("aiChat.panel.history"));
        input.setTitle(strings.text("aiChat.panel.placeholder"));
        input.setTextToShowWhenEmpty(input.getTitle(), Palette::contrastingText(Palette::base, true));
        summary.setTitle(strings.text("aiChat.panel.confirm"));
        repaint();
    }

    void appendUser(const juce::String& text)      { append(strings.text("aiChat.panel.you"), text, Palette::noteLight); }
    void appendAssistant(const juce::String& text) { append("Codex", text, Palette::accentLight); }
    void appendError(const juce::String& text)     { append(strings.text("aiChat.panel.error"), text, Palette::warning); }

    std::function<void(bool)> busyChanged;
    void setBusy(bool running)
    {
        busy = running;
        if(busyChanged)busyChanged(busy);
        if (!running) dismissApproval();
        updateControls();
    }

    void setStatus(const juce::String& message)
    {
        if (message == status) return;
        status = message;
        repaint();
    }

    // One window-local switch, shared by the composer and the approval card.
    bool allowsAll() const { return allowAll.getToggleState(); }
    void resetAllowAll()
    {
        allowAll.setToggleState(false, juce::dontSendNotification);
        enableControl(autoTune, !busy);
    }

    // Only the selected-note shortcut is consumed by sending a message.
    bool takeAutoTune()
    {
        const bool allowed = autoTune.getToggleState();
        autoTune.setToggleState(false, juce::dontSendNotification);
        repaint(notice);
        return allowed;
    }

    void clearChat()
    {
        original = proposed = juce::File();
        history.setText({}, false);
        input.setText({}, false);
        resetAllowAll();
        takeAutoTune();
        status.clear();
        setBusy(false);
    }

    void requestApproval(const juce::String& description)
    {
        if (choosing) showLinkPage(false);
        busy = pending = true;
        summary.setText(description, false);
        summary.setCaretPosition(0);
        enableControl(approve, description.trim().isNotEmpty());
        updateControls();
    }

    // Stop unhandled editing keys (e.g. Space in the transcript) from
    // reaching the piano roll. Retain standard focus traversal and Alt+F4.
    bool keyPressed(const juce::KeyPress& key) override
    {
        if (choosing && key.isKeyCode(juce::KeyPress::escapeKey)) showLinkPage(false);
        return !key.isKeyCode(juce::KeyPress::tabKey)
            && !(key.isKeyCode(juce::KeyPress::F4Key) && key.getModifiers().isAltDown());
    }

    bool keyStateChanged(bool down) override
    {
        return down && !juce::KeyPress(juce::KeyPress::F4Key, juce::ModifierKeys::altModifier, 0).isCurrentlyDown();
    }

    void focusOfChildComponentChanged(FocusChangeType) override { repaint(); }

    void lookAndFeelChanged() override
    {
        updateLinkColours();
        // JUCE stores the colour of previously inserted text in each run.
        if (Palette::text != textColour)
        {
            textColour = Palette::text;
            for (juce::TextEditor* editor : { &history, static_cast<juce::TextEditor*>(&input), &summary })
                editor->applyColourToAllText(textColour);
            input.setTextToShowWhenEmpty(input.getTitle(), Palette::contrastingText(Palette::base, true));
        }
    }

    void resized() override
    {
        const bool compact=getHeight()<475;
        auto area = getLocalBounds().reduced(12,compact?3:8);
        auto top = area.removeFromTop(compact?24:30);
        close.setBounds(top.removeFromRight(30));
        top.removeFromRight(4);
        newChat.setBounds(top.removeFromRight(88));
        back.setBounds(newChat.getBounds());
        heading = top;
        if (choosing)
        {
            layoutLinkPage(area);
            return;
        }
        area.removeFromTop(compact?2:5);
        auto actions = area.removeFromTop(compact?24:27);
        if (older.isVisible())
        {
            older.setBounds(actions.removeFromRight(105));
            actions.removeFromRight(5);
        }
        openLink.setBounds(actions);
        statusBounds = area.removeFromTop(compact?22:32);
        area.removeFromTop(compact?2:8);
        notice = area.removeFromBottom(compact?30:40);
        composer = area.removeFromBottom(compact?72:juce::jlimit(94, 138, getHeight() / 6));
        auto draft = composer.reduced(7);
        auto row = draft.removeFromBottom(30);
        send.setBounds(row.removeFromRight(72));
        stop.setBounds(send.getBounds());
        autoTune.setBounds(row.removeFromLeft(182));
        input.setBounds(draft);
        area.removeFromBottom(compact?2:8);
        if (pending)
        {
            approval = area.removeFromBottom(compact?121:juce::jlimit(116, 202, getHeight() / 4) + 28);
            auto body = approval.reduced(8, 6);
            confirmation = body.removeFromTop(20);
            allowAll.setBounds(body.removeFromBottom(28));
            auto buttons = body.removeFromBottom(30);
            approve.setBounds(buttons.removeFromRight(114));
            buttons.removeFromRight(6);
            reject.setBounds(buttons.removeFromRight(82));
            summary.setBounds(body.reduced(0, 3));
            area.removeFromBottom(compact?2:8);
        }
        else
        {
            allowAll.setBounds(area.removeFromBottom(28).reduced(8,0));
            area.removeFromBottom(6);
        }
        if (listenA.isVisible())
        {
            auto controls = area.removeFromBottom(compact?26:32);
            listenStop.setBounds(controls.removeFromRight(72).reduced(2,0));
            listenA.setBounds(controls.removeFromLeft(controls.getWidth()/2).reduced(2,0));
            listenB.setBounds(controls.reduced(2,0));
            area.removeFromBottom(6);
        }
        history.setBounds(area);
        if (!history.isVisible())
        {
            auto intro = area.reduced(4, 0);
            intro.removeFromTop(juce::jmax(0, (intro.getHeight() - 150) / 3));
            welcome = intro.removeFromTop(36);
            exampleHint = intro.removeFromTop(28);
            inspect.setBounds(intro.removeFromTop(34));
            intro.removeFromTop(7);
            compare.setBounds(intro.removeFromTop(34));
        }
    }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(Palette::panel);
        g.setColour(Palette::border);
        g.drawVerticalLine(0, 0.0f, float(getHeight()));
        g.drawHorizontalLine(statusBounds.getBottom(), 12.0f, float(getWidth() - 12));
        const auto muted = Palette::contrastingText(Palette::panel, true);
        auto draw = [&](const juce::String& text, juce::Rectangle<int> bounds, float size,
                        juce::Colour colour, int lines = 1, bool bold = false)
        {
            g.setColour(colour);
            g.setFont(juce::FontOptions(size, bold ? juce::Font::bold : juce::Font::plain));
            g.drawFittedText(text, bounds, juce::Justification::centredLeft, lines, 0.85f);
        };

        auto title = heading;
        const auto mark = title.removeFromLeft(30).toFloat();
        g.setColour(Palette::accent);
        constexpr float lengths[] { 4, 12, 22, 9, 15 };
        for (int i = 0; i < 5; ++i)
            g.fillRoundedRectangle(mark.getX() + 1.0f + 5.0f * float(i),
                                   mark.getCentreY() - lengths[i] / 2.0f, 3.0f, lengths[i], 1.5f);
        draw(choosing ? linkText("open") : getTitle(), title, 17.0f, Palette::heading, 1, true);
        if (choosing)
        {
            draw(linkMessage.isEmpty() ? linkText("recent") : linkMessage, statusBounds,
                 13.5f, Palette::text, 2);
            draw(linkText("privacy"), notice, 12.5f, muted, 3);
            if (filtered.empty())
                draw(linkText(threads.empty() ? "empty" : "noMatch"), list.getBounds().reduced(8, 0), 14.0f, muted, 2);
            return;
        }
        auto state = statusBounds;
        g.setColour(pending ? Palette::warning : busy ? Palette::accent : Palette::textMuted);
        g.fillEllipse(float(state.getX()) + 2.0f, float(state.getCentreY()) - 3.5f, 7.0f, 7.0f);
        state.removeFromLeft(16);
        const auto fallback = busy ? "aiChat.panel.busy" : "aiChat.panel.ready";
        draw(pending ? summary.getTitle() : status.isEmpty() ? strings.text(fallback) : status,
             state, 13.5f, Palette::text, 2);
        if (inspect.isVisible())
        {
            draw(strings.text("aiChat.panel.greeting"), welcome, 19.0f, Palette::heading, 1, true);
            draw(strings.text("aiChat.panel.examples"), exampleHint, 13.5f, muted);
        }
        if (pending)
        {
            g.setColour(Palette::panel.interpolatedWith(Palette::warning, 0.07f));
            g.fillRoundedRectangle(approval.toFloat(), 7.0f);
            g.setColour(Palette::warning.withAlpha(0.6f));
            g.drawRoundedRectangle(approval.toFloat().reduced(0.5f), 7.0f, 1.0f);
            draw(strings.text("aiChat.panel.review"), confirmation, 14.0f, Palette::heading, 1, true);
        }
        g.setColour(Palette::base);
        g.fillRoundedRectangle(composer.toFloat(), 8.0f);
        g.setColour(input.hasKeyboardFocus(true) ? Palette::accent : Palette::border);
        g.drawRoundedRectangle(composer.toFloat().reduced(1.0f), 8.0f, 1.5f);
        draw(strings.text(autoTune.getToggleState() ? "aiChat.panel.directPrivacy"
                         : linkedId.isNotEmpty() ? "aiChat.share.notice"
                         : allowsAll() ? "aiChat.panel.allPrivacy" : "aiChat.panel.privacy"),
             notice, 12.5f, muted, 3);
    }

private:
    juce::String linkText(const char* key) const { return strings.text("aiChat.link." + juce::String(key)); }

    void setupLinkControls()
    {
        auto button = [this](juce::TextButton& b, const char* id)
        {
            b.setComponentID("aiChat.link." + juce::String(id));
            b.setMouseClickGrabsKeyboardFocus(false);
            addChildComponent(b);
        };
        button(openLink, "open");
        button(back, "back");
        button(reload, "refresh");
        button(confirm, "confirm");
        button(suggested, "suggested");
        button(unlink, "unlink");
        button(older, "older");
        confirm.setToggleState(true, juce::dontSendNotification);
        openLink.onClick = [this] { if (!busy) showLinkPage(true); };
        back.onClick = [this] { showLinkPage(false); };
        reload.onClick = [this] { requestThreadList(); };
        suggested.onClick = [this]
        {
            list.deselectAllRows();
            chooseId(suggestedId);
        };
        confirm.onClick = [this]
        {
            if (busy || !choosing || !onLinkThread) return;
            const auto id = extractThreadId(threadId.getText());
            if (id.isEmpty()) return setLinkMessage(linkText("invalid"));
            setLinkMessage(linkText("connecting"));
            onLinkThread(id);
        };
        unlink.onClick = [this] { if (!busy && onUnlinkThread) onUnlinkThread(); };
        older.onClick = [this] { if (!busy && olderAvailable && onOlderMessages) onOlderMessages(); };

        auto field = [this](juce::TextEditor& editor, const char* id)
        {
            editor.setComponentID("aiChat.link." + juce::String(id));
            editor.setFont(juce::FontOptions(14.0f));
            editor.setIndents(6, 4);
            addChildComponent(editor);
        };
        field(search, "search");
        field(threadId, "id");
        field(current, "current");
        current.setMultiLine(true, true);
        current.setReadOnly(true);
        current.setCaretVisible(false);
        current.setScrollBarThickness(7);
        current.setFont(juce::FontOptions(13.0f));
        search.setInputRestrictions(256);
        threadId.setInputRestrictions(1024);
        search.onTextChange = [this] { filterThreads(); };
        threadId.onTextChange = [this]
        {
            list.deselectAllRows();
            linkMessage.clear();
            updateLinkButtons();
            repaint(statusBounds);
        };
        list.setComponentID("aiChat.link.list");
        list.setModel(this);
        list.setRowHeight(42);
        list.setMultipleSelectionEnabled(false);
        list.setWantsKeyboardFocus(true);
        list.setOutlineThickness(1);
        addChildComponent(list);
    }

    static juce::String extractThreadId(juce::String inputText)
    {
        auto token = inputText.trim().unquoted();
        if (token.startsWithIgnoreCase("codex://"))
        {
            if (token.containsIgnoreCase("threadId="))
                token = token.substring(token.indexOfIgnoreCase("threadId=") + 9).upToFirstOccurrenceOf("&", false, false);
            token = token.upToFirstOccurrenceOf("?", false, false).upToFirstOccurrenceOf("#", false, false)
                         .trimCharactersAtEnd("/").fromLastOccurrenceOf("/", false, false);
        }
        if (token.length() != 36) return {};
        for (int i = 0; i < 36; ++i)
        {
            if (i == 8 || i == 13 || i == 18 || i == 23)
            {
                if (token[i] != '-') return {};
            }
            else if (juce::CharacterFunctions::getHexDigitValue(token[i]) < 0) return {};
        }
        return token.toLowerCase();
    }

    void updateLinkColours()
    {
        list.setColour(juce::ListBox::backgroundColourId, Palette::base);
        list.setColour(juce::ListBox::outlineColourId, Palette::border);
        for (auto* field : {&search, &threadId})
            field->setTextToShowWhenEmpty(field->getTitle(), Palette::contrastingText(Palette::base, true));
    }

    void updateLinkText()
    {
        const bool linked = linkedId.isNotEmpty();
        setTitle(linked ? linkText("linked") : strings.text("aiChat.panel.title"));
        newChat.setButtonText(strings.text(linked ? "aiChat.share.new" : "aiChat.panel.new"));
        auto title = linkedTitle.isEmpty() ? linkedId : linkedTitle;
        openLink.setButtonText(linked ? linkText("change") + "  ·  " + title : linkText("open"));
        openLink.setTooltip(linked ? title + "\n" + linkedId : linkText("open"));
        current.setText(linked ? title + "\n" + linkedId : juce::String(), false);
        current.setCaretPosition(0);
        current.setTooltip(linked ? title + "\n" + linkedId : juce::String());
        suggested.setButtonText(linkText("suggested"));
        auto tip = suggestedId;
        for (const auto& entry : threads)
            if (entry.first == suggestedId && entry.second.isNotEmpty()) { tip = entry.second + "\n" + suggestedId; break; }
        suggested.setTooltip(tip);
        older.setButtonText(linkText("older"));
        list.repaint();
    }

    void updateLinkButtons()
    {
        enableControl(confirm, !busy && threadId.getText().trim().isNotEmpty());
        enableControl(reload, !busy);
        enableControl(suggested, !busy);
        enableControl(unlink, !busy);
        enableControl(older, !busy);
    }

    void layoutLinkPage(juce::Rectangle<int> area)
    {
        statusBounds = area.removeFromTop(36);
        area.removeFromTop(6);
        if (current.isVisible())
        {
            current.setBounds(area.removeFromTop(56));
            area.removeFromTop(5);
        }
        if (suggested.isVisible())
        {
            suggested.setBounds(area.removeFromTop(28));
            area.removeFromTop(6);
        }
        auto searchRow = area.removeFromTop(30);
        reload.setBounds(searchRow.removeFromRight(84));
        searchRow.removeFromRight(6);
        search.setBounds(searchRow);
        area.removeFromTop(5);
        notice = area.removeFromBottom(43);
        auto actions = area.removeFromBottom(31);
        if (unlink.isVisible())
        {
            unlink.setBounds(actions.removeFromLeft(actions.getWidth() / 2 - 3));
            actions.removeFromLeft(6);
        }
        confirm.setBounds(actions);
        area.removeFromBottom(6);
        threadId.setBounds(area.removeFromBottom(30));
        area.removeFromBottom(6);
        list.setBounds(area);
    }

    void requestThreadList()
    {
        if (!onListThreads || busy) return;
        setLinkMessage(linkText("loading"));
        onListThreads();
    }

    void filterThreads()
    {
        list.deselectAllRows();
        const auto term = search.getText().trim();
        filtered.clear();
        for (std::size_t i = 0; i < threads.size(); ++i)
        {
            const auto& [id, title] = threads[i];
            if (term.isEmpty() || id.containsIgnoreCase(term) || title.containsIgnoreCase(term)) filtered.push_back(i);
        }
        list.updateContent();
        showControl(list, choosing && !filtered.empty());
        list.repaint();
        repaint();
    }

    int getNumRows() override { return static_cast<int>(filtered.size()); }
    void paintListBoxItem(int row, juce::Graphics& g, int w, int h, bool selected) override
    {
        if (!juce::isPositiveAndBelow(row, getNumRows())) return;
        const auto& [id, title] = threads[filtered[static_cast<std::size_t>(row)]];
        const auto colour = selected ? Palette::base.interpolatedWith(Palette::accent, 0.38f) : Palette::base;
        g.fillAll(colour);
        if (id == linkedId)
        {
            g.setColour(Palette::accent);
            g.fillRect(0, 2, 3, h - 4);
        }
        g.setColour(Palette::contrastingText(colour));
        g.setFont(juce::FontOptions(14.0f));
        g.drawText(title.isNotEmpty() ? title : id, 9, 3, w - 18, 20, juce::Justification::centredLeft, true);
        g.setColour(Palette::contrastingText(colour, true));
        g.setFont(juce::FontOptions(12.0f));
        g.drawText(id, 9, 22, w - 18, 16, juce::Justification::centredLeft, true);
    }
    juce::String getTooltipForRow(int row) override
    {
        if (!juce::isPositiveAndBelow(row, getNumRows())) return {};
        const auto& entry = threads[filtered[static_cast<std::size_t>(row)]];
        return entry.second + "\n" + entry.first;
    }
    void selectedRowsChanged(int row) override
    {
        if (choosing && juce::isPositiveAndBelow(row, getNumRows()))
            chooseId(threads[filtered[static_cast<std::size_t>(row)]].first);
    }
    void chooseId(const juce::String& id)
    {
        threadId.setText(id,false);
        threadId.setCaretPosition(0);
        updateLinkButtons();
        setLinkMessage(linkText("selected") + "  " + id.substring(0, 8));
    }

    struct Draft final : juce::TextEditor
    {
        bool composing = false;
        void setTemporaryUnderlining(const juce::Array<juce::Range<int>>& ranges) override
        {
            composing = !ranges.isEmpty();
            juce::TextEditor::setTemporaryUnderlining(ranges);
        }

        bool keyPressed(const juce::KeyPress& key) override
        {
            if (!key.isKeyCode(juce::KeyPress::returnKey)) return juce::TextEditor::keyPressed(key);
            if (composing) return true;
            if (key.getModifiers().isShiftDown()) insertTextAtCaret("\n");
            else if (!key.getModifiers().isAnyModifierKeyDown() && onReturnKey) onReturnKey();
            return true;
        }
    };

    void fillExample(const char* key)
    {
        if (busy || !input.isEmpty()) return;
        input.setText(strings.text(key));
        input.moveCaretToEnd();
    }

    void sendDraft()
    {
        if (choosing || busy || !onSend || input.composing) return;
        const auto text = input.getText().trim();
        if (text.isEmpty()) return;
        input.setText({}, false);
        updateButtons();
        const juce::Component::SafePointer<AiChatPanel> safe(this);
        onSend(text);
        if (safe != nullptr && autoTune.getToggleState()) takeAutoTune();
    }

    void dismissApproval()
    {
        pending = false;
        summary.setText({}, false);
    }

    void answer(Approval choice)
    {
        if (!pending && choice != Approval::all) return;
        if (pending) dismissApproval();
        updateControls();
        if (onApproval) onApproval(choice);
    }

    // JUCE otherwise asks the parent to grab focus when hiding/disabling a
    // focused child. A reply, timeout or cancelled job can arrive off-screen.
    static void showControl(juce::Component& control, bool visible)
    {
        if (!visible && control.hasKeyboardFocus(true)) control.giveAwayKeyboardFocus();
        control.setVisible(visible);
    }

    static void enableControl(juce::Component& control, bool enabled)
    {
        if (!enabled && control.hasKeyboardFocus(true)) control.giveAwayKeyboardFocus();
        control.setEnabled(enabled);
    }

    void updateButtons()
    {
        enableControl(send, !busy && input.getText().trim().isNotEmpty());
        enableControl(inspect, !busy && input.isEmpty());
        enableControl(compare, !busy && input.isEmpty());
    }

    void updateControls()
    {
        showControl(openLink, !choosing);
        showControl(older, !choosing && linkedId.isNotEmpty() && olderAvailable);
        enableControl(openLink, !busy);
        showControl(newChat, !choosing);
        showControl(input, !choosing);
        showControl(autoTune, !choosing);
        showControl(allowAll, !choosing);
        showControl(back, choosing);
        showControl(search, choosing);
        showControl(reload, choosing);
        showControl(list, choosing && !filtered.empty());
        showControl(suggested, choosing && suggestedId.isNotEmpty());
        showControl(current, choosing && linkedId.isNotEmpty());
        showControl(unlink, choosing && linkedId.isNotEmpty());
        showControl(threadId, choosing);
        showControl(confirm, choosing);
        updateLinkButtons();
        const bool empty = history.isEmpty() && !busy;
        for (auto* button : { &listenA, &listenB, &listenStop })
            showControl(*button, !choosing && original != juce::File() && proposed != juce::File());
        showControl(history, !choosing && !empty);
        showControl(inspect, !choosing && empty);
        showControl(compare, !choosing && empty);
        showControl(summary, pending);
        showControl(approve, pending);
        showControl(reject, pending);
        enableControl(newChat, !busy);
        enableControl(autoTune, !busy && !allowsAll());
        enableControl(allowAll, !pending || approve.isEnabled());
        showControl(send, !choosing && !busy);
        showControl(stop, !choosing && busy);
        updateButtons();
        resized();
        repaint();
    }

    void append(const juce::String& role, const juce::String& message, juce::Colour mark)
    {
        if (message.isEmpty()) return;
        const auto range = history.getHighlightedRegion();
        const auto follow = range.isEmpty() && history.getTextIndexAt(history.getWidth(), history.getHeight())
                                               >= history.getTotalNumChars();
        history.setScrollToShowCursor(follow);
        history.moveCaretToEnd();
        history.setColour(juce::TextEditor::textColourId,
                          Palette::contrastRatio(mark, Palette::panel) >= 4.5 ? mark : Palette::heading);
        history.setFont(juce::FontOptions(14.5f, juce::Font::bold));
        history.insertTextAtCaret((history.isEmpty() ? juce::String() : juce::String("\n\n")) + role + "\n");
        history.setFont(juce::FontOptions(15.5f));
        history.setColour(juce::TextEditor::textColourId, Palette::text);
        history.insertTextAtCaret(message);
        if (!range.isEmpty()) history.setHighlightedRegion(range);
        history.setScrollToShowCursor(true);
        updateControls();
    }

    I18n& strings;
    juce::TextEditor history, summary;
    Draft input;
    juce::ToggleButton autoTune, allowAll;
    juce::TextButton newChat, close, send, stop, approve, reject, inspect, compare;
    juce::File original, proposed;
    juce::TextButton listenA, listenB, listenStop;
    juce::String status;
    juce::Colour textColour = Palette::text;
    juce::Rectangle<int> heading, statusBounds, welcome, exampleHint, composer, notice;
    juce::Rectangle<int> approval, confirmation;
    bool busy = false, pending = false;
    bool choosing = false, olderAvailable = false;
    juce::String linkedId, linkedTitle, suggestedId, linkMessage;
    std::vector<std::pair<juce::String, juce::String>> threads;
    std::vector<std::size_t> filtered;
    juce::TextButton openLink, back, reload, confirm, suggested, unlink, older;
    juce::TextEditor search, threadId, current;
    juce::ListBox list;
};
}
