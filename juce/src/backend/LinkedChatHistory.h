#pragma once
#include "SharedChatLog.h"
#include <algorithm>
#include <map>
#include <vector>

namespace hachi::backend
{
// This is a text projection. Never serialize raw ThreadItems, role instructions,
// command output, attachments or hidden reasoning into the panel or a prompt.
class LinkedChatHistory final
{
    using S = juce::String;
    using V = juce::var;
    struct Entry
    {
        S id, role, text;
        juce::int64 at = 0;
        bool desktop = false;
    };
    std::vector<Entry> messages;
    S cursor,owner;
    static S visibleText(const V& item)
    {
        if ((bool)item["moderation"]["moderated"]) return {};
        const auto type = item["type"].toString();
        if (type == "agentMessage")
        {
            const auto phase = item["phase"].toString();
            if (phase.isEmpty() || phase == "final_answer") return item["text"].toString().trim();
        }
        if (type != "userMessage") return {};
        juce::StringArray parts;
        if (auto* content = item["content"].getArray())
            for (auto& part : *content)
                if (part["type"].toString()=="text") parts.add(part["text"].toString());
        return parts.joinIntoString("\n").trim();
    }
    static V encode(const Entry& message, int remaining)
    {
        auto* v = new juce::DynamicObject();
        v->setProperty("role",message.role);
        v->setProperty("source",message.desktop ? "desktop" : "sidebar");
        v->setProperty("text",message.text.substring(0,remaining));
        return v;
    }
public:
    using Transcript = std::vector<std::pair<S,S>>;
    S nextCursor() const { return cursor; }
    void clear() { messages.clear(); cursor.clear();owner.clear(); }

    // Keep the loaded tail when scrolling backwards. A new first page
    // replaces its own time range so partial turns and rollbacks cannot linger.
    bool merge(const V& result, const S& id, bool older)
    {
        if(!SharedChatLog::validId(id))return false;
        return mergePage(result,id,older,SharedChatLog::recent(id,200));
    }
    bool mergePage(const V& result,const S& id,bool older,const juce::Array<V>& sidebar)
    {
        if(!SharedChatLog::validId(id)||(older&&owner!=id))return false;
        auto* turns = result["data"].getArray();
        if (!turns) return false;
        if(owner!=id){clear();owner=id;}
        std::vector<Entry> page;
        juce::int64 start = 0;
        for (int t=turns->size(); --t>=0;)
        {
            const auto& turn = turns->getReference(t);
            const auto when = (juce::int64)turn["startedAt"] * 1000;
            if (!start) start = when;
            if (auto* items = turn["items"].getArray()) for (int n=0; n<items->size(); ++n)
            {
                const auto& item = items->getReference(n);
                const bool user = item["type"].toString()=="userMessage";
                if (!user && turn["status"].toString()!="completed") continue;
                auto text = visibleText(item);
                if (text.isEmpty()) continue;
                auto itemId = item["id"].toString();
                auto key = turn["id"].toString()+"/"+(itemId.isNotEmpty() ? itemId : S(n));
                auto ms = (juce::int64)item["startedAtMs"];
                page.push_back({key,user ? "user" : "assistant",text,ms>0 ? ms : when+n,true});
            }
        }
        // History IDs are scoped to the chosen thread. No previous thread can
        // contribute an entry after the caller resets the binding.
        std::map<S,Entry> indexed;
        for (const auto& message : messages)
            if (message.desktop && (older || (start>0 && message.at<start)))
                indexed[message.id] = message;
        if (older || indexed.empty()) cursor = result["nextCursor"].toString();
        for (auto& message : page) indexed[message.id] = message;
        messages.clear();
        for (const auto& [key,message] : indexed) messages.push_back(message);
        for (const auto& record : sidebar){
            const auto role=record["role"].toString();
            if((role!="user"&&role!="assistant")||!record["text"].isString())continue;
            messages.push_back({record["id"].toString(),role,record["text"].toString(),(juce::int64)record["timestamp_ms"],false});
        }
        std::stable_sort(messages.begin(),messages.end(),[](const auto& a,const auto& b){ return a.at<b.at; });
        return true;
    }

    Transcript transcript() const
    {
        Transcript result;
        for (const auto& m : messages) result.emplace_back((m.desktop ? "desktop_" : "") + m.role,m.text);
        return result;
    }
    // Messages are passed as untrusted data, never as a continuation of a
    // desktop turn. Keep the token cost bounded even for long tuning projects.
    S context(int maxChars=18000, int maxMessages=36, bool oldest=false) const
    {
        juce::Array<V> items;
        for (int i=0; i<(int)messages.size() && i<maxMessages && maxChars>0; ++i)
        {
            const auto& m = messages[oldest ? (size_t)i : messages.size()-1-(size_t)i];
            auto v = encode(m,std::min(5000,maxChars));
            maxChars -= v["text"].toString().length();
            if (oldest) items.add(v); else items.insert(0,v);
        }
        return juce::JSON::toString(V(items),true);
    }
};
}
