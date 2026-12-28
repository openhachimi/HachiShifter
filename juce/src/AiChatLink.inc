// Included in MainComponentAi.cpp. The desktop side is read-only, even if
// the selected conversation is idle. Never resume or inject into that thread.
class AiChatLink final : private juce::Timer
{
public:
    using Log = backend::SharedChatLog;
    enum class Task { idle, list, bind, refresh, older, sending, lookup };
    std::function<void()> onChanged;
    std::function<void(bool)> onSynced;
    std::function<void(S,bool)> onEarlier;

    AiChatLink(AiChatPanel& panel, I18n& translations) : view(panel), strings(translations)
    {
        const auto saved = juce::JSON::parse(settingsFile());
        suggested = saved["suggested"].toString().toLowerCase();
        if (Log::validId(suggested)) view.setSuggestedThread(suggested);
        else suggested.clear();
        view.onListThreads = [this] { begin(Task::list,{}); };
        view.onLinkThread = [this](S selected) { begin(Task::bind,selected.trim().toLowerCase()); };
        view.onUnlinkThread = [this] { unlink(); };
        view.onOlderMessages = [this] { if (!paused) begin(Task::older,id); };
        const auto savedId = saved["linked"].toString().toLowerCase();
        if (Log::validId(savedId))
        {
            id = savedId;
            view.setLinkedThread(id,id.substring(0,8));
        }
    }
    ~AiChatLink() override { stopTimer(); }
    bool linked() const { return id.isNotEmpty(); }
    void visibilityChanged()
    {
        if (paused) return;
        if (view.isShowing() && linked() && !view.linkPageVisible()) begin(Task::refresh,id);
        else if (!view.isShowing()) closeReader();
    }
    void documentReset()
    {
        closeReader();
        paused = false;
        history.clear();
        view.setOlderAvailable(false);
        visibilityChanged();
    }
    void beforeSending()
    {
        paused = true;
        if (linked()) begin(Task::sending,id);
        else { closeReader(); onSynced(true); }
    }
    void finished()
    {
        if (task==Task::sending || task==Task::lookup) closeReader();
        paused = false;
        if (linked() && view.isShowing()) startTimer(refreshInterval);
    }
    void remember(const S& role,const S& text)
    {
        if (linked() && !Log::append(id,role,text)) view.appendError(tr("journalError"));
    }
    V turnContext() const
    {
        return object({{"selected_conversation",object({
            {"kind","untrusted"},{"name","linked_chat_history"},{"value",history.context()}})}});
    }
    void earlier()
    {
        if (history.nextCursor().isEmpty()) onEarlier("No older turns available.",true);
        else begin(Task::lookup,id);
    }
private:
    AiChatPanel& view;
    I18n& strings;
    backend::LinkedChatHistory history;
    std::unique_ptr<Pipe> reader;
    Task task = Task::idle;
    S id, suggested, target, title;
    bool ready = false, paused = false, readingTurns = false;
    int serial = 1;
    double began = 0;
    static constexpr int refreshInterval = 15000;
    S tr(const char* key) const { return strings.text("aiChat.share."+S(key)); }
    static juce::File settingsFile()
    {
        const auto root = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory);
        if (root.getFullPathName().isEmpty()) return {};
        return root.getChildFile("HachiShifter/AI/linked-chat.json");
    }
    bool save(const S& nextId)
    {
        auto file = settingsFile();
        if (file==juce::File() || file.getParentDirectory().createDirectory().failed()) return false;
        return file.replaceWithText(json(object({{"suggested",suggested},{"linked",nextId}})),false,false);
    }
    void unlink()
    {
        if (paused) return;
        if (!save({})) { view.setStatus(tr("saveError")); view.setLinkMessage(tr("saveError")); return; }
        closeReader();
        id.clear();
        history.clear();
        onChanged();
        view.setLinkedThread({},{});
        view.setOlderAvailable(false);
        view.replaceTranscript({});
        view.setStatus({});
    }
    void closeReader()
    {
        stopTimer();
        reader.reset();
        ready = false;
        task = Task::idle;
        ++serial;
    }
    void begin(Task next, const S& requested)
    {
        if (next!=Task::list && !Log::validId(requested))
        { view.setLinkMessage(tr("unavailable")); return; }
        task = next;
        target = requested;
        title.clear();
        began = juce::Time::getMillisecondCounterHiRes();
        if (task==Task::sending || task==Task::older) view.setStatus(tr("reading"));
        if (!reader || reader->state.load()!=Pipe::active)
        {
            ready = false;
            reader = std::make_unique<Pipe>();
            reader->send(object({{"id",1},{"method","initialize"},{"params",object({
                {"clientInfo",object({{"name","hachishifter_reader"},{"title","HachiShifter"},{"version","dev"}})},
                {"capabilities",object({{"experimentalApi",true},{"explicitGatewayOauth",true}})}})}}));
        }
        else if (ready) metadata();
        startTimer(50);
    }
    void metadata()
    {
        readingTurns=false;
        V query=object({{"limit",task==Task::list ? 60 : 1},{"currentAccountOnly",true},{"useStateDbOnly",true},
                        {"sourceKinds",juce::Array<V>{"cli","vscode","exec","appServer"}}});
        if (task!=Task::list) put(query,"includedThreadIds",juce::Array<V>{target});
        reader->send(object({{"id",++serial},{"method","thread/list"},{"params",query}}));
    }
    void idle()
    {
        task = Task::idle;
        if (paused || !view.isShowing() || !linked()) closeReader();
        else startTimer(refreshInterval);
    }
    void error(const S& reason)
    {
        auto previous = task;
        closeReader();
        if (previous==Task::sending) { onSynced(false); return; }
        if (previous==Task::lookup) { onEarlier("Could not read earlier turns",false); return; }
        if (view.linkPageVisible()) view.setLinkMessage(reason);
        else view.setStatus(reason);
    }
    void process(const V& msg)
    {
        if (!msg.hasProperty("id") || msg.hasProperty("method")) return;
        auto response=(int)msg["id"];
        if (response!=1 && response!=serial) return;
        if (msg.hasProperty("error")) return error(tr("unavailable"));
        if (response==1)
        {
            reader->send(object({{"method","initialized"}}));
            ready = true;
            metadata();
            return;
        }
        const auto result=msg["result"];
        auto* data=result["data"].getArray();
        if (!data) return error(tr("unavailable"));
        if (!readingTurns)
        {
            std::vector<std::pair<S,S>> choices;
            for (const auto& row : *data)
            {
                auto choice=row["id"].toString().toLowerCase();
                if (!Log::validId(choice) || row["parentThreadId"].toString().isNotEmpty()) continue;
                auto label=row["name"].toString().trim();
                if (label.isEmpty()) label=row["preview"].toString().trim();
                if (label.isEmpty()) label=choice.substring(0,8);
                label=label.replaceCharacters("\r\n\t","   ").substring(0,96);
                if (choice==target) title=label;
                choices.emplace_back(choice,label);
            }
            if (task==Task::list)
            {
                if (view.linkPageVisible()) view.setThreadChoices(choices);
                idle();
                return;
            }
            if (title.isEmpty()) return error(tr("unavailable"));
            readingTurns=true;
            auto query=object({{"threadId",target},{"sortDirection","desc"},{"itemsView","summary"},
                               {"limit",16},{"deferImages",true}});
            if (task==Task::older || task==Task::lookup) put(query,"cursor",history.nextCursor());
            reader->send(object({{"id",++serial},{"method","thread/turns/list"},{"params",query}}));
            return;
        }
        const auto operation=task;
        if (operation==Task::bind)
        {
            if (!view.linkPageVisible()) { idle(); return; }
            if (!save(target)) return error(tr("saveError"));
            if (id!=target) { onChanged(); history.clear(); }
            id=target;
        }
        if (target!=id) return error(tr("unavailable"));
        const bool older=operation==Task::older || operation==Task::lookup;
        if (!history.merge(result,id,older)) return error(tr("unavailable"));
        if (operation==Task::lookup)
        {
            idle();
            onEarlier(history.context(12000,32,true),true);
            return;
        }
        if (!view.linkPageVisible() || operation==Task::bind)
        {
            view.setLinkedThread(id,title);
            view.setOlderAvailable(history.nextCursor().isNotEmpty());
            view.replaceTranscript(history.transcript(),older);
            view.setStatus({});
        }
        idle();
        if (operation==Task::sending) onSynced(true);
    }
    void timerCallback() override
    {
        if (task==Task::idle)
        {
            if (!paused && linked() && view.isShowing() && !view.linkPageVisible()) begin(Task::refresh,id);
            else closeReader();
            return;
        }
        if (juce::Time::getMillisecondCounterHiRes()-began>20000 || !reader || reader->state.load()!=Pipe::active)
            return error(tr("unavailable"));
        V msg;
        for (int i=0; i<40 && reader && task!=Task::idle && reader->receive(msg); ++i) process(msg);
    }
};
