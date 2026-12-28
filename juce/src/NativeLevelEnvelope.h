#pragma once
#include "backend/AudioFileReader.h"
#include "ProjectModel.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <list>
#include <map>
#include <mutex>
#include <tuple>

namespace hachi::native_level_detail
{
inline std::atomic<std::uint64_t> revision{0};
// A physical source window, never an output placement or a note identity.
using Key = std::tuple<juce::String, double, double, juce::String>;
using Stamp = std::pair<juce::int64, juce::int64>;
inline Stamp stamp(const juce::File& file)
{
    return { file.getLastModificationTime().toMilliseconds(), file.getSize() };
}

struct Cache
{
    using Recency = std::list<Key>;
    struct Entry { Stamp version; Recency::iterator position; float gain; std::uint64_t ticket; };
    static constexpr std::size_t capacity = 8192;
    std::mutex mutex;
    Recency recent;
    std::map<Key, Entry> entries;
    std::uint64_t serial = 0;

    // Called with mutex held. A replacement invalidates *all* crops of that
    // recording, including those that the GUI may query before re-preparation.
    void invalidateOtherVersions(const juce::String& file, Stamp version)
    {
        auto it = entries.lower_bound(Key{file, 0., 0., {}});
        if (it == entries.end() || std::get<0>(it->first) != file || it->second.version == version) return;
        while (it != entries.end() && std::get<0>(it->first) == file)
        {
            recent.erase(it->second.position);
            it = entries.erase(it);
        }
        revision.fetch_add(1,std::memory_order_release);
    }
};

// Only allow upward correction with sustained periodic evidence. A peak or
// an isolated click above the level gate is not evidence of a singing voice.
inline bool periodic(const std::vector<float>& samples, double rate)
{
    const int stride = std::max(1, int(std::round(rate / 8000.)));
    const int n = int(samples.size()) / stride;
    if (n < 80) return false;
    double mean = 0.;
    for (int i=0; i<n; ++i) mean += samples[i*stride];
    mean /= n;
    const auto fs = rate / stride;
    const int last = std::min(n/2, int(fs / 65.));
    for (int lag=std::max(2, int(fs / 1200.)); lag<=last; ++lag)
    {
        double xy=0., xx=0., yy=0.;
        for (int i=lag; i<n; ++i)
        {
            const double x=samples[i*stride]-mean, y=samples[(i-lag)*stride]-mean;
            xy+=x*y; xx+=x*x; yy+=y*y;
        }
        if (std::min(xx,yy) > .0001*(n-lag) && xy > .6*std::sqrt(xx*yy)) return true;
    }
    return false;
}

inline std::optional<float> measure(const juce::File& file, double offset, double duration)
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    auto reader = backend::openProjectReader(formats, file);
    if (!reader || !reader->numChannels || reader->lengthInSamples<=0) return {};
    const auto rate=reader->sampleRate;
    if (!(rate>=1000. && rate<=768000.)) return {};
    const auto total=reader->lengthInSamples;
    const auto sample=[&](double seconds) -> juce::int64 {
        return seconds>=double(total)/rate ? total : std::llround(seconds*rate);
    };
    const auto start=sample(offset), length=std::min(total-start, sample(duration));
    if (length<rate*.01) return 1.f;

