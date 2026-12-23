#include "Mld3Renderer.h"
#include "NativeAnalysisCache.h"
#include "MldUvTransport.h"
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

juce::AudioBuffer<float> Mld3Renderer::render(const Mld3RenderRequest& r) const
{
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
        // Both MLD3 kernels consume the same source P table. Holding across
        // an unvoiced target depends on its mask, not its pitch magnitude.
        acache::Key key("mld3-period-v1");key.add(n);key.add(count);key.add(rate);key.add(dt);key.add(r.referencePitchHz);key.add(r.sourceMidi);
        for(auto& point:map){key.add(point.targetSeconds);key.add(point.sourceSeconds);}
        std::vector<unsigned char> mask;mask.reserve(r.targetMidi.size());for(float m:r.targetMidi)mask.push_back(m>0);key.add(mask);
        acache::Reader reader(key);
        const bool cached=reader.raw(c.source_periods.data(),countRows*sizeof(float))&&reader.done()&&
            std::all_of(c.source_periods.begin(),c.source_periods.end(),[&](float p){return p>=1&&p<=rate/20.+.001;});
        double lastSource=69.,lastTarget=69.;
        for(std::size_t j=0;j<countRows;++j)
        {
            const double u=double(j)/cells;
            c.time_map[j]=std::clamp(at(u*duration,false)/sourceDuration,0.,1.);
            const double t=std::clamp(at(u*sourceDuration,true),0.,duration),p=t/dt;
            const double s=lane(r.sourceMidi,p,0.,true),q=lane(r.targetMidi,p,s,true);
            if(s>0&&q>0){lastSource=s;lastTarget=q;}
            if(!cached)c.source_periods[j]=float(rate/hz(lastSource));
            c.frequencies[j]=float(hz(lastTarget));
            c.alternate_periods[j]=c.source_periods[j]*float(std::exp2(-std::clamp(lane(r.formantSemitones,p,0.),-36.,36.)/12.));
        }
        // Cache before the leading UV fill: alternate_periods must use the
        // original per-row source even when formants change on the next edit.
        if(!cached&&key.enabled()){acache::Writer w;w.raw(c.source_periods.data(),countRows*sizeof(float));w.save(key);}
        const auto first=std::find_if(r.sourceMidi.begin(),r.sourceMidi.end(),[](float x){return x>0;});
        if(first!=r.sourceMidi.end())
        {
            const auto k=std::size_t(first-r.sourceMidi.begin());
            const auto end=std::min(countRows-1,std::size_t(std::clamp(at(k*dt,false)/sourceDuration,0.,1.)*cells));
            const auto p=c.source_periods[end],f=c.frequencies[end],q=c.alternate_periods[end];
            for(std::size_t j=0;j<end;++j){c.source_periods[j]=p;c.frequencies[j]=f;c.alternate_periods[j]=q;}
        }
    }
    // Mix exactly once. Smoothing the wet gain must not replace the UV read clock.
    const auto gateSetting=juce::SystemStats::getEnvironmentVariable("HACHI_MLD3_TEST_GATE_MS",{});
    const bool smoothMix=hasWet&&(r.exportMix||gateSetting.isNotEmpty())&&gateSetting.trim()!="0";
    const auto rawMs=gateSetting.getDoubleValue();
    const auto ms=std::clamp(rawMs>0.0?rawMs:8.0,1.0,50.0);
    const auto slowAlpha=1.0-std::exp(-1.0/(rate*ms*.001));
    const auto fastAlpha=1.0-std::exp(-1.0/(rate*.001));
    const auto uvMode=juce::SystemStats::getEnvironmentVariable("HACHI_MLD_UV_TRANSPORT",{}).trim();
    const bool separateUv=(uvMode.isEmpty()||uvMode=="2")
        &&juce::SystemStats::getEnvironmentVariable("HACHI_MLD5_UV_NORESAMPLE",{}).trim()!="0"
        &&(r.forceUvClock||std::any_of(map.begin(),map.end(),[](const auto& p){return p.sourceSeconds!=p.targetSeconds;}))
        &&(!hasWet||std::any_of(mask.begin(),mask.end(),[](float g){return g==0.f;}));
    const bool boundedUv=uvMode=="1"
        &&juce::SystemStats::getEnvironmentVariable("HACHI_MLD5_UV_NORESAMPLE",{}).trim()!="0";
    const bool protectDry=!boundedUv&&juce::SystemStats::getEnvironmentVariable("HACHI_MLD5_UV_NORESAMPLE",{}).trim()!="0"
        &&(!smoothMix||juce::SystemStats::getEnvironmentVariable("HACHI_MLD3_UV_SMOOTH_CLOCK",{}).trim()=="1");
    juce::AudioBuffer<float> result(r.input->getNumChannels(),count);
    try
    {
        for(int ch=0;ch<result.getNumChannels();++ch)
        {
            const auto* in=r.input->getReadPointer(ch);auto* out=result.getWritePointer(ch);
            if(!std::all_of(in,in+n,[](float v){return std::isfinite(v);}))return {};
            std::vector<float> wet;
            if(hasWet)
            {
                const std::vector<float> pcm(in,in+n);
                wet=r.mode==Mld3Mode::smooth
                    ?mld::render_case6(pcm,c,true,{0.,std::size_t(count),rate,1.,1024})
                    :mld::render_case5(pcm,c,true,false,mld::Case5ExportRange{0.,std::size_t(count),rate,1.,1024});
                if(wet.size()!=std::size_t(count))return {};
            }
            if(separateUv)
            {
                if(hasWet)std::copy(wet.begin(),wet.end(),out);else std::fill_n(out,count,0.f);
                continue;
            }
            float smoothed=mask.front();
            MldUvTransport transport;
            int uvEnd=0,returnSamples=0;
            double m3DryAnchor=0.;double m3DryAnchorTime=0.;bool m3WasUv=false;
            for(int i=0;i<count;++i)
            {
                const auto t=double(i)/rate,x=std::clamp(at(t,false)*rate,0.,double(n-1));
                double readPosition=x;
                if(protectDry)
                {
                    const bool uv=mask[i]<=0.f;
                    if(uv&&!m3WasUv)
                    {
                        m3DryAnchor=x;m3DryAnchorTime=t;
                        if(smoothMix)
                        {
                            uvEnd=i+1;
                            while(uvEnd<count&&mask[uvEnd]<=0.f)++uvEnd;
                            returnSamples=uvEnd<count?std::min((uvEnd-i)/2,std::max(2,int(rate*.004))):0;
                        }
                    }
                    else if(uv)readPosition=std::clamp(m3DryAnchor+(t-m3DryAnchorTime)*rate,0.,double(n-1));
                    m3WasUv=uv;
                }
                const int ra=int(readPosition),rb=std::min(ra+1,n-1);
                float dry=in[ra]+float(readPosition-ra)*(in[rb]-in[ra]);
                if(boundedUv&&mask[i]==0.f)
                    dry=transport.read(i,count,n,rate,[&](int j){return at(double(j)/rate,false)*rate;},
                        [&](int j){return mask[j]==0.f;}).sample(in);
                // The smoothed gate still contains dry PCM at voiced re-entry.
                // Crossfade the two reads, never accelerate the anchor to catch up.
                if(returnSamples>0&&i<uvEnd&&uvEnd-i<=returnSamples)
                {
                    const int a=int(x),b=std::min(a+1,n-1);
                    const float mapped=in[a]+float(x-a)*(in[b]-in[a]);
                    const float u=float(uvEnd-i-1)/float(returnSamples);
                    dry=mapped+(dry-mapped)*(u*u*(3.f-2.f*u));
                }
                static const bool eqGate3=[]{
                    const auto text=juce::SystemStats::getEnvironmentVariable("HACHI_MLD3_TEST_EQGATE",{});
                    return text.trim()=="1";
                }();
                if(smoothMix)
                {
                    const auto alpha=mask[i]>=smoothed?fastAlpha:slowAlpha;
                    smoothed=float(double(smoothed)+(double(mask[i])-double(smoothed))*alpha);
                }
                const float signal=smoothMix?dry+smoothed*(wet[i]-dry):eqGate3&&mask[i]>0.f
                    ?dry*std::cos(mask[i]*1.5707963267948966f)+wet[i]*std::sin(mask[i]*1.5707963267948966f)
                    :(mask[i]>0.f?dry+mask[i]*(wet[i]-dry):dry);
                out[i]=signal*float(std::clamp(lane(r.noteGain,t/dt,1.),0.,4.));
                if(!std::isfinite(out[i]))return {};
            }
        }
    }
    catch(const std::exception&){return {};}
    if(separateUv)
    {
        mixMldUvSpans(result,*r.input,rate,[&](int j){return at(double(j)/rate,false)*rate;},
            [&](int j){return hasWet&&voiced(double(j)/rate);},
            juce::SystemStats::getEnvironmentVariable("HACHI_MLD_UV_RELEASE",{}).trim()=="1",
            juce::SystemStats::getEnvironmentVariable("HACHI_MLD_UV_POWER",{}).trim()=="1");
        for(int i=0;i<count;++i)
        {
            const float gain=float(std::clamp(lane(r.noteGain,double(i)/rate/dt,1.),0.,4.));
            for(int ch=0;ch<result.getNumChannels();++ch)
            {
                const float v=result.getSample(ch,i)*gain;
                if(!std::isfinite(v))return {};
                result.setSample(ch,i,v);
            }
        }
    }
    return result;
}
}
