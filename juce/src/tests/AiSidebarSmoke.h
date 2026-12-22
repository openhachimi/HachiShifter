#pragma once
#include "../AiChatPanel.h"
#include "../backend/LinkedChatHistory.h"
#include "../MainComponent.h"
#include "../cli/CommandLine.h"
#include <iostream>

namespace hachi::cli
{
// An explicit, opt-in round trip with a synthetic blank editor. Never reuse
// the active project, an existing Codex thread or arbitrary prompt text.
class AiSidebarSmoke final : private juce::Timer
{
public:
    static void run(const juce::StringArray& args, Session&)
    {
        auto root = juce::SystemStats::getEnvironmentVariable("HACHI_TEST_SETTINGS_DIR",{});
        if (root.isEmpty() || !juce::File::isAbsolutePath(root) || juce::File(root).exists()
            || args.size()>2 || (args.size()==2 && args[1]!="--with-codex" && args[1]!="--read-linked"))
        { completeCommand(2); return; }
        auto dir=juce::File(root).getParentDirectory();
        auto roaming = juce::SystemStats::getEnvironmentVariable("APPDATA",{});
        const auto config=dir.getChildFile("HachiShifter/AI/linked-chat.json");
        const bool linked=args.size()==2 && args[1].contains("linked");
        const auto current=juce::SystemStats::getEnvironmentVariable("CODEX_THREAD_ID",{});
        if (!juce::File::isAbsolutePath(roaming) || dir!=juce::File(roaming)
            || config.existsAsFile()!=linked
            || (linked && (!backend::SharedChatLog::validId(current)
                        || juce::JSON::parse(config)["linked"].toString()!=current)))
        { completeCommand(2); return; }
        auto* test = new AiSidebarSmoke(dir);
        if (linked) test->sourceId=current;
        test->start(args.size()==2);
    }
private:
    juce::File out;
    MainComponent window;
    AiChatPanel* panel = nullptr;
    int stage = 0, ticks = 0;
    bool confirmed = false, approvedAll = false;
    juce::String sourceId;
    int firstSize=0;
    explicit AiSidebarSmoke(const juce::File& path) : out(path) {}
    void snapshot(const char* name)
    {
        auto image = panel->createComponentSnapshot(panel->getLocalBounds());
        juce::FileOutputStream stream(out.getChildFile(name));
        if (stream.openedOk()) juce::PNGImageFormat().writeImageToStream(image,stream);
    }
    juce::Button* button(const char* id) { return dynamic_cast<juce::Button*>(panel->findChildWithID(id)); }
    juce::TextEditor* text(const char* id) { return dynamic_cast<juce::TextEditor*>(panel->findChildWithID(id)); }
    void switchAll(bool enabled)
    {
        auto* control = button("aiChat.allowAll");
        control->setToggleState(enabled, juce::dontSendNotification);
        control->onClick();
    }
    bool checkApprovalControls()
    {
        auto* all = button("aiChat.allowAll");
        auto* direct = button("aiChat.autoTune");
        if (!all || !all->isVisible() || !all->isEnabled() || all->getToggleState()) return false;
        direct->setToggleState(true,juce::dontSendNotification);
        switchAll(true);
        if (!panel->allowsAll() || direct->isEnabled() || direct->getToggleState()) return false;
        switchAll(false);
        if (panel->allowsAll() || !direct->isEnabled()) return false;
        panel->setBusy(true);
        panel->requestApproval("set_pitch_curve\n{\n  \"note_id\": \"first\",\n  \"points\": [...]\n}");
        snapshot("approval.png");
        for (auto id : {"aiChat.approve","aiChat.reject","aiChat.summary","aiChat.input"})
            if (all->getBounds().intersects(panel->findChildWithID(id)->getBounds())) return false;
        if (!all->isEnabled() || all->getHeight()<22 || text("aiChat.summary")->getHeight()<30) return false;
        switchAll(true);
        if (button("aiChat.approve")->isVisible() || !button("aiChat.stop")->isVisible()
            || !all->isVisible() || !all->isEnabled() || !panel->allowsAll()) return false;
        panel->setBusy(false);
        if (!panel->allowsAll()) return false;
        snapshot("authorized.png");
        panel->setBusy(true);
        switchAll(false);
        if (panel->allowsAll()) return false;
        panel->setBusy(false);
        switchAll(true);
        button("aiChat.new")->onClick();
        return !panel->allowsAll() && direct->isEnabled();
    }
    void start(bool live)
    {
        window.startLiveMcp();
        auto* toggle = dynamic_cast<juce::Button*>(window.findChildWithID("aiChat.toggle"));
        if (!toggle) return done(false);
        toggle->onClick();
        panel = dynamic_cast<AiChatPanel*>(window.findChildWithID("aiChat.panel"));
        if (!panel || !panel->isVisible() || !button("aiChat.send") || !button("aiChat.stop") || !button("aiChat.approve")
            || !button("aiChat.reject") || !button("aiChat.autoTune") || !text("aiChat.history")
            || !text("aiChat.input") || !text("aiChat.summary")) return done(false);
        if (sourceId.isNotEmpty())
        {
            if (!button("aiChat.link.open") || !button("aiChat.link.older") || !button("aiChat.link.unlink")) return done(false);
            text("aiChat.input")->setText("draft",false);
            startTimer(100);
            return;
        }
        for (const auto size : {juce::Point<int>(900,560),juce::Point<int>(1280,760)})
        {
            window.setSize(size.x,size.y);
            if (panel->getRight()!=size.x || panel->getWidth()<324 || text("aiChat.input")->getHeight()<30) return done(false);
            snapshot(size.x==900 ? "compact.png" : "empty.png");
        }
        if (!checkApprovalControls()) return done(false);
        std::cout << "allow_all_controls=pass" << std::endl;
        toggle->onClick();
        if (panel->isVisible()) return done(false);
        toggle->onClick();
        button("aiChat.autoTune")->setToggleState(true,juce::dontSendNotification);
        if (!panel->takeAutoTune() || panel->takeAutoTune()) return done(false);
        panel->setBusy(true);
        panel->requestApproval("BPM 120 -> 117");
        if (!button("aiChat.reject")->isVisible()) return done(false);
        button("aiChat.reject")->onClick();
        panel->clearChat();
        if (button("aiChat.approve")->isVisible() || !button("aiChat.send")->isVisible()) return done(false);
        if (!live)
        {
            const juce::String sample="12345678-abcd-4abc-8000-0123456789ab";
            // A production smoke command must never submit linked history.
            // Exercise the shared transcript only with local synthetic text.
            using Log=backend::SharedChatLog;
            if (Log::validId("../other") || Log::append(sample,"tool","invalid")
                || !Log::append(sample,"user","test question") || !Log::append(sample,"assistant","test answer"))
                return done(false);
            const auto page=juce::JSON::parse(R"({"data":[{"id":"turn","startedAt":10,"status":"completed","items":[{"type":"userMessage","content":[{"type":"text","text":"hello"},{"type":"image","url":"excluded"}]},{"type":"reasoning","text":"excluded"},{"type":"agentMessage","phase":"commentary","text":"excluded"},{"type":"agentMessage","phase":"final_answer","text":"visible answer"}]}]})");
            backend::LinkedChatHistory history;
            if (!history.merge(page,sample,false) || history.transcript().size()!=4
                || history.context().contains("excluded") || !history.context().contains("visible answer")
                || !history.context().contains("test answer")) return done(false);
            std::cout<<"shared_filter=pass"<<std::endl;
            panel->setSuggestedThread(sample);
            panel->onListThreads=[&] { panel->setThreadChoices({{sample,juce::String::fromUTF8("示例 · 原生轨调音")}}); };
            bool picked=false;
            panel->onLinkThread=[&](const juce::String& value){ picked=value==sample; };
            button("aiChat.link.open")->onClick();
            snapshot("link.png");
            button("aiChat.link.suggested")->onClick();
            button("aiChat.link.confirm")->onClick();
            if (!picked) return done(false);
            picked=false;
            text("aiChat.link.id")->setText("codex://threads/"+sample,false);
            button("aiChat.link.confirm")->onClick();
            if (!picked) return done(false);
            panel->setLinkedThread(sample,juce::String::fromUTF8("示例 · 原生轨调音"));
            panel->setOlderAvailable(true);
            panel->replaceTranscript({{"desktop_user",juce::String::fromUTF8("选中的音只改响度，保留原来的颤音。")},
                                      {"desktop_assistant",juce::String::fromUTF8("可以先对比调整前后的效果。")},
                                      {"user",juce::String::fromUTF8("那就先生成试听。")}});
            snapshot("linked.png");
            return done(!panel->linkPageVisible() && !text("aiChat.history")->isEmpty());
        }
        auto status=window.liveMcpStatus();
        if ((int)status["track_count"]!=0 || (int)status["bpm"]!=120 || status["project_path"].toString().isNotEmpty())
            return done(false);
        send("请用 editor_status 查询空白测试工程，再调用 set_tempo 把 BPM 改为 117。直接发起侧栏确认，完成后只回复结果。");
        startTimer(100);
    }
    void send(const char* prompt)
    {
        auto* input=text("aiChat.input");
        input->setText(juce::String::fromUTF8(prompt),false);
        input->onReturnKey();
    }
    void timerCallback() override
    {
        if (++ticks > 2700) return done(false);
        if (sourceId.isNotEmpty()) return checkSharedChat();
        const auto bpm = (int)window.liveMcpStatus()["bpm"];
        if (button("aiChat.approve")->isVisible())
        {
            const auto description = text("aiChat.summary")->getText();
            std::cout << description << std::endl;
            if (stage == 3 && !approvedAll && description.contains("set_pitch_curve"))
            {
                approvedAll = true;
                switchAll(true);
                return;
            }
            if (stage == 5 && bpm == 119 && description.contains("121"))
            {
                button("aiChat.reject")->onClick();
                std::cout << "allow_all_revoke=pass" << std::endl;
                return done((int)window.liveMcpStatus()["bpm"] == 119 && !panel->allowsAll());
            }
            if (stage!=0 || bpm!=120 || confirmed || !description.contains("117")) return done(false);
            snapshot("confirm.png");
            confirmed = true;
            button("aiChat.approve")->onClick();
        }
        if (button("aiChat.stop")->isVisible()) return;
        auto history = text("aiChat.history")->getText();
        std::cout << history << std::endl;
        if (!confirmed || (stage < 2 && bpm!=117)) return done(false);
        if (stage++==0)
        {
            send("再次查询 editor_status，回复当前的数字，不要修改。");
            return;
        }
        if (stage == 2)
        {
            snapshot("answered.png");
            if (!history.fromLastOccurrenceOf("Codex",false,false).contains("117")) return done(false);
            button("aiChat.new")->onClick();
            if (!text("aiChat.history")->isEmpty()) return done(false);
            TrackData track; track.id="score"; track.name="Score"; track.compose=true;
            ClipData clip; clip.id="phrase"; clip.durationSeconds=1.2;
            NoteData note; note.id="first"; note.label="la"; note.durationSeconds=.5; note.midiNote=62;
            note.contour={{0,0,0,true},{.5,0,0,true}};
            clip.notes.push_back(note);
            note.id="second"; note.startSeconds=.5; clip.notes.push_back(note);
            track.clips={clip};
            ProjectData data; data.tracks={track};
            window.diagnosticProject().resetDocument(data);
            window.diagnosticProject().dispatchPendingMessages();
            window.diagnosticRefreshControls();
            window.diagnosticSelectNotes({"first"});
            if ((int)window.liveMcpStatus()["selected_note_count"]!=1) return done(false);
            button("aiChat.autoTune")->setToggleState(true,juce::dontSendNotification);
            send("先查询 editor_selection。用 native_tuning_preview 把已选音符的线性 gain 设为 0.77，然后用 native_tuning_commit 直接应用，不试听。仅回复是否成功。");
            return;
        }
        const auto snapshotData = window.diagnosticProject().readSnapshot();
        const auto& notes = snapshotData->tracks.front().clips.front().notes;
        if (notes.size()!=2) return done(false);
        if (stage == 3) std::cout << "one-turn " << notes[0].gain << " " << notes[1].gain << std::endl;
        const bool ok = std::abs(notes[0].gain-.77)<.0001 && std::abs(notes[1].gain-1.)<.0001;
        if (!ok || button("aiChat.autoTune")->getToggleState()) return done(false);
        if (stage == 3)
        {
            send("请依次调用两次 set_pitch_curve。给 first 画恒定 MIDI 63，再给 second 画恒定 MIDI 64。两条线都覆盖该音符全长，分别用两个端点。完成后简短报告结果。");
            return;
        }
        if (!approvedAll || !panel->allowsAll()) return done(false);
        if (stage == 4)
        {
            for (std::size_t index = 0; index < notes.size(); ++index)
            {
                const auto& curve = notes[index].contour;
                const double expected = index == 0 ? 100.0 : 200.0;
                if (curve.size()<2 || std::abs(curve.front().timeSeconds)>0.0001
                    || std::abs(curve.back().timeSeconds - notes[index].durationSeconds)>0.0001) return done(false);
                for (const auto& point : curve)
                    if (!point.hasManualTarget || std::abs(point.manualTargetCents - expected)>0.01)
                        return done(false);
                std::cout << "curve_samples[" << index << "]=" << curve.size() << std::endl;
            }
            std::cout << "allow_all_two_curves=pass" << std::endl;
            send("用 set_tempo 把工程 BPM 设为 119，只回复结果。");
            return;
        }
        if (stage!=5 || bpm!=119) return done(false);
        std::cout << "allow_all_next_turn=pass" << std::endl;
        switchAll(false);
        send("用 set_tempo 把工程 BPM 设为 121，只回复结果。");
    }
    void checkSharedChat()
    {
        auto* history=text("aiChat.history");
        if (ticks>260 && stage<2) return done(false);
        if (stage==0)
        {
            if (history->isEmpty()) return;
            firstSize=history->getTotalNumChars();
            if (!text("aiChat.link.current")->getText().contains(sourceId) || text("aiChat.input")->getText()!="draft") return done(false);
            std::cout<<"desktop_chars="<<firstSize<<std::endl;
            if (button("aiChat.link.older")->isVisible()) button("aiChat.link.older")->onClick();
            else firstSize=0;
            ++stage;
        }
        else if (stage==1)
        {
            if (history->getTotalNumChars()<=firstSize) return;
            if (text("aiChat.input")->getText()!="draft") return done(false);
            std::cout<<"after_page_chars="<<history->getTotalNumChars()<<std::endl;
            verifyUnlink();
        }
    }
    void verifyUnlink()
    {
        button("aiChat.link.open")->onClick();
        if (!panel->linkPageVisible()) return done(false);
        button("aiChat.link.unlink")->onClick();
        done(!panel->linkPageVisible() && text("aiChat.history")->isEmpty()
              && juce::JSON::parse(out.getChildFile("HachiShifter/AI/linked-chat.json"))["linked"].toString().isEmpty());
    }
    void done(bool ok)
    {
        stopTimer();
        std::cout << "sidebar=" << (ok ? "pass" : "fail") << std::endl;
        juce::MessageManager::callAsync([this,ok] { delete this; completeCommand(ok?0:4); });
    }
};
}
