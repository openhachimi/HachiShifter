#pragma once
#include <algorithm>
#include <cmath>

namespace hachi::backend
{
// Dry transport. The map positions grains, never the samples
// inside them. First and last grains follow opposite ends of the UV span.
// Neither read may borrow the following vowel. No pitch search on noise.
struct MldUvTransport
{
    struct Read
    {
        int a,b;
        float mix;
        float gain=1.f;
        float sample(const float* input) const
        {
            if(a<0)return 0.f;
            const auto x=input[a];
            if(mix==0.f||a==b)return x;
            return mix==1.f?input[b]:gain*(x+mix*(input[b]-x));
        }
    };
    int end=0,first=0,last=0,anchor=0,next=0,hop=1,origin=0;
    float decorrelation=0.f;
    template<class Map,class Uv>
    Read read(int i,int count,int n,double rate,Map map,Uv uv)
    {
        const auto position=[&](int j){return int(std::clamp(std::round(map(j)),0.,double(n)));};
        if(i>=end)
        {
            end=i+1;
            while(end<count&&uv(end))++end;
            first=position(i);last=position(end);
            if(first>=last)return {-1,-1,0};
            // A one-sample output cannot keep both boundaries. Keep the release
            // adjoining the next phone, rather than a stale grain start.
            if(end-i==1)return {last-1,last-1,0};
            // Leave at least two overlapping windows inside short fricatives.
            hop=std::min({std::max(1,int(rate*.006)),std::max(1,(last-first)/2),std::max(1,(end-i)/2)});
            origin=i;anchor=first;next=first;decorrelation=0.f;
        }
        if(first>=last)return {-1,-1,0};
        if(i==origin+hop)
        {
            origin=i;anchor=next+hop;
            const auto remaining=end-i;
            next=remaining<=2*hop?std::max(first,last-remaining)
                                  :std::clamp(position(i),first,std::max(first,last-2*hop));
        }
        const int offset=i-origin;
        const auto u=hop==1?1.f:float(offset)/float(hop-1);
        return {std::min(last-1,anchor+offset),std::min(last-1,next+offset),u*u*(3.f-2.f*u)};
    }
};

// Build the wet ramp on the voiced side only. Read both lanes on the
// destination grid, so the kernel's internal sample rate cannot leak a
// pitch-shifted copy of the consonant into the dry signal.
template<class Buffer,class Map,class Voiced>
inline void mixMldUvSpans(Buffer& wet,const Buffer& source,
                         double rate,Map map,Voiced voiced,bool protectDecay=false,bool matchPower=false)
{
    const int count=wet.getNumSamples(),n=source.getNumSamples();
    const int ramp=std::max(2,int(std::lround(rate*.0015)));
    MldUvTransport transport;
    for(int i=0;i<count;)
    {
        if(!voiced(i))
        {
            const int begin=i;
            int end=i+1;
            while(end<count&&!voiced(end))++end;
            const int first=int(std::clamp(std::round(map(begin)),0.,double(n)));
            const int last=int(std::clamp(std::round(map(end)),0.,double(n)));
            // A stretched recording release is not sustained frication. Only
            // move grain centres inside this UV interval; endpoints, initial
            // attack, internal closures and the following vowel stay fixed.
            int release=last,body=first;
            const int block=std::max(1,int(std::round(rate*.005)));
            if(protectDecay&&last-first>=16*block&&end-begin>last-first+2*block)
            {
                const auto power=[&](int pos){
                    double peak=0.;
                    for(int c=0;c<source.getNumChannels();++c)
                    {
                        double sum=0.;const auto* p=source.getReadPointer(c);
                        for(int k=pos;k<pos+block;++k)sum+=double(p[k])*p[k];
                        peak=std::max(peak,sum/block);
                    }
                    return peak;
                };
                int tail=last;
                while(tail-first>=block&&power(tail-block)<1.e-5)tail-=block;
                if(last-tail>=4*block&&tail-first>=10*block)
                {
                    int stable=tail;
                    while(stable-first>=block&&power(stable-block)>=1.e-5)stable-=block;
                    if(tail-stable>=10*block)
                    {
                        release=tail;body=std::max(first+4*block,stable+2*block);
                    }
                }
            }
            const int releaseAt=end-(last-release);
            const auto inverse=[&](int s){
                int l=begin,r=end;
                while(l<r){const int m=l+(r-l)/2;if(map(m)<s)l=m+1;else r=m;}
                return l;
            };
            const int oldRelease=release==last?end:inverse(release);
            const int bodyAt=release==last?begin:inverse(body);
            const bool shorten=release<last&&releaseAt-oldRelease>=2*block&&oldRelease>bodyAt;
            const auto adjusted=[&](int j){
                if(!shorten||j<=bodyAt)return map(j);
                if(j>=releaseAt)return double(release+j-releaseAt);
                return map(bodyAt+int(std::round(double(j-bodyAt)*(oldRelease-bodyAt)/(releaseAt-bodyAt))));
            };
            for(;i<end;++i)
            {
                auto taps=transport.read(i,end,n,rate,adjusted,[](int){return true;});
                // Linear interpolation of two independent noise grains imposes
                // a 3 dB dip every hop. Estimate correlation once per overlap,
                // linked across channels. No boost for a quiet grain or for
                // periodic/anticorrelated material; preserve identical reads.
                if(matchPower&&i==transport.origin&&taps.a>=0)
                {
                    transport.decorrelation=0.f;
                    const int length=std::min({transport.hop,end-i,transport.last-taps.a,transport.last-taps.b});
                    if(taps.a!=taps.b&&length>=32)
                    {
                        double xx=0.,yy=0.,xy=0.;
                        for(int c=0;c<source.getNumChannels();++c)
                        {
                            const auto* p=source.getReadPointer(c);
                            for(int k=0;k<length;++k){const double x=p[taps.a+k],y=p[taps.b+k];xx+=x*x;yy+=y*y;xy+=x*y;}
                        }
                        if(std::min(xx,yy)>std::max(1.e-6*length,.25*std::max(xx,yy)))
                        {
                            const double correlation=xy/std::sqrt(xx*yy);
                            transport.decorrelation=float(std::clamp(1.-std::abs(correlation)*2.,0.,1.));
                        }
                    }
                }
                if(matchPower&&transport.decorrelation>0.f)
                    taps.gain=1.f/std::sqrt(1.f-2.f*taps.mix*(1.f-taps.mix)*transport.decorrelation);
                for(int c=0;c<wet.getNumChannels();++c)wet.setSample(c,i,taps.sample(source.getReadPointer(c)));
            }
            continue;
        }
        const int start=i;
        while(i<count&&voiced(i))++i;
        const int stop=i;
        const auto pos=[&](int j){return int(std::clamp(std::round(map(j)),0.,double(n)));};
        const int lo=pos(start),hi=pos(stop);
        const int width=std::min({ramp,(stop-start)/2,(hi-lo)/2});
        for(int j=0;j<width;++j)
        {
            const float t=float(j)/float(width),g=t*t*(3.f-2.f*t);
            const auto blend=[&](int dst,int src){
                for(int c=0;c<wet.getNumChannels();++c)
                {
                    const float dry=source.getSample(c,src);
                    wet.setSample(c,dst,dry+g*(wet.getSample(c,dst)-dry));
                }
            };
            if(start>0)blend(start+j,lo+j);
            if(stop<count)blend(stop-1-j,hi-1-j);
        }
    }
}
}