    // Keep only a fixed histogram and one representative frame. Accumulate
    // unquantized energy, not the dB bin centre. Use the louder channel to
    // avoid promoting hard-panned material or cancelling antiphase stereo.
    struct Bin { double energy=0.; juce::int64 count=0; };
    std::array<Bin, 128> bins{};
    const int frame=std::max(1,int(std::round(rate*.04)));
    juce::AudioBuffer<float> block(reader->numChannels>1 ? 2 : 1, frame);
    std::vector<float> strongest;
    double peak=0., maxPower=0.;
    int loudest=0;
    for (juce::int64 pos=0; pos<length; )
    {
        const int count=int(std::min<juce::int64>(frame,length-pos));
        if (!reader->read(&block,0,count,start+pos,true,block.getNumChannels()>1)) return {};
        pos+=count;
        double energy=0.; int channel=0;
        for (int c=0; c<block.getNumChannels(); ++c)
        {
            const auto* pcm=block.getReadPointer(c);
            double sum=0.;
            for (int i=0; i<count; ++i)
            {
                const double x=pcm[i];
                if (!std::isfinite(x)) return {};
                peak=std::max(peak,std::abs(x)); sum+=x*x;
            }
            if (sum>energy) { energy=sum; channel=c; }
        }
        const double power=energy/count;
        if (power<1.e-5 || count<rate*.005) continue; // below -50 dBFS
        const auto index=std::clamp(int(std::floor(10.*std::log10(power)))+50,0,127);
        bins[index].energy+=energy; bins[index].count+=count;
        loudest=std::max(loudest,index);
        if (power>maxPower)
        {
            maxPower=power;
            const auto* pcm=block.getReadPointer(channel);
            strongest.assign(pcm,pcm+count);
        }
    }
    Bin active;
    for (int i=std::max(0,loudest-22); i<=loudest; ++i)
    { active.energy+=bins[i].energy; active.count+=bins[i].count; }
    if (!active.count || peak<=0.) return 1.f;
    const double rms=std::sqrt(active.energy/active.count);
    // -20 dBFS active RMS, +/-6 dB correction, peak safety takes precedence.
    const double gain=std::min(std::clamp(.1/rms,.5011872336,1.995262315),.95/peak);
    if (gain>1. && (rms<.01585 || active.count<rate*.02 || !periodic(strongest,rate))) return 1.f;
    return float(gain);
}
}

namespace hachi
{
inline std::uint64_t nativeLevelRevision() noexcept
{
    return native_level_detail::revision.load(std::memory_order_acquire);
}

// Preparation: wait=true validates file metadata even on a hit. GUI: false
// reads only the last validated in-memory window. No file stat, audio opening,
// blocking on PCM work, job submission or background thread on the GUI path.
inline float nativeLevelGain(const ClipData& physical, bool wait)
{
    using namespace native_level_detail;
    const auto& file=physical.sourceFile;
    const auto offset=physical.sourceOffsetSeconds;
    const auto duration=physical.sourceDurationSeconds>0. ? physical.sourceDurationSeconds : physical.audioLength();
    if (!physical.parts.empty() || file==juce::File{} || !std::isfinite(offset) || offset<0.
        || !std::isfinite(physical.sourceDurationSeconds) || !std::isfinite(duration) || duration<=0.) return 1.f;
    static native_level_detail::Cache cache;
    const native_level_detail::Key key{file.getFullPathName(),offset,duration,physical.materialSourceFingerprint};
    const auto version=wait ? stamp(file) : Stamp{};
    std::uint64_t ticket=0;
    {
        std::scoped_lock lock(cache.mutex);
        if (wait) cache.invalidateOtherVersions(std::get<0>(key),version);
        const auto it=cache.entries.find(key);
        if (it!=cache.entries.end())
        {
            cache.recent.splice(cache.recent.begin(),cache.recent,it->second.position);
            if (!wait || !it->second.ticket) return it->second.gain;
            // Concurrent preparation may compute the same key independently.
            ticket=it->second.ticket;
        }
        else
        {
            if (!wait || version.second<=0) return 1.f;
            if (cache.entries.size()>=native_level_detail::Cache::capacity)
            {
                cache.entries.erase(cache.recent.back());cache.recent.pop_back();
                native_level_detail::revision.fetch_add(1,std::memory_order_release);
            }
            cache.recent.push_front(key);
            ticket=++cache.serial;
            cache.entries.emplace(key,native_level_detail::Cache::Entry{version,cache.recent.begin(),1.f,ticket});
        }
    }
    std::optional<float> gain;
    try { gain=measure(file,offset,duration); } catch (...) { gain.reset(); }
    if (stamp(file)!=version) gain.reset();
    std::scoped_lock lock(cache.mutex);
    const auto it=cache.entries.find(key);
    if (it!=cache.entries.end() && it->second.ticket==ticket)
    {
        if (gain) {
            it->second.gain=*gain;it->second.ticket=0;
            native_level_detail::revision.fetch_add(1,std::memory_order_release);
        }
        else { cache.recent.erase(it->second.position);cache.entries.erase(it); }
    }
    return gain.value_or(1.f);
}
}
