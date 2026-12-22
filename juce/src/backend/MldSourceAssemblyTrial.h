#pragma once

#include "RenderService.h"
#include <algorithm>
#include <cmath>

namespace hachi::backend
{
// Diagnostic assembly on the common target clock. All owners are read via
// their original map and contribution exactly once, before either MLD engine.
// A heterogeneous mixture has no unique F0: use the dominant contributor's
// F0 on the time-mapped PCM, not an average between different recordings.
inline bool prepareMldSourceAssemblyTrial(const NsfHifiganSourceAssembly& parts, Mld5FileRenderRequest& request)
{
    if(parts.empty()||!std::isfinite(request.targetDurationSeconds)||request.targetDurationSeconds<=0.
        ||request.targetDurationSeconds>180.||request.targetMidi.size()<2)return false;
    const double fs=parts.front().sampleRate;
    if(!std::isfinite(fs)||fs<8000.||fs>96000.)return false;
    int channels=1;
    for(const auto& p:parts)
    {
        if(!p.source||p.source->getNumSamples()<2||p.source->getNumChannels()<1||p.timeMap.size()<2
            ||!std::isfinite(p.sampleRate)||p.sampleRate<=0.||!std::isfinite(p.supportFrom)||!std::isfinite(p.supportTo))return false;
        channels=std::max(channels,std::min(2,p.source->getNumChannels()));
        for(std::size_t i=1;i<p.timeMap.size();++i)
            if(!(p.timeMap[i].targetSeconds>p.timeMap[i-1].targetSeconds&&p.timeMap[i].sourceSeconds>p.timeMap[i-1].sourceSeconds))return false;
    }
    const int n=std::max(1,int(std::llround(request.targetDurationSeconds*fs)));
    auto pcm=std::make_shared<juce::AudioBuffer<float>>(channels,n); pcm->clear();
    request.sourceMidi.assign(request.targetMidi.size(),0.f);
    request.formantSemitones.assign(request.targetMidi.size(),0.f);
    std::vector<float> weight(request.targetMidi.size(),0.f);
    const auto partGain=[](const NsfHifiganSourcePart& p,double t)
    {
        if(t<p.supportFrom||t>=p.supportTo)return 0.f;
        return p.gainAt?std::max(0.f,p.gainAt(t)):1.f;
    };
    const auto warp=[](const NsfHifiganSourcePart& p,double t)
    {
        auto b=std::upper_bound(p.timeMap.begin(),p.timeMap.end(),t,[](double x,const auto& y){return x<y.targetSeconds;});
        if(b==p.timeMap.begin())++b;
        if(b==p.timeMap.end())--b;
        const auto& a=*std::prev(b);
        const auto v=(b->sourceSeconds-a.sourceSeconds)/(b->targetSeconds-a.targetSeconds);
        return std::pair{a.sourceSeconds+(t-a.targetSeconds)*v,v};
    };
    const auto dt=request.framePeriodMs*.001;
    for(const auto& p:parts)
    {
        const int lo=std::clamp(int(std::floor(p.supportFrom*fs))-1,0,n);
        const int hi=std::clamp(int(std::ceil(p.supportTo*fs))+1,0,n);
        const int count=p.source->getNumSamples();
        for(int i=lo;i<hi;++i)
        {
            const double t=i/fs;const auto g=partGain(p,t);if(g<=0.)continue;
            const auto at=warp(p,t).first*p.sampleRate;
            if(!std::isfinite(at)||at<0.||at>=count)continue;
            const int u=int(at),v=std::min(u+1,count-1);
            for(int ch=0;ch<channels;++ch)
            {
                const auto c=std::min(ch,p.source->getNumChannels()-1);
                const auto a=p.source->getSample(c,u),b=p.source->getSample(c,v);
                pcm->addSample(ch,i,g*(a+float(at-u)*(b-a)));
            }
        }
        auto k=std::size_t(std::max(0.,std::floor(p.supportFrom/dt)));
        for(;k<weight.size()&&k*dt<=p.supportTo+dt;++k)
        {
            const auto t=k*dt;
            const auto g=partGain(p,t);if(g<=weight[k])continue;
            weight[k]=g;const auto midi=p.sourceMidiAt?p.sourceMidiAt(t):0.f;
            const auto speed=warp(p,t).second;
            const auto warped=midi>0.f&&speed>0.&&std::isfinite(speed)?midi+12.*std::log2(speed):0.;
            const auto hz=440.0*std::exp2((warped-69.)/12.);
            // An extreme warp can put the modeled period outside the shared MLD
            // support. Leave that frame on the assembled dry lane, not an invented F0.
            request.sourceMidi[k]=warped>0.&&hz>=20.&&hz<=4000.
                &&std::abs(request.targetMidi[k]-warped)<=46.?float(warped):0.f;
            request.formantSemitones[k]=p.formantAt?p.formantAt(t):0.f;
        }
    }
    request.sourceBuffer=std::move(pcm);request.sourceRate=fs;
    request.sourceDurationSeconds=n/fs;request.sourceOffsetSeconds=0.;
    request.timeMap={{0.,0.},{n/fs,n/fs}};
    return true;
}
}
