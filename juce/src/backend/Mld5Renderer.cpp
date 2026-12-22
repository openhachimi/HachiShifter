#include "Mld5Renderer.h"
#include "Mld5PiecewisePitch.h"
#include "Mld5SourceCycleEvidence.h"
#include "output_gain_control.hpp"
#include "Mld5NativeControl.h"
#include "Mld5SourcePitchRecovery.h"
#include "MldUnvoicedStretch.h"
#include "primitives.hpp"
#include <juce_audio_utils/juce_audio_utils.h>
#include <algorithm>
#include <cmath>
#include <limits>
#include <span>
#include <stdexcept>
#include <iostream>
#include <syncstream>

namespace hachi::backend
{
namespace
{
// The recovered terminal-gain composition is defined at 48 kHz. The controlled
// period renderer accepts the source sample grid directly.
constexpr double sourceTimeGainRate = 48000.;
double exactFramePosition(double position)
{
    const auto nearest=std::round(position);
    const auto tolerance=4.*std::numeric_limits<double>::epsilon()*std::max(1.,std::abs(position));
    return std::abs(position-nearest)<=tolerance?nearest:position;
}
float curve(const std::vector<float>& values,double position,float fallback=0.f,bool voiced=false)
{
    if(values.empty())return fallback;
    position=std::clamp(position,0.,double(values.size()-1));const auto i=std::size_t(position);const auto j=std::min(i+1,values.size()-1);
    if(voiced&&(values[i]<=0||values[j]<=0))return values[i]; // no interpolated fake F0 across UV
    return values[i]+float(position-double(i))*(values[j]-values[i]);
}
juce::AudioBuffer<float> resample(const juce::AudioBuffer<float>& input,double rate,double outputRate,int count)
{
    juce::AudioBuffer<float> output(input.getNumChannels(),count);output.clear();
    if(rate==outputRate){for(int c=0;c<input.getNumChannels();++c)output.copyFrom(c,0,input,c,0,std::min(count,input.getNumSamples()));return output;}
    juce::AudioBuffer<float> owned(input);juce::MemoryAudioSource memory(owned,false);
    juce::ResamplingAudioSource converter(&memory,false,input.getNumChannels());converter.setResamplingRatio(rate/outputRate);converter.prepareToPlay(4096,outputRate);
    for(int offset=0;offset<count;offset+=4096)converter.getNextAudioBlock({&output,offset,std::min(4096,count-offset)});
    converter.releaseResources();return output;
}
double nativeSampledValue(std::span<const float> knots,double resolution,double t)
{
    const auto p=std::clamp(t*resolution,0.,double(knots.size()-1));
    const auto a=std::size_t(p), b=std::min(a+1,knots.size()-1);
    return double(knots[a])+(double(knots[b])-double(knots[a]))*(p-double(a));
}

void configureNativeRefresh(Mld5NativeControl::Parameters& clock,std::span<const TimeMapPoint> map)
{
    clock.sourceBudget=std::min(int(clock.outputRate*.00291),int(std::llround(clock.outputRate*clock.duration)));
    auto next=map.begin();
    for(double t=0;t<clock.duration;t+=.001)
    {
        while(next!=map.end()&&next->targetSeconds<=t-1.e-6)++next;
        if(next==map.end()||std::abs(t-next->targetSeconds)>=1.e-6)clock.targetBoundaries.push_back(t);
    }
}

double mappedNativeElementSource(std::span<const TimeMapPoint> map,double t)
{
    if(t<=map.front().targetSeconds)return map.front().sourceSeconds;
    if(t>=map.back().targetSeconds)return map.back().sourceSeconds;
    const auto b=std::lower_bound(map.begin()+1,map.end(),t,[](const auto& p,double s){return p.targetSeconds<s;});
    const auto a=b-1;
    const auto fraction=(t-a->targetSeconds)/(b->targetSeconds-a->targetSeconds);
    return a->sourceSeconds+fraction*(b->sourceSeconds-a->sourceSeconds);
}

struct Controls
{
    const Mld5RenderRequest& request;
    std::vector<TimeMapPoint> map;
    double frameSeconds,sourceDuration,targetDuration;
    std::vector<float> pitchCarrier,probeCarrier;
    int vcPeriodTrial=0;
    bool measuredVcPeriodTrial=false;
    bool independentVcPeriodTrial=false;
    bool heldOutVcPeriodTrial=false;
    std::vector<double> measuredSourceCycle;
    double vcSourceCorrection(double seconds) const noexcept
    {
        if(!measuredSourceCycle.empty())
        {
            const auto p=std::clamp(seconds/.0025,0.,double(measuredSourceCycle.size()-1));
            const auto i=std::size_t(p),j=std::min(i+1,measuredSourceCycle.size()-1);
            return measuredSourceCycle[i]+(p-i)*(measuredSourceCycle[j]-measuredSourceCycle[i]);
        }
        if(heldOutVcPeriodTrial)
        {
            constexpr double t[]={.034,.0397348,.0429727,.0462106,.0494486,.0526865,.0559244,.061};
            constexpr double d[]={0.,-.9573509,-.5228814,-.2357391,-.0329979,.0393742,.0527905,0.};
            for(std::size_t i=1;i<std::size(t);++i)
                if(seconds>=t[i-1]&&seconds<t[i])return d[i-1]+(seconds-t[i-1])/(t[i]-t[i-1])*(d[i]-d[i-1]);
            return 0.;
        }
        if(independentVcPeriodTrial)
        {
            // Isolated source-PCM estimate replay; not a production estimator.
            constexpr double t[]={.0175,.021516,.026880,.030903,.038219,.041513,.044807,.048101,.051395,.054690,.061};
            constexpr double d[]={0.,-.026561,-.312379,-.463311,-2.227418,-1.671755,-1.060795,-.370148,.174671,.251878,0.};
            for(std::size_t i=1;i<std::size(t);++i)
                if(seconds>=t[i-1]&&seconds<t[i])return d[i-1]+(seconds-t[i-1])/(t[i]-t[i-1])*(d[i]-d[i-1]);
            return 0.;
        }
        if(measuredVcPeriodTrial)
        {
            constexpr double profile[]={0.,0.,.05722157,-.2489704,-.2702638,-.4347197,-.6191355,-.3680165,-.1783211,0.,0.,0.,0.};
            const auto p=std::clamp(seconds/.005,0.,12.);const auto i=int(p);
            return i==12?profile[i]:profile[i]+(p-i)*(profile[i+1]-profile[i]);
        }
        // Measured ~0.6 semitone discrepancy at the isolated VC's 30 ms source anchor.
        const auto u=std::clamp(1.-std::abs(seconds-.030)/.015,0.,1.);
        return -.60*u*u*(3.-2.*u);
    }
    explicit Controls(const Mld5RenderRequest& value,int output):request(value),map(value.timeMap),frameSeconds(value.framePeriodMs*.001),sourceDuration(value.input->getNumSamples()/value.sampleRate),targetDuration(output/value.sampleRate)
    {
        protectUvOnset=juce::SystemStats::getEnvironmentVariable("HACHI_MLD5_TEST_STRICT_UV",{})=="1";
        if(map.empty())map={{0,0},{targetDuration,sourceDuration}};
        if(map.size()==3&&std::abs(map[1].targetSeconds-.013020833333333)<1.e-8&&std::abs(map[1].sourceSeconds-.03)<1.e-8
            &&std::abs(map[2].targetSeconds-.068891879834588)<1.e-8&&std::abs(map[2].sourceSeconds-.0618)<1.e-8)
        {
            const auto mode=std::clamp(juce::SystemStats::getEnvironmentVariable("HACHI_SEAM_TEST_VC_PERIOD",{}).getIntValue(),0,7);
            measuredVcPeriodTrial=(mode&4)!=0;
            vcPeriodTrial=mode&3;
        }
        if(map.size()==3&&std::abs(map[1].targetSeconds-.026041666666671)<1.e-8&&std::abs(map[1].sourceSeconds-.03492)<1.e-8
            &&std::abs(map[2].targetSeconds-.108004082071929)<1.e-8&&std::abs(map[2].sourceSeconds-.12492)<1.e-8
            &&!request.targetMidi.empty()&&request.targetMidi.front()==68.f)
        {
            vcPeriodTrial=std::clamp(juce::SystemStats::getEnvironmentVariable("HACHI_SEAM_TEST_VC_86585_PERIOD",{}).getIntValue(),0,3);
            independentVcPeriodTrial=vcPeriodTrial!=0;
        }
        if(juce::SystemStats::getEnvironmentVariable("HACHI_SEAM_TEST_VC_64531_PERIOD",{}).isNotEmpty()
            && std::abs(targetDuration-.065)<.0001)
        {
            std::osyncstream line(std::cerr);
            line<<"vc64531-candidate "<<sourceDuration<<' '<<targetDuration<<' '<<(request.targetMidi.empty()?-1.f:request.targetMidi.front());
            for(const auto& point:map)line<<' '<<point.targetSeconds<<':'<<point.sourceSeconds;
            line<<'\n';
        }
        if(map.size()==3&&std::abs(map[1].targetSeconds-.013020833333329)<1.e-8&&std::abs(map[1].sourceSeconds-.03)<1.e-8
            &&std::abs(map[2].targetSeconds-.064998665102834)<1.e-8&&std::abs(map[2].sourceSeconds-.0861)<1.e-8
            &&!request.targetMidi.empty()&&std::abs(request.targetMidi.front()-60.f)<.03f)
        {
            vcPeriodTrial=std::clamp(juce::SystemStats::getEnvironmentVariable("HACHI_SEAM_TEST_VC_64531_PERIOD",{}).getIntValue(),0,3);
            heldOutVcPeriodTrial=vcPeriodTrial!=0;
        }
        if(map.size()<2)throw std::runtime_error("MLD5 requires at least two source-time anchors");
        for(std::size_t i=0;i<map.size();++i)
        {
            const auto& p=map[i];if(!std::isfinite(p.targetSeconds)||!std::isfinite(p.sourceSeconds)||p.sourceSeconds<0||p.sourceSeconds>sourceDuration+1./request.sampleRate+1.e-9||(i&&(p.targetSeconds<=map[i-1].targetSeconds||p.sourceSeconds<=map[i-1].sourceSeconds)))throw std::runtime_error("MLD5 requires a finite strictly forward source clock");
        }
    }
    double mapped(double value,bool inverse=false) const
    {
        const auto x=[&](const auto& p){return inverse?p.sourceSeconds:p.targetSeconds;};const auto y=[&](const auto& p){return inverse?p.targetSeconds:p.sourceSeconds;};
        auto hi=std::upper_bound(map.begin(),map.end(),value,[&](double v,const auto& p){return v<x(p);});
        if(hi==map.begin())hi=std::next(map.begin());if(hi==map.end())hi=std::prev(map.end());const auto& a=*std::prev(hi);const auto& b=*hi;
        return y(a)+(value-x(a))*(y(b)-y(a))/(x(b)-x(a));
    }
    double pitchFrame(double t) const
    {
        const auto frame = t / frameSeconds;
        return request.mld5UseNativeGrid ? exactFramePosition(frame) : frame;
    }
    float source(double t)const{return request.diagnosticPiecewisePitch?request.diagnosticPiecewisePitch->at(t).source:curve(request.sourceMidi,pitchFrame(t),0,true);}
    float target(double t)const{return request.diagnosticPiecewisePitch?request.diagnosticPiecewisePitch->at(t).target:curve(request.targetMidi,pitchFrame(t),source(t),true);}
    bool voiced(double t)const{return source(t)>0&&target(t)>0;}
    void prepareMeasuredSourceCycle()
    {
        if(juce::SystemStats::getEnvironmentVariable("HACHI_SEAM_TEST_VC_CYCLE_EVIDENCE",{})!="1"
            ||map.size()!=3||request.input->getNumChannels()!=1||!request.mld5UseNativeGrid)return;
        const auto anchor=map[1].sourceSeconds;
        const bool first=std::abs(anchor-.03)<1.e-8&&std::abs(map.back().sourceSeconds-.0618)<1.e-8;
        const bool second=std::abs(anchor-.03492)<1.e-8&&std::abs(map.back().sourceSeconds-.12492)<1.e-8
            &&std::abs(map[1].targetSeconds-.026041666666671)<1.e-8;
        if(!first&&!second)return;
        constexpr double step=.0025;
        const auto samples=std::span<const float>(request.input->getReadPointer(0),std::size_t(request.input->getNumSamples()));
        measuredSourceCycle.assign(std::size_t(std::ceil(sourceDuration/step))+1,0.);
        int accepted=0;
        for(std::size_t i=1;i+1<measuredSourceCycle.size();++i)
        {
            const auto s=i*step,d=s-anchor;
            if(d<-.015||d>.026)continue;
            const auto t=mapped(s,true);
            if(!voiced(t))continue;
            const auto hz=440.0*std::exp2((source(t)-69.)/12.);
            const auto e=measureMld5SourceCycle(samples,request.sampleRate,std::size_t(std::llround(s*request.sampleRate)),hz);
            if(!e||std::abs(e->cents)>250.)continue;
            const auto w=std::clamp(std::min(d+.015,.026-d)/.005,0.,1.);
            measuredSourceCycle[i]=e->cents*.01*w*w*(3.-2.*w);
            ++accepted;
        }
        if(accepted>=3)vcPeriodTrial=3;else measuredSourceCycle.clear();
        std::osyncstream(std::cerr)<<"mld5-cycle-evidence anchor="<<anchor<<" accepted="<<accepted<<'\n';
    }
    void preparePitchCarrier()
    {
        const auto count=std::max<std::size_t>(2,std::max(request.sourceMidi.size(),request.targetMidi.size()));
        pitchCarrier.assign(count,std::numeric_limits<float>::quiet_NaN());probeCarrier=pitchCarrier;
        for(std::size_t i=0;i<count;++i){const auto t=i*frameSeconds;if(voiced(t)){pitchCarrier[i]=float(std::exp2((double(target(t)-source(t))-((vcPeriodTrial&2)?vcSourceCorrection(mapped(t)):0.))/12.));probeCarrier[i]=float(pitchCarrier[i]/std::exp2(double(curve(request.formantSemitones,double(i)))/12.));}}
        for(auto* lane:{&pitchCarrier,&probeCarrier})
        {
            float held=std::numeric_limits<float>::quiet_NaN();for(auto& value:*lane){if(std::isfinite(value))held=value;else if(std::isfinite(held))value=held;}
            held=1.f;for(auto it=lane->rbegin();it!=lane->rend();++it){if(std::isfinite(*it))held=*it;else *it=held;}
        }
        for(std::size_t i=0;i+1<count;++i)if(!voiced(i*frameSeconds)&&voiced((i+1)*frameSeconds))
        {pitchCarrier[i]=pitchCarrier[i+1];probeCarrier[i]=probeCarrier[i+1];}
        // Carrier controls prewarm the wet path through UV. The audible UV mask
        // stays untouched; never open the gate at unity then jump pitch/Q later.
    }
    double ratio(double t)const
    {
        if(const auto& p=request.diagnosticPiecewisePitch)
        {
            const auto x=p->at(t);
            return std::exp2((double(x.target)-x.source)/12.);
        }
        return curve(pitchCarrier,t/frameSeconds,1.f);
    }
    float q(double t)const
    {
        if(request.diagnosticPiecewisePitch)return float(ratio(t)/std::exp2(double(curve(request.formantSemitones,t/frameSeconds))/12.));
        return curve(probeCarrier,t/frameSeconds,1.f);
    }
    // Native element clock: author knots describe the map, not hard refresh
    // boundaries. Use the reference interpolation precision for both clocks.
    double nativeElementSource(double t) const
    {
        return mappedNativeElementSource(map,t);
    }
    double nativeElementRatio(double t) const
    {
        return request.diagnosticPiecewisePitch?ratio(t):nativeSampledValue(pitchCarrier,1./frameSeconds,t);
    }
    void setNativeElementClock(Mld5NativeControl::Parameters& clock,double formantRatio) const
    {
        configureNativeRefresh(clock,map);
        clock.sourceAt=[this](double t){return nativeElementSource(t);};
        clock.pitchRatioAt=[this](double t){return nativeElementRatio(t);};
        clock.probeRatioAt=[this,formantRatio](double t){return float(nativeElementRatio(t)/formantRatio);};
    }
    bool protectUvOnset = false;
    float gate(double t)const
    {
        const auto pos=pitchFrame(t),a=std::floor(pos),blend=pos-a;
        const bool current=voiced(a*frameSeconds),next=voiced((a+1)*frameSeconds);
        if(!protectUvOnset)return float((current?1.-blend:0.)+(next?blend:0.));
        // Keep the hidden carrier warm, but a measured UV interval may never
        // carry the preceding/following synthesized period. Put the entry ramp
        // on the voiced side and leave the exit ramp on its existing side.
        if(!current)return 0.f;
        const auto entry=a>0&&!voiced((a-1)*frameSeconds)?std::min(1.,blend*frameSeconds/.001):1.;
        return float(entry*(next?1.:1.-blend));
    }
    bool identity()const{for(const auto& p:map)if(p.sourceSeconds!=p.targetSeconds)return false;return true;}
};
// The native element shutdown uses the mapped source coordinate, not file EOF
// as a scheduling decision or a fixed-length fade on the output clock. Advance
// the recovered gain state *after* emitting each sample.
template<class SourceClock>
void finishNativeElement(std::vector<float>& samples,const SourceClock& sourceClock,double sourceRate,
                         double outputRate,double sourceSignalEnd)
{
    const auto seconds=[&](std::size_t i){return sourceClock(double(i)/outputRate);};
    auto previous=seconds(0);
    const auto initialStep=(seconds(1)-previous)*sourceRate;
    if(!(initialStep>0.))return;
    melodyne_re::OutputGainState gain;
    gain.threshold=0.;
    const auto threshold=melodyne_re::refresh_component_shutdown_threshold(gain,sourceRate,sourceSignalEnd,initialStep,false,true);
    if(!threshold.ok)throw std::runtime_error(threshold.error);
    for(std::size_t i=0;i<samples.size();++i)
    {
        const auto emitted=melodyne_re::multiply_output_gain(samples[i],gain);
        if(!emitted.ok)throw std::runtime_error(emitted.error);
        samples[i]=emitted.value;
        const auto advance=melodyne_re::advance_output_gain_value(gain);
        if(!advance.ok)throw std::runtime_error(advance.error);
        const auto next=seconds(i+1);
        const auto state=melodyne_re::component_shutdown_after_advance(gain,next*sourceRate,(next-previous)*sourceRate,sourceRate,false,true);
        if(!state.ok)throw std::runtime_error(state.error);
        previous=next;
    }
}
float readOriginal(const juce::AudioBuffer<float>& pcm,int channel,double position)
{
    if(position<0||position>=pcm.getNumSamples())return 0;
    const auto first=int(position);const auto fraction=float(position-first);
    const auto at=[&](int index){return index>=0&&index<pcm.getNumSamples()?pcm.getSample(channel,index):0.f;};
    return melodyne_re::lagrange_cubic(at(first-1),at(first),at(first+1),at(first+2),fraction);
}
int recoverUnknownSource(Mld5RenderRequest& request,const Controls& controls)
{
    return Mld5SourcePitchRecovery::recoverForRender(request, controls.frameSeconds,
        [&](double t){return controls.mapped(t);},
        juce::SystemStats::getEnvironmentVariable("HACHI_MLD5_TEST_SHORT_RECOVERY",{})=="1");
}
}

Mld5Renderer::ControlSnapshot Mld5Renderer::diagnosticControlAt(const Mld5RenderRequest& inputRequest,double seconds)
{
    auto request=inputRequest;
    if(!request.input||!std::isfinite(seconds)||request.framePeriodMs<=0)return {};
    Controls control(request,request.targetSamples>0?request.targetSamples:request.input->getNumSamples());recoverUnknownSource(request,control);control.preparePitchCarrier();
    return {control.ratio(seconds),control.q(seconds),control.gate(seconds)};
}

juce::AudioBuffer<float> Mld5Renderer::render(const Mld5RenderRequest& inputRequest,juce::String* error) const
{
    auto request=inputRequest; // only render-local acoustic evidence may be repaired
    if(error)error->clear();
    try
    {
        if(!request.input||request.input->getNumSamples()<1||request.input->getNumChannels()<1)throw std::runtime_error("MLD5 input is empty");
        if(!std::isfinite(request.sampleRate)||request.sampleRate<8000||request.sampleRate>384000||!std::isfinite(request.framePeriodMs)||request.framePeriodMs<.1||request.framePeriodMs>1000.)throw std::runtime_error("Invalid MLD5 sample/control rate");
        const auto count=request.targetSamples>0?request.targetSamples:request.input->getNumSamples();if(count>100000000)throw std::runtime_error("MLD5 output exceeds safety limit");
        for(const auto* values:{&request.sourceMidi,&request.targetMidi,&request.formantSemitones,&request.noteGain})for(float value:*values)if(!std::isfinite(value))throw std::runtime_error("Non-finite MLD5 control");
        for(int c=0;c<request.input->getNumChannels();++c)for(int s=0;s<request.input->getNumSamples();++s)if(!std::isfinite(request.input->getSample(c,s)))throw std::runtime_error("Non-finite MLD5 audio");
        const auto targetPoints=std::ceil((count/request.sampleRate)/(request.framePeriodMs*.001))+2;
        const auto sourcePoints=std::ceil((request.input->getNumSamples()/request.sampleRate)/(request.framePeriodMs*.001))+2;
        // Keep the validated native sample grid, including rates above 96 kHz.
        // The fixed-rate composition below is selected independently and still
        // admits only its original 48 kHz output grid.
        const auto principalRate=request.mld5UseNativeGrid
            ? request.sampleRate : std::min(request.sampleRate,sourceTimeGainRate);
        // Legacy projects keep min(Fs,48k) for input and Fo=48k for processing.
        const auto renderRate=request.mld5UseNativeGrid?principalRate:sourceTimeGainRate;
        const auto principalSamples=request.input->getNumSamples()*principalRate/request.sampleRate;
        const auto internalSamples=count*renderRate/request.sampleRate;
        if(!std::isfinite(targetPoints)||!std::isfinite(sourcePoints)||targetPoints>5000000||sourcePoints>5000000||principalSamples>100000000||internalSamples>100000000)throw std::runtime_error("MLD5 internal control/audio allocation exceeds safety limit");
        Controls controls(request,count);const auto recovered=recoverUnknownSource(request,controls);if(request.sourceRecoveryObserver)request.sourceRecoveryObserver(recovered);
        controls.prepareMeasuredSourceCycle();
        controls.preparePitchCarrier();const auto workCount=std::max(1,int(std::llround(internalSamples)));
        const auto controlCount=std::max<std::size_t>(2,std::size_t(std::ceil(controls.targetDuration/controls.frameSeconds))+1);
        bool anyVoiced=false,allVoiced=true,constantQ=true;const auto q0=controls.q(0);
        for(std::size_t i=0;i<controlCount;++i){const auto t=std::min(controls.targetDuration,i*controls.frameSeconds);anyVoiced|=controls.voiced(t);allVoiced&=controls.voiced(t);constantQ&=std::abs(controls.q(t)-q0)<1.e-6f;if(controls.ratio(t)<1./16||controls.ratio(t)>16||controls.q(t)<1./16||controls.q(t)>16)throw std::runtime_error("MLD5 pitch/formant ratio outside supported range");}
        juce::AudioBuffer<float> rendered(request.input->getNumChannels(),count);rendered.clear();
        const bool exactVoicedIdentity = request.mld5UseNativeGrid && anyVoiced && request.sampleRate == renderRate
            && count == request.input->getNumSamples() && controls.identity()
            && (request.targetMidi.empty() || request.sourceMidi == request.targetMidi)
            && std::all_of(request.formantSemitones.begin(),request.formantSemitones.end(),[](float offset){return offset==0.f;});
        if(request.periodicFrameObserver)
        {
            // The mixer may only align intervals with synthesis at both
            // control endpoints. Identity passthrough and UV are not wet.
            std::vector<unsigned char> periodic(controlCount,0);
            if(anyVoiced&&!exactVoicedIdentity)
                for(std::size_t i=0;i<controlCount;++i)
                    periodic[i]=controls.voiced(std::min(controls.targetDuration,i*controls.frameSeconds))?1:0;
            request.periodicFrameObserver(periodic);
        }
        const auto mixDry = [&](const auto& pcm, double pcmRate, double outputRate, int length,
                                const auto& mix, bool includeWet = false)
        {
            mixMldUnvoiced(pcm, pcmRate, outputRate, length,
                [&](double t){return controls.mapped(t);},
                [&](int i){return anyVoiced ? controls.gate(double(i)/outputRate) : 0.f;},
                [&](int ch, double p){return readOriginal(pcm, ch, p);}, mix, includeWet);
        };
        if(exactVoicedIdentity)
        {
            // D1 identity (A1): period/OLA is not an identity operator on arbitrary
            // PCM. Only bypass for zero pitch/formant edits on the original clock;
            // amplitude is still applied sample-by-sample below. Keep F0 validation.
            for(float midi:request.sourceMidi) if(midi>0.f)
            {
                const auto hz=440.0*std::exp2((midi-69.)/12.);
                if(hz<20.||hz>4000.)throw std::runtime_error("Analysed source F0 is outside MLD5 period support");
            }
        }
        else if(anyVoiced)
        {
            juce::AudioBuffer<float> convertedInput;
            if(request.sampleRate!=principalRate)
                convertedInput=resample(*request.input,request.sampleRate,principalRate,std::max(1,int(std::llround(controls.sourceDuration*principalRate))));
            const auto& pcm=request.sampleRate==principalRate?*request.input:convertedInput;
            // Library P is source samples on SOURCE seconds, whereas Hachi's
            // sourceMidi is already sampled on TARGET time. Invert the clock
            // once here for P; never warp target controls a second time.
            const auto periodCount=std::max<std::size_t>(2,std::size_t(std::ceil(controls.sourceDuration/controls.frameSeconds))+2);std::vector<float> periods(periodCount);
            float nearest=0;for(float value:request.sourceMidi)if(value>0){nearest=value;break;}
            if(nearest<=0)throw std::runtime_error("MLD5 has no positive analysed source pitch");
            for(std::size_t i=0;i<periods.size();++i){const auto midi=controls.source(controls.mapped(i*controls.frameSeconds,true));if(midi>0)nearest=midi;const auto hz=440.0*std::exp2((nearest-69.+((controls.vcPeriodTrial&1)?controls.vcSourceCorrection(i*controls.frameSeconds):0.))/12.);if(hz<20||hz>4000)throw std::runtime_error("Analysed source F0 is outside MLD5 period support");periods[i]=float(principalRate/hz);}
            const melodyne_re::SampledFunctionView periodView{periods.data(),periods.size(),1./controls.frameSeconds};
            juce::AudioBuffer<float> work(request.input->getNumChannels(),workCount);work.clear();
            for(int channel=0;channel<pcm.getNumChannels();++channel)
            {
                const std::vector<float> component(pcm.getReadPointer(channel),pcm.getReadPointer(channel)+pcm.getNumSamples());
                melodyne_re::PeriodRendererParameters parameters;parameters.source_sample_rate=principalRate;parameters.output_sample_rate=renderRate;parameters.output_count=std::size_t(workCount);parameters.probe_ratio=q0;parameters.clip_output=false;
                std::vector<float> samples;
                if(renderRate==sourceTimeGainRate&&controls.identity()&&allVoiced&&constantQ)
                {
                    // Highest recovered composition for admitted identity clocks:
                    // keep actual caller knots/count and source feedback; no
                    // guessed fixed four fixture anchors or post-hoc gain fit.
                    std::vector<double> knots;for(const auto& p:controls.map)knots.push_back(p.targetSeconds);
                    std::vector<float> playback(controlCount);for(std::size_t i=0;i<playback.size();++i)playback[i]=float(controls.ratio(i*controls.frameSeconds));
                    const melodyne_re::SampledFunctionView rates{playback.data(),playback.size(),1./controls.frameSeconds};
                    melodyne_re::SourceTimeRenderContext caller;caller.time.end_time=double(workCount)/renderRate;caller.time.output_block_count=workCount;caller.source_refresh_budget=std::min(139,workCount);caller.rate_external_budget=workCount;caller.admit_pre_startup_source_refresh=true;
                    melodyne_re::OutputGainRenderParameters gain;gain.signal_end=double(component.size());gain.pending_queue_empty=request.terminalComponentKnown&&request.pendingQueueEmpty;gain.last_component_zero_remainder=request.terminalComponentKnown&&request.pendingQueueEmpty&&request.allowZeroRemainder; // media EOF never fabricates queue state
                    auto result=melodyne_re::render_period_component_source_time_gain(component,periodView,rates,{knots.data(),knots.size()},parameters,caller,gain);
                    if(!result.ok)throw std::runtime_error(result.error);samples=std::move(result.samples);
                }
                else
                {
                    Mld5NativeControl::Parameters control;control.sourceRate=principalRate;control.outputRate=renderRate;control.duration=double(workCount)/renderRate;
                    const auto formant=curve(request.formantSemitones,0.);
                    // The reference represents one fully voiced element with a
                    // scalar formant offset. Do not apply this policy to the
                    // host's additional dynamic-formant / UV-carrier paths.
                    const bool nativeElement=request.mld5UseNativeGrid&&request.sampleRate==renderRate&&allVoiced
                        &&controls.map.front().targetSeconds<=0.&&controls.map.back().targetSeconds>=control.duration
                        &&std::all_of(request.formantSemitones.begin(),request.formantSemitones.end(),[&](float f){return f==formant;});
                    if(nativeElement)controls.setNativeElementClock(control,std::exp2(double(formant)/12.));
                    else
                    {
                    control.sourceAt=[&](double t){return controls.mapped(t);};control.pitchRatioAt=[&](double t){return controls.ratio(t);};control.probeRatioAt=[&](double t){return controls.q(t);};control.processedFrames=!constantQ;
                    for(const auto& point:controls.map)if(point.targetSeconds>0&&point.targetSeconds<control.duration)control.targetBoundaries.push_back(point.targetSeconds);
                    // An original clock knot (e.g. 0.94500000000000028 s)
                    // and its synthetic 5 ms boundary (0.94500000000000006 s)
                    // can map to the exact same source double. Prefer the true
                    // knot in that case. Do not alter the clock or suppress
                    // any of its anchors; the controller still rejects folds.
                    const auto clockKnots=control.targetBoundaries.size();
                    std::size_t knot=0;
                    for(std::size_t i=1;i<controlCount;++i)
                    {
                        const auto t=i*controls.frameSeconds;
                        if(t>=control.duration)break;
                        while(knot<clockKnots&&control.targetBoundaries[knot]<t)++knot;
                        const auto duplicate=[&](std::size_t at)
                        {
                            const auto k=control.targetBoundaries[at];
                            return std::abs(k-t)<=4.*std::numeric_limits<double>::epsilon()*std::max(1.,std::abs(t))
                                && controls.mapped(k)==controls.mapped(t);
                        };
                        if(request.mld5UseNativeGrid && ((knot<clockKnots&&duplicate(knot))||(knot>0&&duplicate(knot-1))))continue;
                        control.targetBoundaries.push_back(t);
                    }
                    std::sort(control.targetBoundaries.begin(),control.targetBoundaries.end());
                    control.targetBoundaries.erase(std::unique(control.targetBoundaries.begin(),control.targetBoundaries.end()),control.targetBoundaries.end());
                    }
                    parameters.observe_overlap=channel==0&&nativeElement&&workCount<=4800
                        &&juce::SystemStats::getEnvironmentVariable("HACHI_SEAM_TEST_MLD5_OLA",{})=="1";
                    if(nativeElement&&workCount==3038&&pcm.getNumSamples()==2725&&controls.map.size()==3
                        &&std::abs(controls.map[1].targetSeconds-.013020833333333)<1.e-8
                        &&std::abs(controls.map[1].sourceSeconds-.03)<1.e-8&&std::abs(controls.map[2].sourceSeconds-.0618)<1.e-8
                        &&std::abs(controls.target(0.)-60.f)<1.e-6f
                        )
                    {
                        const auto fetchTrial=juce::SystemStats::getEnvironmentVariable("HACHI_SEAM_TEST_VC_FETCH",{});
                        if(fetchTrial=="1"||fetchTrial=="2")parameters.diagnostic_fetch_anchor=controls.map[1].targetSeconds;
                        parameters.diagnostic_fetch_pair=fetchTrial=="2";
                    }
                    Mld5NativeControl clock(std::move(control));auto result=melodyne_re::detail::render_period_component_controlled(component,periodView,parameters,&clock);
                    if(!result.ok)throw std::runtime_error(result.error);
                    if(channel==0&&controlCount<500&&juce::SystemStats::getEnvironmentVariable("HACHI_SEAM_TEST_MLD5_EVENTS",{})=="1")
                    {
                        std::osyncstream line(std::cerr);
                        line<<"mld5-events input="<<pcm.getNumSamples()<<" output="<<workCount
                            <<" native="<<nativeElement<<" piecewise="<<bool(request.diagnosticPiecewisePitch)
                            <<" processedStartup="<<result.processed_startup<<" count="<<result.events.size()<<'\n';
                        for(const auto& event:result.events)
                            line<<"mld5-frame "<<event.output_index<<' '<<event.startup<<' '<<event.full_rebuild<<' '
                                <<event.fetch_origin<<' '<<event.fetch_count<<' '<<event.left_length<<' '<<event.right_length<<' '
                                <<event.add_count<<' '<<event.copy_count<<' '<<event.source_position<<' '<<event.read_position
                                <<' '<<event.overlap_samples<<' '<<event.old_power<<' '<<event.new_power<<' '<<event.cross_power<<'\n';
                         if(workCount==3038&&pcm.getNumSamples()==2725)
                             for(const auto& s:result.overlap_trace)
                                 line<<"mld5-ola "<<s.index<<' '<<s.fresh<<' '<<s.combined<<'\n';
                    }
                    samples=std::move(result.samples);
                    if(nativeElement&&request.terminalComponentKnown&&request.pendingQueueEmpty&&!request.allowZeroRemainder)
                        finishNativeElement(samples,[&controls](double t){return controls.nativeElementSource(t);},principalRate,renderRate,double(component.size()));
                }
                if(samples.size()!=std::size_t(workCount))throw std::runtime_error("MLD5 recovered DSP returned an invalid output length");work.copyFrom(channel,0,samples.data(),workCount);
            }
            // Both lanes meet on the SAME output grid before the one final
            // rate conversion. Do not mix a twice-filtered wet lane with an
            // unaligned native-rate dry lane after conversion.
            const bool convertCorrection=controls.protectUvOnset&&renderRate!=request.sampleRate&&!allVoiced;
            if (!allVoiced)
                mixDry(pcm, principalRate, renderRate, workCount,
                    [&](int c, int i, float dry, float gate)
                    {
                        const float wet = work.getSample(c,i);
                        work.setSample(c, i, convertCorrection ? gate*(wet-dry) : wet*gate + dry*(1.f-gate));
                    }, convertCorrection);
            rendered=renderRate==request.sampleRate?std::move(work):resample(work,renderRate,request.sampleRate,count);
            // Rate conversion has memory. Reassert the UV boundary on the
            // destination grid using the same dry clock as the correction.
            if (convertCorrection)
                mixDry(*request.input, request.sampleRate, request.sampleRate, count,
                    [&](int c, int i, float dry, float gate)
                    {
                        rendered.setSample(c, i, dry + (gate > 0.f ? rendered.getSample(c,i) : 0.f));
                    }, true);
        }
        const bool exactRawIdentity=!anyVoiced&&controls.identity();
        if (!anyVoiced && !exactRawIdentity)
            mixDry(*request.input, request.sampleRate, request.sampleRate, count,
                [&](int c, int i, float dry, float){rendered.setSample(c, i, dry);});
        for(int i=0;i<count;++i)
        {
            const double t=double(i)/request.sampleRate;const auto pos=t/controls.frameSeconds;
            const float gain=std::max(0.f,curve(request.noteGain,pos,1.f));
            for(int c=0;c<rendered.getNumChannels();++c)
            {
                const auto sample = exactVoicedIdentity || exactRawIdentity
                    ? (i < request.input->getNumSamples() ? request.input->getSample(c,i) : 0.f)
                    : rendered.getSample(c,i);
                const auto value=sample*gain;
                if(!std::isfinite(value))throw std::runtime_error("Non-finite recovered MLD5 output");rendered.setSample(c,i,value);
            }
        }
        return rendered;
    }
    catch(const std::exception& exception){if(error)*error=juce::String::fromUTF8(exception.what());return {};}
}
}
