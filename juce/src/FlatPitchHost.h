#pragma once
#include "ProjectModel.h"
#include "backend/UtauRenderer.h"
#include <juce_events/juce_events.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <functional>
#include <set>
#include <vector>
#if JUCE_WINDOWS
 #include <process.h>
#endif

namespace hachi::flatpitch
{
struct Focus
{
    juce::String track;
    std::vector<juce::String> selection;
    bool busy = false;
};

inline juce::var message(const char* kind, const juce::String& error = {})
{
    juce::var v(new juce::DynamicObject());
    v.getDynamicObject()->setProperty("kind",kind);
    if(error.isNotEmpty()) v.getDynamicObject()->setProperty("error",error);
    return v;
}

inline juce::var failure(const juce::String& reason) {return message("error",reason);}

// All methods run on the editor thread. The child receives only note data, never
// project handles or file paths. Indices and targets remain owned by the host.
class Exchange
{
public:
    using GetFocus = std::function<Focus()>;
    Exchange(ProjectModel& model, GetFocus get) : project(model), focus(std::move(get)), document(model.documentIdentity()) {}
    bool sameDocument() const {return document==project.documentIdentity();}
    bool current() const
    {
        if(ticket.isEmpty() || !sameDocument() || revision!=project.revisionNumber())return false;
        const auto now=focus();
        return !now.busy && now.track==trackId && now.selection==selection;
    }

