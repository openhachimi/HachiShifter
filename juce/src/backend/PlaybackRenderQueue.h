#pragma once
#include "PlaybackRenderPriority.h"
#include <juce_core/juce_core.h>
#include <atomic>
#include <condition_variable>
#include <functional>
#include <memory>
#include <thread>
#include <unordered_set>
#include <unordered_map>
#include <map>
#include <cstdio>
#include <tuple>

namespace hachi::backend
{
struct RenderSchedule
{
    std::string key;
    double startSeconds = std::numeric_limits<double>::quiet_NaN();
    double endSeconds = std::numeric_limits<double>::quiet_NaN();
    std::function<void()> discarded;
    // One track's absolute support union. Never split a logical source job.
    std::string phraseTrack;
    double phraseBegin=0.,phraseEnd=0.;
};

// Use scheduled physical support, not an RMS gate, note velocity or a UV
// mask. A VC, breath, explicit rest owner or spanning connection bridges a
// gap. Cached owners are included by the host even if they need no new job.
class SilentPhrasePlan
{
public:
    using Span=std::pair<double,double>;
    explicit SilentPhrasePlan(std::vector<Span> spans,double silence=.15)
    {
        for(const auto& [a,b]:spans)if(!std::isfinite(a)||!std::isfinite(b)||b<a)return;
        std::sort(spans.begin(),spans.end());
        for(const auto& s:spans)
            if(ranges.empty()||s.first-ranges.back().second>=silence)ranges.push_back(s);
            else ranges.back().second=std::max(ranges.back().second,s.second);
    }
    RenderSchedule tag(RenderSchedule job,const std::string& track)const
    {
        auto it=std::upper_bound(ranges.begin(),ranges.end(),job.startSeconds+1.e-8,[](double t,const Span& s){return t<s.first;});
        if(it!=ranges.begin()&&job.endSeconds<=std::prev(it)->second+1.e-8)
        {job.phraseTrack=track;job.phraseBegin=std::prev(it)->first;job.phraseEnd=std::prev(it)->second;}
        return job;
    }
    std::vector<Span> ranges;
};

// Serial engines must wait in the priority queue, not occupy every worker
// while waiting for the engine's own mutex. DS retains each complete request.
enum class RenderLane { parallel, classicUtau, diffSinger, llsm, neural, nativeNsf };

class PlaybackRenderQueue
{
public:
    explicit PlaybackRenderQueue(int workerCount)
    {
        for (int i = 0; i < std::max(1, workerCount); ++i)
            workers.emplace_back([this] { run(); });
    }
    ~PlaybackRenderQueue()
    {
        cancelAll();
        { const std::scoped_lock lock(mutex); stopping = true; }
        changed.notify_all();
        for (auto& worker : workers) worker.join();
    }
    PlaybackRenderQueue(const PlaybackRenderQueue&) = delete;
    PlaybackRenderQueue& operator=(const PlaybackRenderQueue&) = delete;

    // Safe on the audio callback: no queue lock, sorting, allocations or wakeup.
    void setPosition(double seconds) noexcept
    { clock->store(std::isfinite(seconds) ? std::max(0.0, seconds) : 0.0, std::memory_order_relaxed); }
    std::shared_ptr<const std::atomic<double>> positionClock() const { return clock; }

