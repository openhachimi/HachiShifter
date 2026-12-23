#pragma once
#include "ProjectModel.h"
#include <atomic>
#include <functional>

namespace hachi
{
// A new view invalidates both queued work and completed-but-undelivered results.
// One immutable owner snapshot, one preparation context per track. Never retain
// view pointers on the worker or let a late result refer to a recycled address.
class WaveformIdentityQueue final
{
public:
    struct Item {juce::String id;std::uint64_t hash;};
    using Result=std::vector<Item>;
    using Callback=std::function<void(Result)>;
    void invalidate(){epoch->fetch_add(1);}
    ~WaveformIdentityQueue(){invalidate();worker.removeAllJobs(true,-1);}
    void calculate(const TrackData&,const std::vector<NativeVirtualGroup>&,bool expand,Callback);
private:
    std::shared_ptr<std::atomic<std::uint64_t>> epoch=std::make_shared<std::atomic<std::uint64_t>>(0);
    juce::ThreadPool worker{1};
};
}