    juce::var request(const juce::var& input)
    {
        if(!input.isObject())return failure("invalid");
        if(!sameDocument())return failure("document");
        auto op=input["op"].toString();
        if(op=="capture")return capture(input["scope"].toString());
        if(op=="apply")return apply(input);
        if(op=="ping")return message(ticket.isNotEmpty() && !current() ? "stale" : "alive");
        return failure("invalid");
    }

private:
    struct Row
    {
        juce::String id, label;
        double start=0, duration=0;
        float midi=0;
        bool selected=false, target=false;
        int count=0;
    };
    ProjectModel& project;
    GetFocus focus;
    const std::uint64_t document;
    std::uint64_t revision=0;
    juce::String ticket,trackId;
    std::vector<juce::String> selection;
    std::vector<Row> rows;
    int expectedPoints=0, targets=0;
    juce::var capture(const juce::String& requested)
    {
        ticket.clear();rows.clear();targets=expectedPoints=0;
        if(requested!="auto" && requested!="selection" && requested!="track")return failure("invalid");
        auto now=focus();
        if(now.busy)return failure("busy");
        trackId=now.track;selection=now.selection;
        revision=project.revisionNumber();
        const auto data=project.readSnapshot();
        if(!data || trackId.isEmpty())return failure("noTrack");
        const auto& tracks=data->tracks;
        const auto it=std::find_if(tracks.begin(),tracks.end(),[&](const auto& t){return t.id==trackId;});
        if(it==tracks.end())return failure("noTrack");
        const auto& track=*it;
        if(!track.compose || track.accompaniment || track.scoreReferenceOnly || trackIsSpeech(track))return failure("readOnly");
        if(trackIsDiffSinger(track) || (trackUsesSingerPitchOffset(track) && !trackUsesUtauPitchPlan(track)))return failure("singer");
        const bool utau=trackUsesVoicebankSynthesis(track);
        const bool selectionOnly=requested=="selection" || (requested=="auto" && !selection.empty());
        if(selectionOnly && selection.empty())return failure("noSelection");
        const std::set<juce::String> wanted(selection.begin(),selection.end());
        std::set<juce::String> seen;
        int chosen=0,ignored=0,found=0;
        for(const auto& clip:track.clips)for(const auto& note:clip.notes)
        {
            const auto selected=wanted.count(note.id)>0;
            if(selected)++found;
            // A UTAU rest can still carry a score pitch. Omit it from both
            // prediction context and the write set, without closing the gap.
            if(note.nativeUnpitched || (utau && backend::isRestLyric(note.label)))
            {
                if(selected || !selectionOnly)++ignored;
                continue;
            }
            if(note.id.isEmpty() || !seen.insert(note.id).second)return failure("ambiguous");
            if(rows.size()>=16000)return failure("large");
            const double start=clip.startSeconds+note.startSeconds;
            const double duration=note.durationSeconds;
            if(!std::isfinite(start) || !std::isfinite(duration) || !std::isfinite(note.midiNote) ||
                start < -1.e-7 || duration <=0. || duration>3600. || note.midiNote<0 || note.midiNote>127)
                return failure("range");
            const int count=1+static_cast<int>(std::ceil(duration*200.-1.e-7));
            if(selected)++chosen;
            const bool target=!selectionOnly || selected;
            if(target)
            {
                if(duration<.004999999 || duration>50.)return failure("length");
                if(++targets>5000 || (expectedPoints+=count)>360000)return failure("large");
            }
            rows.push_back({note.id,note.label.trim().substring(0,32),std::max(0.,start),duration,
                            static_cast<float>(note.midiNote),selected,target,count});
        }
        if(selectionOnly && found!=static_cast<int>(wanted.size()))return failure("multiTrack");
        if(!targets)return failure(selectionOnly ? "noPitchedSelection" : "noNotes");
        std::stable_sort(rows.begin(),rows.end(),[](const Row& a,const Row& b){return a.start<b.start;});
        // Give every capture a fresh write capability. Any later capture revokes this one.
        ticket=juce::Uuid().toString();
        if(!current()){ticket.clear();return failure("stale");}
        auto output=message("score");
        auto* obj=output.getDynamicObject();
        obj->setProperty("ticket",ticket);
        obj->setProperty("track",track.name);
        obj->setProperty("mode",trackUsesVoicebankSynthesis(track) ? "UTAU" : "Native");
        obj->setProperty("scope",selectionOnly ? "selection" : "track");
        obj->setProperty("targets",targets);
        obj->setProperty("selected",chosen);
        obj->setProperty("skipped",ignored);
        obj->setProperty("points",expectedPoints);
        juce::Array<juce::var> notes;
        notes.ensureStorageAllocated(static_cast<int>(rows.size()));
        for(const auto& r:rows)
        {
            juce::var item(new juce::DynamicObject());
            auto* n=item.getDynamicObject();
            n->setProperty("start",r.start);n->setProperty("duration",r.duration);
            n->setProperty("midi",r.midi);n->setProperty("label",r.label);
            // Pass a deterministic variation key, not the project note ID or its track index.
            n->setProperty("variationKey",r.id.hashCode());
            n->setProperty("target",r.target);n->setProperty("count",r.count);
            notes.add(std::move(item));
        }
        obj->setProperty("notes",juce::var(std::move(notes)));
        return output;
    }
    juce::var apply(const juce::var& input)
    {
        if(ticket.isEmpty() || input["ticket"].toString()!=ticket || !current())return failure("stale");
        if(!input["confirmed"].isBool() || !static_cast<bool>(input["confirmed"]))return failure("unconfirmed");
        if(!input["midi"].isString())return failure("invalid");
        const auto text=input["midi"].toString();
        const auto size=static_cast<size_t>(expectedPoints)*sizeof(float);
        if(text.length()!=static_cast<int>((size+2)/3*4))return failure("invalid");
        juce::MemoryOutputStream packed(size);
        if(!juce::Base64::convertFromBase64(packed,text) || packed.getDataSize()!=size)return failure("invalid");
        const auto* ptr=static_cast<const unsigned char*>(packed.getData());
        std::vector<ProjectModel::PointCurveEdit> edits;
        edits.reserve(static_cast<size_t>(targets));
        const auto snapshot=project.readSnapshot();
        if (!snapshot) return failure("stale");
        const auto owner=std::find_if(snapshot->tracks.begin(),snapshot->tracks.end(),[&](const auto& t){return t.id==trackId;});
        if(owner==snapshot->tracks.end())return failure("stale");
        const bool native=trackShowsAllNativeRegions(*owner);
        for(const auto& r:rows)if(r.target)
        {
            auto& edit=edits.emplace_back();
            edit.kind=ProjectModel::PointCurveEdit::pitch;
            edit.noteId=r.id;
            edit.storePitchControlPoints=false;
            edit.authorPitchSupport=false;
            edit.userAuthored=native;
            edit.replaceNativeTarget=native;
            edit.pitchPoints.reserve(static_cast<size_t>(r.count));
            for(int j=0;j<r.count;++j)
            {
                float m;
                std::memcpy(&m,ptr,sizeof(m));ptr+=sizeof(m);
                if(!std::isfinite(m) || m<0 || m>127)return failure("invalid");
                auto& point=edit.pitchPoints.emplace_back();
                point.timeSeconds=j==r.count-1 ? r.duration : j*.005;
                point.targetMidi=m;
                if (native) point.shape=PitchCurveShape::linear;
            }
        }
        if(!current())return failure("stale");
        ticket.clear();
        juce::String error;
        if(!project.setPointCurves(std::move(edits),revision,&error))
            return failure(error.isEmpty() ? "unchanged" : "rejected");
        auto response=message("applied");
        response.getDynamicObject()->setProperty("targets",targets);
        return response;
    }
};

// The editor initiates the channel. One plugin process is owned by one document.
// Pipe I/O, JSON decoding and encoding never run in the paint or audio callback.
class Channel final : private juce::Thread, private juce::Timer
{
public:
    Channel(ProjectModel& model, Exchange::GetFocus focus, std::function<void()> onError)
        : juce::Thread("FlatPitch IPC"), exchange(model,std::move(focus)), report(std::move(onError)) {}
    ~Channel() override
    {
        stopTimer();
        signalThreadShouldExit();
        wake.signal();
        pipe.close();
        stopThread(-1);
        if(process.isRunning() && !process.waitForProcessToFinish(200))process.kill();
    }
    bool showAgain()
    {
        if(!exchange.sameDocument() || !process.isRunning() || !isThreadRunning())return false;
        needsFocus=true;
        return true;
    }
    bool start()
    {
       #if JUCE_WINDOWS
        const auto root=juce::File::getSpecialLocation(juce::File::currentExecutableFile)
            .getParentDirectory().getChildFile("plugins/flatpitch");
        const auto file=root.getChildFile("flatpitch.json");
        const auto exe=root.getChildFile("FlatPitch.Hachi.exe");
        if(!file.existsAsFile() || file.getSize()>65536 || !exe.existsAsFile())return false;
        const auto info=juce::JSON::parse(file);
        if(!info.isObject() || int(info["schema"])!=1 || info["protocol"].toString()!="hachi-flatpitch-v1"
           || info["executable"].toString()!=exe.getFileName())return false;
        pipeName="HachiFlatPitch-"+juce::Uuid().toString();
        if(!process.start(juce::StringArray{exe.getFullPathName(),"--hachi-pipe",pipeName,
                  "--editor-pid",juce::String(_getpid())},0))return false;
        if(!startThread())return false;
        startTimer(45);
        return true;
       #else
        return false;
       #endif
    }
private:
    Exchange exchange;
    std::function<void()> report;
    juce::NamedPipe pipe;
    juce::String pipeName;
    juce::ChildProcess process;
    juce::CriticalSection lock;
    juce::WaitableEvent wake;
    juce::var incoming,reply;
    bool pending=false,needsFocus=false,handshake=false;
    void timerCallback() override
    {
        if(!process.isRunning() || !isThreadRunning())
        {
            stopTimer();
            signalThreadShouldExit();
            wake.signal();
            pipe.close();
            if(!handshake && report)report();
            return;
        }
        juce::var job;
        {
            const juce::ScopedLock hold(lock);
            if(!pending)return;
            pending=false;
            job=std::move(incoming);
        }
        handshake=true;
        auto result=exchange.request(job);
        if(needsFocus){result.getDynamicObject()->setProperty("focus",true);needsFocus=false;}
        {
            const juce::ScopedLock hold(lock);
            reply=std::move(result);
        }
        wake.signal();
    }
    bool readFully(void* dest, int count, bool initial)
    {
        auto* bytes=static_cast<char*>(dest);
        while(count>0 && !threadShouldExit())
        {
            const int n=pipe.read(bytes,count,initial ? 25000 : 12000);
            if(n<=0)return false;
            count-=n;bytes+=n;
        }
        return count==0;
    }
    void run() override
    {
        // Windows openExisting() tries for 200 ms. Do not block the editor on
        // cold start of the out-of-process UI or race the server's creation.
        const auto deadline=juce::Time::getMillisecondCounterHiRes()+25000.;
        while(!threadShouldExit() && !pipe.openExisting(pipeName))
        {
            if(juce::Time::getMillisecondCounterHiRes()>deadline)return;
            wait(25);
        }
        bool first=true;
        while(!threadShouldExit())
        {
            std::uint32_t size=0;
            if(!readFully(&size,4,first) || size==0 || size>2400000)break;
            first=false;
            juce::MemoryBlock bytes(size);
            if(!readFully(bytes.getData(),static_cast<int>(size),false))break;
            const auto json=juce::String::fromUTF8(static_cast<const char*>(bytes.getData()),static_cast<int>(size));
            auto request=juce::JSON::parse(json);
            if(!request.isObject())break;
            {
                const juce::ScopedLock hold(lock);incoming=std::move(request);pending=true;
            }
            wake.wait(-1);
            if(threadShouldExit())break;
            juce::var response;
            {
                const juce::ScopedLock hold(lock);response=std::move(reply);
            }
            const auto out=juce::JSON::toString(response,true,15);
            size=static_cast<std::uint32_t>(out.getNumBytesAsUTF8());
            if(pipe.write(&size,4,5000)!=4 || pipe.write(out.toRawUTF8(),static_cast<int>(size),5000)!=static_cast<int>(size))break;
        }
    }
};

// JUCE popup handlers copy the action before invoking it. The shared slot keeps
// one controller even when the caller invokes a temporary copy of the function.
inline std::function<void()> makeAction(ProjectModel& model, Exchange::GetFocus get, std::function<void()> onError)
{
    auto slot=std::make_shared<std::unique_ptr<Channel>>();
    return [slot,&model,get=std::move(get),onError=std::move(onError)]
    {
        if(*slot && (*slot)->showAgain())return;
        slot->reset();
        auto channel=std::make_unique<Channel>(model,get,onError);
        if(channel->start())*slot=std::move(channel);
        else if(onError)onError();
    };
}
}
