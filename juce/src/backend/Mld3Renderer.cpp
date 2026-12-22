#include "Mld3Renderer.h"
#include "Mld5SourcePitchRecovery.h"
#include "MldUnvoicedStretch.h"
#include "../../third_party/mld3-melodic/m3_periodic_renderer.h"

namespace hachi::backend
{
namespace
{
double lane(const std::vector<float>& v,double p,double fallback,bool voiced=false)
{
    if(v.empty())return fallback;
    p=std::clamp(p,0.,double(v.size()-1));
    const auto a=std::size_t(p),b=std::min(a+1,v.size()-1);
    return voiced&&(v[a]<=0||v[b]<=0)?v[a]:v[a]+(p-a)*(v[b]-v[a]);
}
}

juce::AudioBuffer<float> Mld3Renderer::render(const Mld3RenderRequest& inputRequest) const
{
    auto r = inputRequest; // PCM-backed repairs are local to this render.
    if(!r.input||r.input->getNumSamples()<1||r.input->getNumChannels()<1
        ||!std::isfinite(r.sampleRate)||r.sampleRate<8000||r.sampleRate>384000
        ||!(r.framePeriodMs>=.1&&r.framePeriodMs<=1000)||!(r.referencePitchHz>=300&&r.referencePitchHz<=600))return {};
    const int n=r.input->getNumSamples(),count=r.targetSamples>0?r.targetSamples:n,rate=int(std::lround(r.sampleRate));
    if(count>50000000||n>50000000||std::abs(r.sampleRate-rate)>1.e-6)return {};
    for(const auto* v:{&r.sourceMidi,&r.targetMidi,&r.formantSemitones,&r.noteGain})
        if(!std::all_of(v->begin(),v->end(),[](float x){return std::isfinite(x);}))return {};
    const double duration=double(count)/rate,sourceDuration=double(n)/rate,dt=r.framePeriodMs*.001;
    auto map=r.timeMap;
    if(map.empty())map={{0.,0.},{duration,sourceDuration}};
    if(map.size()<2)return {};
    for(std::size_t i=0;i<map.size();++i)
    {
        const auto& p=map[i];
        if(!std::isfinite(p.targetSeconds)||!std::isfinite(p.sourceSeconds)||p.sourceSeconds<0
            ||p.sourceSeconds>sourceDuration+1./rate||(i&&(p.targetSeconds<=map[i-1].targetSeconds||p.sourceSeconds<=map[i-1].sourceSeconds)))return {};
    }
    const auto at=[&](double t,bool inverse){
        const auto x=[&](const auto& p){return inverse?p.sourceSeconds:p.targetSeconds;};
        const auto y=[&](const auto& p){return inverse?p.targetSeconds:p.sourceSeconds;};
        const auto b=std::upper_bound(map.begin(),map.end(),t,[&](double s,const auto& p){return s<x(p);});
        if(b==map.begin())return y(*b);
        if(b==map.end())return y(map.back());
        const auto a=std::prev(b);return y(*a)+(t-x(*a))*(y(*b)-y(*a))/(x(*b)-x(*a));
    };
    const auto sourceAt = [&](double t) { return at(t, false); };
    // Rapid transitions may be shorter than 40 ms. The short analysis still
    // requires four full candidate periods and the same local PCM checks.
    const auto recovered = Mld5SourcePitchRecovery::recoverForRender(r, dt, sourceAt, true, r.referencePitchHz);
    if (r.sourceRecoveryObserver) r.sourceRecoveryObserver(recovered);
    auto hz=[&](double m){return std::clamp(r.referencePitchHz*std::exp2((m-69.)/12.),20.,std::min(4000.,rate*.49));};
    const auto voiced=[&](double t){const auto s=lane(r.sourceMidi,t/dt,0.,true);return s>0&&lane(r.targetMidi,t/dt,s,true)>0;};
    std::vector<float> mask(static_cast<std::size_t>(count));
    const auto rampCount=std::max(1,int(rate*.001));
    int run=0; bool hasWet=false;
    for(int i=0;i<count;++i){if(voiced(double(i)/rate)){mask[i]=1.f;++run;hasWet=true;}else run=0;if(run>0&&run<=rampCount&&i>=run)mask[i]=float(run-1)/rampCount;}
    run=0;for(int i=count-1;i>=0;--i){if(voiced(double(i)/rate)){++run;if(run<=rampCount&&i+run<count)mask[i]=std::min(mask[i],float(run-1)/rampCount);}else run=0;}
    // Both the original time map and its inverse are used: the supplied kernel
    // indexes its frequency and period tables in source coordinates.
    mld::PeriodicControls c{};
    c.scale=c.multiplier=1.;c.start=c.fade_in=c.origin=c.offset=0.;c.end=c.fade_out=duration;
    c.source_rate=rate;c.boundaries={0.};c.formant_factors={1.};
    const auto cells=int(std::ceil(std::max(duration,sourceDuration)/std::min(dt*.25,.00125)))+1;
    if(cells<2||cells>2000000)return {};
    if(hasWet)
    {
        c.analysis_hz=cells/duration;
        std::size_t countRows=std::size_t(cells)+1;
        c.time_map.resize(countRows);c.gains.assign(countRows,1.f);
        c.frequencies.resize(countRows);c.source_periods.resize(countRows);c.alternate_periods.resize(countRows);
        double lastSource=69.,lastTarget=69.;
        for(std::size_t j=0;j<countRows;++j)
        {
            const double u=double(j)/cells;
            c.time_map[j]=std::clamp(at(u*duration,false)/sourceDuration,0.,1.);
            const double t=std::clamp(at(u*sourceDuration,true),0.,duration),p=t/dt;
            const double s=lane(r.sourceMidi,p,0.,true),q=lane(r.targetMidi,p,s,true);
            if(s>0&&q>0){lastSource=s;lastTarget=q;}
            c.source_periods[j]=float(rate/hz(lastSource));
            c.frequencies[j]=float(hz(lastTarget));
            c.alternate_periods[j]=c.source_periods[j]*float(std::exp2(-std::clamp(lane(r.formantSemitones,p,0.),-36.,36.)/12.));
        }
        const auto first=std::find_if(r.sourceMidi.begin(),r.sourceMidi.end(),[](float x){return x>0;});
        if(first!=r.sourceMidi.end())
        {
            const auto k=std::size_t(first-r.sourceMidi.begin());
            const auto end=std::min(countRows-1,std::size_t(std::clamp(at(k*dt,false)/sourceDuration,0.,1.)*cells));
            const auto p=c.source_periods[end],f=c.frequencies[end],q=c.alternate_periods[end];
            for(std::size_t j=0;j<end;++j){c.source_periods[j]=p;c.frequencies[j]=f;c.alternate_periods[j]=q;}
        }
    }
    juce::AudioBuffer<float> result(r.input->getNumChannels(),count);
    try
    {
        for(int ch=0;ch<result.getNumChannels();++ch)
        {
            const auto* in=r.input->getReadPointer(ch);
            if(!std::all_of(in,in+n,[](float v){return std::isfinite(v);}))return {};
            std::vector<float> wet;
            if(hasWet)
            {
                const std::vector<float> pcm(in,in+n);
                wet=r.mode==Mld3Mode::smooth
                    ?mld::render_case6(pcm,c,true,{0.,std::size_t(count),rate,1.,1024})
                    :mld::render_case5(pcm,c,true,false,mld::Case5ExportRange{0.,std::size_t(count),rate,1.,1024});
                if(wet.size()!=std::size_t(count))return {};
                result.copyFrom(ch, 0, wet.data(), count);
            }
            else result.clear(ch, 0, count);
        }
        const bool identity = std::all_of(map.begin(), map.end(),
            [](const auto& p) { return p.targetSeconds == p.sourceSeconds; })
            && map.front().targetSeconds <= 0 && map.back().targetSeconds >= duration;
        const auto read = [&](int ch, double pos)
        {
            const auto* in = r.input->getReadPointer(ch);
            pos = std::clamp(pos, 0., double(n-1));
            if (identity) return in[int(std::round(pos))];
            const auto a = int(pos);
            return in[a] + float(pos-a)*(in[std::min(a+1, n-1)]-in[a]);
        };
        mixMldUnvoiced(*r.input, rate, rate, count, sourceAt, [&](int i){return mask[i];}, read,
            [&](int ch, int i, float dry, float gate)
            {
                result.setSample(ch, i, gate > 0.f ? dry + gate*(result.getSample(ch,i)-dry) : dry);
            });
        for (int i = 0; i < count; ++i)
        {
            const auto gain = float(std::clamp(lane(r.noteGain, double(i)/rate/dt, 1.), 0., 4.));
            for (int ch = 0; ch < result.getNumChannels(); ++ch)
            {
                const float value = result.getSample(ch, i)*gain;
                if (!std::isfinite(value)) return {};
                result.setSample(ch, i, value);
            }
        }
    }
    catch(const std::exception&){return {};}
    return result;
}
}
