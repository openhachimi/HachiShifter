#pragma once
#include "RenderService.h"
#include "Mld3Renderer.h"
#include "NsfHifiganRenderer.h"
#include <algorithm>
#include <cmath>

namespace hachi::backend
{
// Time-only owner pass, followed by a single group transposition. Never
// evaluate PCM at a variable-speed source coordinate. The UV contribution
// is carried separately so another owner's periodic gate cannot retune it.
inline bool prepareMldSourceAssemblyTrial(const NsfHifiganSourceAssembly& parts,Mld5FileRenderRequest& request,
                                          const std::function<bool()>& cancelled={})
{
    const double duration=request.targetDurationSeconds,dt=request.framePeriodMs*.001;
    if(parts.empty()||!std::isfinite(duration)||duration<=0.||duration>180.||request.targetMidi.size()<2
        ||!std::isfinite(dt)||dt<.0001||dt>1.)return false;
    const double fs=parts.front().sampleRate;
    if(!std::isfinite(fs)||fs<8000.||fs>96000.)return false;
    int channels=1;
    for(const auto& p:parts)
    {
        if(!p.source||p.source->getNumSamples()<2||p.source->getNumChannels()<1||p.timeMap.size()<2
            ||!std::isfinite(p.sampleRate)||p.sampleRate<8000.||p.sampleRate>384000.
            ||!std::isfinite(p.supportFrom)||!std::isfinite(p.supportTo)||p.supportTo<=p.supportFrom)return false;
        channels=std::max(channels,std::min(2,p.source->getNumChannels()));
        for(std::size_t i=0;i<p.timeMap.size();++i)
            if(!std::isfinite(p.timeMap[i].sourceSeconds)||!std::isfinite(p.timeMap[i].targetSeconds)
                ||(i&&!(p.timeMap[i].targetSeconds>p.timeMap[i-1].targetSeconds&&p.timeMap[i].sourceSeconds>p.timeMap[i-1].sourceSeconds)))return false;
    }
    const int n=std::max(1,int(std::llround(duration*fs)));
    auto pcm=std::make_shared<juce::AudioBuffer<float>>(channels,n);pcm->clear();
    auto dry=std::make_shared<juce::AudioBuffer<float>>(channels,n);dry->clear();
    request.sourceMidi.assign(request.targetMidi.size(),0.f);request.formantSemitones.assign(request.targetMidi.size(),0.f);
    std::vector<float> weight(request.targetMidi.size(),0.f);
    for(const auto& p:parts)
    {
        if(cancelled&&cancelled())return false;
        const double begin=std::clamp(p.supportFrom,0.,duration),end=std::clamp(p.supportTo,0.,duration);
        if(end<=begin)continue;
        const auto mapped=[&](double t){
            auto b=std::upper_bound(p.timeMap.begin(),p.timeMap.end(),t,[](double x,const auto& y){return x<y.targetSeconds;});
            if(b==p.timeMap.begin())++b;if(b==p.timeMap.end())--b;
            const auto& a=*std::prev(b);
            return a.sourceSeconds+(t-a.targetSeconds)*(b->sourceSeconds-a.sourceSeconds)/(b->targetSeconds-a.targetSeconds);
        };
        const double sr=p.sampleRate;
        const int size=p.source->getNumSamples();
        const auto pos=[&](double t){return std::clamp(mapped(t)*sr,0.,double(size));};
        const int first=int(std::round(pos(begin))),last=int(std::round(pos(end)));
        const int output=std::max(1,int(std::round((end-begin)*sr)));
        if(last<=first)return false;
        juce::AudioBuffer<float> input(std::min(channels,p.source->getNumChannels()),last-first);
        for(int c=0;c<input.getNumChannels();++c)input.copyFrom(c,0,*p.source,c,first,last-first);
        const double len=output/sr;
        std::vector<TimeMapPoint> clock{{0.,0.}};
        for(const auto& knot:p.timeMap)
        {
            const auto t=knot.targetSeconds-begin,s=knot.sourceSeconds-first/sr;
            if(t>clock.back().targetSeconds+1.e-9&&t<len-1.e-9&&s>clock.back().sourceSeconds+1.e-9&&s<(last-first)/sr-1.e-9)
                clock.push_back({t,s});
        }
        clock.push_back({len,(last-first)/sr});
        const auto pitch=[&](double t){return p.sourceMidiAt?p.sourceMidiAt(std::clamp(t,begin,end)):0.f;};
        std::vector<float> source(std::size_t(std::ceil(len/dt))+1);
        for(std::size_t k=0;k<source.size();++k)source[k]=pitch(begin+k*dt);
        juce::AudioBuffer<float> aligned;
        const auto init=[&](auto& r){r.input=&input;r.sampleRate=sr;r.framePeriodMs=request.framePeriodMs;r.targetSamples=output;
            r.referencePitchHz=request.referencePitchHz;r.timeMap=clock;r.sourceMidi=source;r.targetMidi=source;};
        if(request.pitchBackend==PitchRenderBackend::mld5)
        {Mld5RenderRequest r;init(r);r.mld5UseNativeGrid=true;aligned=Mld5Renderer{}.render(r);}
        else
        {Mld3RenderRequest r;init(r);r.mode=request.pitchBackend==PitchRenderBackend::mld3Smooth?Mld3Mode::smooth:Mld3Mode::crisp;aligned=Mld3Renderer{}.render(r);}
        if(aligned.getNumSamples()!=output)return false;
        // Only physical sample-rate conversion is permitted. This ratio is
        // constant, independent of note duration, velocity and warp slopes.
        const int lo=std::clamp(int(std::round(begin*fs)),0,n),hi=std::clamp(int(std::round(end*fs)),lo,n);
        for(int i=lo;i<hi;++i)
        {
            const auto t=i/fs;const auto g=nativeSourceAssemblyGainAt(p,t);if(g<=0.f)continue;
            const double index=std::min(double(output-1),sr==fs?double(i-lo):(i-lo)*sr/fs);
            const int a=int(index),b=std::min(a+1,output-1);
            const auto k=std::min(source.size()-1,std::size_t(index/(sr*dt)));
            auto& lane=source[k]>0.f?*pcm:*dry;
            for(int ch=0;ch<channels;++ch)
            {
                const auto* x=aligned.getReadPointer(std::min(ch,aligned.getNumChannels()-1));
                lane.addSample(ch,i,g*(sr==fs?x[a]:std::lerp(x[a],x[b],float(index-a))));
            }
        }
        for(auto k=std::size_t(std::floor(begin/dt));k<weight.size()&&k*dt<end;++k)
        {
            const double t=k*dt;const auto g=nativeSourceAssemblyGainAt(p,t);const auto midi=pitch(t);
            if(g<=weight[k]||midi<=0.f)continue;
            weight[k]=g;request.sourceMidi[k]=midi;request.formantSemitones[k]=p.formantAt?p.formantAt(t):0.f;
        }
    }
    request.mldAssemblyDry=std::move(dry);request.sourceBuffer=std::move(pcm);request.sourceRate=fs;
    request.sourceDurationSeconds=n/fs;request.sourceOffsetSeconds=0.;request.timeMap={{0.,0.},{n/fs,n/fs}};
    return true;
}
}
