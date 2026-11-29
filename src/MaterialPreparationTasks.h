#pragma once
#include <juce_core/juce_core.h>
#include <algorithm>
#include <atomic>
#include <exception>
#include <functional>
#include <memory>
#include <vector>

namespace hachi::material_preparation
{
// Shared worker-only scheduling primitive. Callbacks write only their own slot;
// callers merge slots in original order. Never invokes UI or NN. Cancellation
// callbacks run ONLY on the owning coordinator, not concurrently on pool jobs.
inline unsigned concurrency(unsigned requested,std::size_t jobs)
{
    const auto hardware=std::max(1,juce::SystemStats::getNumCpus());
    const auto automatic=unsigned(hardware>2?std::min(6,hardware-1):1);
    return unsigned(std::min<std::size_t>(std::max(1u,std::min(6u,requested?requested:automatic)),std::max<std::size_t>(1,jobs)));
}
inline bool run(std::size_t count,unsigned requested,const std::function<void(std::size_t)>& work,
                juce::String& error,const std::function<bool()>& cancel={})
{
    error.clear();const auto stopped=[&]{return cancel&&cancel();};
    if(stopped()){error="Material preparation cancelled";return false;}
    const auto workers=concurrency(requested,count);
    if(workers==1)
    {
        for(std::size_t i=0;i<count;++i)
        {
            if(stopped()){error="Material preparation cancelled";return false;}
            try{work(i);}catch(const std::exception& e){error=e.what();return false;}catch(...){error="Material preparation worker exception";return false;}
        }
        if(stopped()){error="Material preparation cancelled";return false;}return true;
    }
    struct Job final:juce::ThreadPoolJob
    {
        std::size_t index;const std::function<void(std::size_t)>& work;std::atomic<bool>& stop;juce::String exception;
        Job(std::size_t at,const std::function<void(std::size_t)>& fn,std::atomic<bool>& flag)
            :ThreadPoolJob("material-proof"),index(at),work(fn),stop(flag){}
        JobStatus runJob() override
        {
            // Interactivity is protected by the bounded worker count supplied by
            // the caller, not by a thread-priority hint: JUCE 8 no longer exposes
            // a portable current-thread priority setter.
            if(!stop.load())try{work(index);}catch(const std::exception& e){exception=e.what();}catch(...){exception="Material preparation worker exception";}
            return jobHasFinished;
        }
    };
    std::atomic<bool> stop{false};std::vector<std::unique_ptr<Job>> jobs;jobs.reserve(count);
    // Pool must drain BEFORE owned jobs are destroyed, including stack unwind.
    juce::ThreadPool pool{int(workers)};
    for(std::size_t i=0;i<count;++i){jobs.push_back(std::make_unique<Job>(i,work,stop));pool.addJob(jobs.back().get(),false);}
    for(const auto& job:jobs)
        while(!pool.waitForJobToFinish(job.get(),50))if(stopped())stop=true;
    if(stopped()||stop.load()){error="Material preparation cancelled";return false;}
    for(const auto& job:jobs)if(job->exception.isNotEmpty()){error=job->exception;return false;}
    return true;
}
}
