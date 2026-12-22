#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <span>

namespace hachi::backend
{
// Candidate evidence only. The caller owns source identity, voiced admission
// and output acceptance; this never writes the stored curve or the time map.
struct Mld5SourceCycleEvidence { double cents; int agreeingWindows; };

[[nodiscard]] inline std::optional<Mld5SourceCycleEvidence> measureMld5SourceCycle(
    std::span<const float> pcm, double rate, std::size_t center, double expectedHz) noexcept
{
    if(!(rate>=22050.&&rate<=96000.&&expectedHz>=75.&&expectedHz<=1400.)||center>=pcm.size())return {};
    const auto nominal=rate/expectedHz;
    const int lo=int(std::ceil(nominal/std::sqrt(2.))),hi=int(std::floor(nominal*std::sqrt(2.)));
    std::array<double,3> votes{}; int count=0;
    for(double ms:{12.,18.,24.})
    {
        const auto half=std::size_t(std::llround(rate*ms*.0005));
        if(center<half||half>pcm.size()-center||hi>=int(half))continue;
        const auto v=pcm.subspan(center-half,2*half);
        const auto measure=[&](int lag){
            double a=0.,b=0.,aa=0.,bb=0.,ab=0.,difference=0.,amp=0.;
            const auto n=v.size()-std::size_t(lag);
            for(std::size_t i=0;i<n;++i)
            {
                const double u=v[i],w=v[i+std::size_t(lag)];
                a+=u;b+=w;aa+=u*u;bb+=w*w;ab+=u*w;
                difference+=std::abs(u-w);amp+=std::abs(u)+std::abs(w);
            }
            const double va=aa-a*a/n,vb=bb-b*b/n;
            if(!(va/n>1.e-7&&vb/n>1.e-7&&amp>0.))return std::array<double,2>{-1.,2.};
            return std::array<double,2>{(ab-a*b/n)/std::sqrt(va*vb),difference/amp};
        };
        int best=lo,alt=lo;double corr=-1,amdf=2;
        for(int lag=lo;lag<=hi;++lag)
        {
            const auto e=measure(lag);
            if(e[0]>corr){corr=e[0];best=lag;}
            if(e[1]<amdf){amdf=e[1];alt=lag;}
        }
        if(best<=lo||best>=hi||alt<=lo||alt>=hi||corr<.9||amdf>.45)continue;
        const auto l=measure(best-1)[0],r=measure(best+1)[0];
        const auto denom=l-2*corr+r;
        if(denom>=-1.e-10)continue;
        const auto f=std::clamp(.5*(l-r)/denom,-.5,.5);
        const auto cents=1200.*std::log2(nominal/(best+f));
        if(std::abs(cents-1200.*std::log2(nominal/alt))<=35.)votes[count++]=cents;
    }
    if(count<2)return {};
    std::sort(votes.begin(),votes.begin()+count);
    // Do not invent a correction when one window measures another harmonic or
    // straddles a rapidly changing acoustic event.
    if(votes[count-1]-votes[0]>35.)return {};
    return Mld5SourceCycleEvidence{count==3?votes[1]:(votes[0]+votes[1])*.5,count};
}
}