    void beginUpdate()
    { const std::scoped_lock lock(mutex); ++updateDepth; }
    using Placements=std::unordered_map<std::string,std::vector<std::pair<double,double>>>;
    void endUpdate(const std::unordered_set<std::string>& activeKeys,Placements placements={})
    {
        std::vector<Item> removed;
        {
            const std::scoped_lock lock(mutex);
            if(!placements.empty())for(auto& item:pending){
                auto found=placements.find(item.schedule.key);
                if(found!=placements.end())item.placements=std::move(found->second);
            }
            for (auto it = pending.begin(); it != pending.end();)
                if (!it->schedule.key.empty() && !activeKeys.contains(it->schedule.key))
                { removed.push_back(std::move(*it)); it = pending.erase(it); }
                else ++it;
            // Content revisions invalidate running work too. Signal only: the
            // renderer's cancellation checks drain it without blocking the UI.
            // Seeking changes priority, not content, and never comes here.
            for (auto* item : active)
                if (!item->schedule.key.empty() && !activeKeys.contains(item->schedule.key))
                    item->job->signalJobShouldExit();
        }
        for (auto& item : removed) discard(item);
        { const std::scoped_lock lock(mutex); if (updateDepth > 0) --updateDepth; }
        changed.notify_all();
    }
    void add(std::unique_ptr<juce::ThreadPoolJob> job, RenderSchedule schedule = {},
             RenderLane lane = RenderLane::parallel)
    {
        Item item{std::move(job), std::move(schedule), lane};
        {
            const std::scoped_lock lock(mutex);
            if (!stopping && !cancelling)
            { pending.push_back(std::move(item)); if(updateDepth==0)changed.notify_one(); return; }
        }
        discard(item);
    }
    // Read-only shutdown diagnostics; never changes scheduling or ownership.
    [[nodiscard]] bool hasActiveJobs()
    { const std::scoped_lock lock(mutex); return !active.empty(); }
    void cancelAll()
    {
        std::vector<Item> removed;
        {
            std::unique_lock lock(mutex);
            cancelling = true;
            removed.swap(pending);
            for (auto* item : active) item->job->signalJobShouldExit();
            changed.notify_all();
            idle.wait(lock, [this] { return active.empty(); });
            cancelling = false;
        }
        for (auto& item : removed) discard(item);
        changed.notify_all();
    }
private:
    struct Item
    {
        std::unique_ptr<juce::ThreadPoolJob> job;
        RenderSchedule schedule;
        RenderLane lane;
        std::vector<std::pair<double,double>> placements;
    };
    static void discard(Item& item)
    { if (item.schedule.discarded) item.schedule.discarded(); }
    // Per-lane concurrency quota. GPU/vocoder lanes are limited by DEVICE
    // MEMORY, not CPU cores, so the default stays 1 for every heavy lane and
    // the behaviour is identical to the old hard exclusion. The quota is now a
    // number instead of an all-or-nothing rule so a machine that can afford it
    // (or a CPU execution provider) can actually use more than one worker:
    //   HACHI_RENDER_NEURAL_CONCURRENCY=<n>       default 1
    //   HACHI_RENDER_LLSM_CONCURRENCY=<n>         default 1
    //   HACHI_RENDER_DIFFSINGER_CONCURRENCY=<n>   default 1
    //   HACHI_RENDER_CLASSIC_UTAU_CONCURRENCY=<n> default 1
    // DirectML is NOT safe for concurrent Ort::Session runs on one device, so
    // raising the neural quota is only meaningful with a CPU/CUDA provider that
    // can open its own session; the AudioEngine still serialises per device.
    static int laneConcurrency(RenderLane lane)
    {
        const char* name = nullptr;
        switch (lane)
        {
            case RenderLane::nativeNsf:
            {
                static const int limit=[] {
                const int count=juce::SystemStats::getEnvironmentVariable("HACHI_NSF_PHRASE_WORKERS",
                    juce::SystemStats::getEnvironmentVariable("HACHI_RENDER_NEURAL_CONCURRENCY",{})).getIntValue();
                    return std::clamp(count>0?count:juce::SystemStats::getNumCpus()/4,1,4);
                }();
                return limit;
            }
            case RenderLane::neural:       name = "HACHI_RENDER_NEURAL_CONCURRENCY"; break;
            case RenderLane::llsm:         name = "HACHI_RENDER_LLSM_CONCURRENCY"; break;
            case RenderLane::diffSinger:   name = "HACHI_RENDER_DIFFSINGER_CONCURRENCY"; break;
            case RenderLane::classicUtau:  name = "HACHI_RENDER_CLASSIC_UTAU_CONCURRENCY"; break;
            default: return 0;   // 0 = unlimited; the CPU lane already scales with workers
        }
        static const std::map<juce::String, int> limits = []{
            std::map<juce::String, int> built;
            for (const char* key : {"HACHI_RENDER_NEURAL_CONCURRENCY", "HACHI_RENDER_LLSM_CONCURRENCY",
                                    "HACHI_RENDER_DIFFSINGER_CONCURRENCY",
                                    "HACHI_RENDER_CLASSIC_UTAU_CONCURRENCY"})
            {
                const auto text = juce::SystemStats::getEnvironmentVariable(key, {}).trim();
                const auto value = text.getIntValue();
                built[key] = text.isNotEmpty() && value > 0 ? juce::jlimit(1, 16, value) : 1;
            }
            return built;
        }();
        return limits.at(juce::String(name));
    }
    bool eligible(const Item& item) const
    {
        const auto limit = laneConcurrency(item.lane);
        if (limit <= 0) return true;   // CPU work scales with the worker count
        const auto running = std::count_if(active.begin(), active.end(),
            [&](const auto* other) { return other->lane == item.lane; });
        return running < limit;
    }
    void run()
    {
        for (;;)
        {
            std::optional<Item> item;
            {
                std::unique_lock lock(mutex);
                changed.wait(lock, [this]
                {
                    return stopping || (!cancelling && updateDepth == 0
                        && std::any_of(pending.begin(), pending.end(),
                            [this](const auto& work) { return eligible(work); }));
                });
                if (stopping) return;
                auto best = pending.end();
                const auto position = clock->load(std::memory_order_relaxed);
                // Fill independent silence-separated phrases first. Then steal
                // ready work within busy phrases; never repartition DSP input.
                const auto rank=[&](const Item& work){
                    const auto& s=work.schedule;
                    auto priority=playbackRenderRank(s.startSeconds,s.endSeconds,position);
                    if(!work.placements.empty()){
                        priority={3,0};
                        for(auto [a,b]:work.placements)priority=std::min(priority,playbackRenderRank(a,b,position));
                    }
                    const bool busy=!s.phraseTrack.empty()&&std::any_of(active.begin(),active.end(),[&](const auto* a){
                        return a->schedule.phraseBegin==s.phraseBegin&&a->schedule.phraseTrack==s.phraseTrack;});
                    // Protect the immediate playback neighbourhood from starvation.
                    return std::tuple{priority.first,priority.first==1&&priority.second>1.&&busy,priority.second};
                };
                for (auto it = pending.begin(); it != pending.end(); ++it)
                    if (eligible(*it) && (best == pending.end()||rank(*it)<rank(*best)))best=it;
                item.emplace(std::move(*best));
                pending.erase(best);
                active.push_back(&*item);
                static const bool trace=juce::SystemStats::getEnvironmentVariable("HACHI_RENDER_QUEUE_TRACE",{})=="1";
                if(trace)std::fprintf(stderr,"render-claim active=%zu lane=%d start=%.6f end=%.6f phrase=%.6f..%.6f\n",active.size(),int(item->lane),item->schedule.startSeconds,item->schedule.endSeconds,item->schedule.phraseBegin,item->schedule.phraseEnd);
            }
            try { item->job->runJob(); }
            catch (...) { item->job->signalJobShouldExit(); }
            if (item->job->shouldExit()) discard(*item);
            {
                const std::scoped_lock lock(mutex);
                std::erase(active, &*item);
                idle.notify_all();
            }
            changed.notify_all();
        }
    }
    std::shared_ptr<std::atomic<double>> clock = std::make_shared<std::atomic<double>>(0.0);
    std::mutex mutex;
    std::condition_variable changed, idle;
    std::vector<Item> pending;
    std::vector<Item*> active;
    std::vector<std::thread> workers;
    int updateDepth = 0;
    bool stopping = false, cancelling = false;
};
}
