#pragma once
#include "backend/AudioFileReader.h"
#include "NativeMaterialAudibility.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_cryptography/juce_cryptography.h>
#include <memory>
#include <map>
#include <mutex>
#include <deque>

namespace hachi
{
// Called only by the existing bounded preparation workers. The source SHA is
// supplied by their complete-file proof. Cache identity is full SHA, not paths,
// dates, counts or annotation aliases; no source file or sidecar is written.
inline std::shared_ptr<const NativeMaterialRmsProfile> nativeMaterialRmsProfileFor(
    const juce::File& file,const juce::String& expectedSHA,juce::String& error)
{
    struct Cache{std::mutex lock;std::map<juce::String,std::shared_ptr<const NativeMaterialRmsProfile>> values;
        std::deque<juce::String> order;std::size_t bytes=0;};
    static Cache cache;
    if(expectedSHA.length()!=64){error="audibility requires a complete source SHA";return {};}
    {std::lock_guard<std::mutex> guard(cache.lock);if(const auto at=cache.values.find(expectedSHA);at!=cache.values.end())return at->second;}
    juce::AudioFormatManager formats;formats.registerBasicFormats();
    auto reader = backend::openProjectReader(formats, file);
    if(!reader||reader->sampleRate<=0||reader->numChannels<1||reader->numChannels>2||reader->lengthInSamples<=0)
    {error="audibility PCM unavailable";return {};}
    const auto duration=reader->lengthInSamples/reader->sampleRate;
    if(!std::isfinite(duration)||duration>7200){error="audibility source exceeds bounded preparation duration";return {};}
    auto profile=std::make_shared<NativeMaterialRmsProfile>();profile->sourceSHA=expectedSHA.toStdString();
    const int frameSamples=std::max(1,int(std::round(reader->sampleRate*.005)));
    profile->frameSeconds=frameSamples/reader->sampleRate;profile->durationSeconds=duration;
    const auto frames=std::size_t((reader->lengthInSamples+frameSamples-1)/frameSamples);profile->rms.reserve(frames);
    juce::AudioBuffer<float> buffer(int(reader->numChannels),frameSamples*128);
    for(juce::int64 start=0;start<reader->lengthInSamples;)
    {
        const auto count=int(std::min<juce::int64>(buffer.getNumSamples(),reader->lengthInSamples-start));
        if(!reader->read(&buffer,0,count,start,true,true)){error="audibility PCM read failed";return {};}
        for(int offset=0;offset<count;offset+=frameSamples)
        {
            const auto samples=std::min(frameSamples,count-offset);double maximum=0;
            for(int channel=0;channel<buffer.getNumChannels();++channel)
            {
                double sum=0;const auto* values=buffer.getReadPointer(channel,offset);
                for(int i=0;i<samples;++i){const double v=values[i];if(!std::isfinite(v)){error="nonfinite PCM";return {};}sum+=v*v;}
                maximum=std::max(maximum,std::sqrt(sum/samples));
            }
            profile->rms.push_back(float(maximum));
        }
        start+=count;
    }
    // Bind derived RMS to exactly the complete bytes proved by this operation.
    if(juce::SHA256(file).toHexString()!=expectedSHA){error="source changed while preparing audibility";return {};}
    std::lock_guard<std::mutex> guard(cache.lock);
    if(const auto at=cache.values.find(expectedSHA);at!=cache.values.end())return at->second;
    const auto bytes=profile->rms.size()*sizeof(float);
    while(!cache.order.empty()&&(cache.bytes+bytes>64u*1024u*1024u||cache.values.size()>=512))
    {const auto key=cache.order.front();cache.order.pop_front();if(const auto at=cache.values.find(key);at!=cache.values.end()){cache.bytes-=at->second->rms.size()*sizeof(float);cache.values.erase(at);}}
    cache.values.emplace(expectedSHA,profile);cache.order.push_back(expectedSHA);cache.bytes+=bytes;return profile;
}
}
