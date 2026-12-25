#include "Mld5Renderer.h"
#include "NativeAnalysisCache.h"
#include "Mld5AnalysisBank.h"
#include "MldUvTransport.h"
#include "Mld5PiecewisePitch.h"
#include "Mld5SourceCycleEvidence.h"
#include "output_gain_control.hpp"
#include "Mld5NativeControl.h"
#include "Mld5SourcePitchRecovery.h"
#include "primitives.hpp"
#include <juce_audio_utils/juce_audio_utils.h>
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <iostream>
#include <mutex>
#include <sstream>

namespace hachi::backend
{
namespace
{
// Apple's libc++ does not expose std::osyncstream. Buffer the diagnostic text
// and serialise only the final write so concurrent renders stay atomic.
void writeDiagnostic(const std::ostringstream& stream)
{
    static std::mutex mutex;
    const std::scoped_lock lock(mutex);
    std::cerr << stream.str() << std::flush;
}

// The library's bounded SourceS + terminal-gain composition only accepts 48 kHz.
// The controlled period core accepts Fs/Fo as arguments. Use it directly on the
// requested PCM grid at ordinary rates; keep the existing rate bridge for
// >48 kHz until high-rate decimation has its own validation.
constexpr double sourceTimeGainRate = 48000.;
// Diagnostic only (default off). The recovered core takes the whole-support FFT
// branch whenever the spectral probe ratio Q is not 1, which forces full_rebuild
// on every frame and leaves the incremental "copy the previous period" branch
// unreachable. The Hachi adapter feeds the PITCH ratio R as Q, so a transposed
// owner always takes that branch. Forcing Q=1 selects the recovered incremental
// path so the two can be compared on the same request. It also drops the
// formant/probe shift, so this is a diagnostic, not a fix.
const bool forceQ1Probe=[]{
    return juce::SystemStats::getEnvironmentVariable("HACHI_MLD5_TEST_FORCE_Q1",{}).trim()=="1";}();
double exactFramePosition(double position)
{
    const auto nearest=std::round(position);
    const auto tolerance=4.*std::numeric_limits<double>::epsilon()*std::max(1.,std::abs(position));
    return std::abs(position-nearest)<=tolerance?nearest:position;
}
float curve(const std::vector<float>& values,double position,float fallback=0.f,bool voiced=false)
{
    if(values.empty())return fallback;
    if(voiced)position=exactFramePosition(position);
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
            std::ostringstream line;
            line<<"vc64531-candidate "<<sourceDuration<<' '<<targetDuration<<' '<<(request.targetMidi.empty()?-1.f:request.targetMidi.front());
            for(const auto& point:map)line<<' '<<point.targetSeconds<<':'<<point.sourceSeconds;
            line<<'\n';
            writeDiagnostic(line);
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
    float source(double t)const{return request.diagnosticPiecewisePitch?request.diagnosticPiecewisePitch->at(t).source:curve(request.sourceMidi,t/frameSeconds,0,true);}
    float target(double t)const{return request.diagnosticPiecewisePitch?request.diagnosticPiecewisePitch->at(t).target:curve(request.targetMidi,t/frameSeconds,source(t),true);}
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
            const auto hz=request.referencePitchHz*std::exp2((source(t)-69.)/12.);
            const auto e=measureMld5SourceCycle(samples,request.sampleRate,std::size_t(std::llround(s*request.sampleRate)),hz);
            if(!e||std::abs(e->cents)>250.)continue;
            const auto w=std::clamp(std::min(d+.015,.026-d)/.005,0.,1.);
            measuredSourceCycle[i]=e->cents*.01*w*w*(3.-2.*w);
            ++accepted;
        }
        if(accepted>=3)vcPeriodTrial=3;else measuredSourceCycle.clear();
        std::ostringstream line;
        line<<"mld5-cycle-evidence anchor="<<anchor<<" accepted="<<accepted<<'\n';
        writeDiagnostic(line);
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
        // Isolate envelope compensation from the pitch carrier. Avoid a
        // full Q=1 switch, which also changes the recovered kernel path.
        if(request.exportMix&&!request.diagnosticContinuousSession&&!request.diagnosticPiecewisePitch
            &&juce::SystemStats::getEnvironmentVariable("HACHI_MLD5_PROBE_KNEE",{}).trim()=="1"
            &&std::all_of(request.formantSemitones.begin(),request.formantSemitones.end(),[](float f){return f==0.f;}))
        {
            for(auto& q:probeCarrier)if(q>0.f&&q<.75f)
            {
                const double depth=12.*std::log2(.75/q);
                q=float(.75*std::exp2(-3.*std::tanh(depth/3.)/12.));
            }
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
        const auto pos=exactFramePosition(t/frameSeconds),a=std::floor(pos),blend=pos-a;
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
    const auto size=request.sourceMidi.size();if(size==0||request.targetMidi.size()!=size||request.sourceMidiHint.size()!=size||request.targetMidiIntent.size()!=size)return 0;
    bool eligible=false;for(std::size_t i=0;i<size;++i)eligible|=request.sourceMidi[i]==0&&request.targetMidi[i]==0&&request.sourceMidiHint[i]>0&&request.targetMidiIntent[i]>0;
    if(!eligible)return 0;
    int channel=0;double strongest=-1;for(int c=0;c<request.input->getNumChannels();++c){double power=0;for(int i=0;i<request.input->getNumSamples();++i){const auto v=request.input->getSample(c,i);power+=double(v)*v;}if(power>strongest){strongest=power;channel=c;}}
    const auto* data=request.input->getReadPointer(channel);const std::vector<float> pcm(data,data+request.input->getNumSamples());
    const bool shortWindow=juce::SystemStats::getEnvironmentVariable("HACHI_MLD5_TEST_SHORT_RECOVERY",{})=="1";
    acache::Key key("mld5-gap-f0-v1");key.add(pcm);key.add(request.sampleRate);key.add(controls.frameSeconds);key.add(shortWindow);
    key.add(request.sourceMidi);key.add(request.sourceMidiHint);
    std::vector<unsigned char> mask(size);
    for(size_t i=0;i<size;++i)mask[i]=request.targetMidi[i]==0&&request.targetMidiIntent[i]>0&&request.targetMidiIntent[i]<=127;
    key.add(mask);for(auto& p:controls.map){key.add(p.targetSeconds);key.add(p.sourceSeconds);}
    acache::Reader reader(key);std::vector<float> measured;
    if(reader.get(measured,size)&&measured.size()==size&&reader.done()&&std::all_of(measured.begin(),measured.end(),[](float v){return std::isfinite(v)&&v<=127.f;})){
        int count=0;for(size_t i=0;i<size;++i)if(mask[i]&&request.sourceMidi[i]==0&&measured[i]>0){
            request.sourceMidi[i]=measured[i];request.targetMidi[i]=request.targetMidiIntent[i];++count;}
        return count;
    }
    const auto recovered=Mld5SourcePitchRecovery::recover(pcm,request.sampleRate,controls.frameSeconds,[&](double t){return controls.mapped(t);},request.sourceMidiHint,request.targetMidiIntent,request.sourceMidi,request.targetMidi,{},
         shortWindow);
    acache::Writer writer;writer.put(request.sourceMidi);writer.save(key);
    return int(recovered.size());
}
}

Mld5Renderer::ControlSnapshot Mld5Renderer::diagnosticControlAt(const Mld5RenderRequest& inputRequest,double seconds)
{
    auto request=inputRequest;
    if(!request.input||!std::isfinite(seconds)||request.framePeriodMs<=0)return {};
    Controls control(request,request.targetSamples>0?request.targetSamples:request.input->getNumSamples());recoverUnknownSource(request,control);control.preparePitchCarrier();
    return {control.ratio(seconds),control.q(seconds),control.gate(seconds)};
}

juce::AudioBuffer<float> Mld5Renderer::renderSampledElement(const Mld5SampledElementRequest& request,juce::String* error) const
{
    if(error)error->clear();
    try
    {
        const auto* principal=request.principal;
        const auto rate=request.sampleRate;
        if(!principal||principal->getNumChannels()!=1||principal->getNumSamples()<1
            ||principal->getNumSamples()>100000000||!std::isfinite(rate)||rate<8000.||rate>384000.)
            throw std::runtime_error("Invalid MLD5 sampled element principal or sample rate");
        const auto valid=[](std::span<const float> lane,double resolution){
            return !lane.empty()&&lane.size()<=5000000&&std::isfinite(resolution)&&resolution>0.
                &&std::all_of(lane.begin(),lane.end(),[](float x){return std::isfinite(x)&&x>0.f;});
        };
        if(!valid(request.periods,request.periodResolution)||!valid(request.playbackRatios,request.ratioResolution))
            throw std::runtime_error("Invalid MLD5 original sampled function");
        const auto sibilant=request.outputAlignedSibilant;
        if(!std::isfinite(request.overallGain)||sibilant.size()>100000000
            ||!std::all_of(sibilant.begin(),sibilant.end(),[](float x){return std::isfinite(x);}))
            throw std::runtime_error("Invalid MLD5 output-aligned sibilant or gain");
        const int sourceCount=principal->getNumSamples();
        const bool defaultGrid=request.outputSampleRate==0.&&request.outputSampleCount==0;
        const auto outputRate=defaultGrid?rate:request.outputSampleRate;
        const int count=defaultGrid?sourceCount:request.outputSampleCount;
        if(!std::isfinite(outputRate)||outputRate<8000.||outputRate>384000.||count<1||count>100000000)
            throw std::runtime_error("Invalid MLD5 sampled element output grid");
        const auto duration=count/outputRate;
        const auto sourceDuration=sourceCount/rate;
        constexpr double endTolerance=1.e-12;
        if(request.timeMap.empty()&&std::abs(duration-sourceDuration)>endTolerance)
            throw std::runtime_error("Unequal MLD5 source/output durations require an explicit clock");
        const TimeMapPoint identity[]{{0.,0.},{duration,duration}};
        const auto map=request.timeMap.empty()?std::span<const TimeMapPoint>(identity):request.timeMap;
        if(map.size()<2||map.size()>1000000||map.front().targetSeconds!=0.||map.front().sourceSeconds!=0.
            ||std::abs(map.back().targetSeconds-duration)>endTolerance||std::abs(map.back().sourceSeconds-sourceDuration)>endTolerance)
            throw std::runtime_error("MLD5 sampled element requires a complete zero-origin source/output clock");
        for(std::size_t i=0;i<map.size();++i)
            if(!std::isfinite(map[i].targetSeconds)||!std::isfinite(map[i].sourceSeconds)
                ||(i&&(map[i].targetSeconds<=map[i-1].targetSeconds||map[i].sourceSeconds<=map[i-1].sourceSeconds)))
                throw std::runtime_error("MLD5 sampled element clock must be finite and strictly forward");
        const auto formantRatio=std::exp2(double(request.formantSemitones)/12.);
        if(!std::isfinite(formantRatio)||formantRatio<=0.)throw std::runtime_error("Invalid MLD5 sampled element formant");
        const auto sourceClock=[map](double t){return mappedNativeElementSource(map,t);};
        const auto* pcm=principal->getReadPointer(0);
        const std::vector<float> samples(pcm,pcm+sourceCount);
        if(!std::all_of(samples.begin(),samples.end(),[](float x){return std::isfinite(x);}))
            throw std::runtime_error("Non-finite MLD5 sampled element audio");
        Mld5AnalysisBank bank(samples,rate);
        melodyne_re::PeriodRendererParameters parameters;
        parameters.source_sample_rate=rate;
        parameters.output_sample_rate=outputRate;
        parameters.output_count=std::size_t(count);
        parameters.probe_ratio=float(request.playbackRatios.front()/formantRatio);
        const melodyne_re::SampledFunctionView periods{request.periods.data(),request.periods.size(),request.periodResolution};
        melodyne_re::PeriodRendererResult rendered;
        switch(request.rateControl)
        {
            case Mld5SampledElementRequest::RateControl::cachedSourceTime:
            {
                if(map.size()!=2||map.back().targetSeconds!=map.back().sourceSeconds)
                    throw std::runtime_error("MLD5 cached R requires a two-point identity clock");
                const melodyne_re::SampledFunctionView ratios{request.playbackRatios.data(),request.playbackRatios.size(),request.ratioResolution};
                rendered=melodyne_re::render_period_component_cached(samples,periods,ratios,parameters,std::min(count,int(outputRate*.00291)));
                break;
            }
            case Mld5SampledElementRequest::RateControl::targetTime:
            {
                Mld5NativeControl::Parameters control;
                control.sourceRate=rate;
                control.outputRate=outputRate;
                control.duration=duration;
                configureNativeRefresh(control,map);
                control.sourceAt=sourceClock;
                const auto at=[&request](double t){return nativeSampledValue(request.playbackRatios,request.ratioResolution,t);};
                control.pitchRatioAt=at;
                control.probeRatioAt=[at,formantRatio](double t){return float(at(t)/formantRatio);};
                Mld5NativeControl clock(std::move(control));
                rendered=melodyne_re::detail::render_period_component_controlled(samples,periods,parameters,&clock);
                break;
            }
            default: throw std::runtime_error("Unknown MLD5 sampled element clock");
        }
        if(!rendered.ok)throw std::runtime_error(rendered.error);
        if(rendered.samples.size()!=std::size_t(count))throw std::runtime_error("Invalid MLD5 sampled element output size");
        bank.commit();
        if(request.terminalAndQueueEmpty)
            finishNativeElement(rendered.samples,sourceClock,rate,outputRate,double(samples.size()));
        // Keep the reference mix order and float rounding. The independent
        // lane is truncated (or zero padded), not stretched or pitched.
        const auto gain=std::clamp(request.overallGain,0.f,4.f);
        juce::AudioBuffer<float> result(1,count);
        for(std::size_t i=0;i<rendered.samples.size();++i)
        {
            const auto principalSample=rendered.samples[i];
            volatile float mixed=i<sibilant.size()?principalSample+sibilant[i]:principalSample;
            const auto value=mixed*gain;
            if(!std::isfinite(value))throw std::runtime_error("Non-finite MLD5 sampled element mix");
            result.setSample(0,int(i),value);
        }
        return result;
    }
    catch(const std::exception& e){if(error)*error=juce::String::fromUTF8(e.what());return {};}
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
        const auto uvMode=juce::SystemStats::getEnvironmentVariable("HACHI_MLD_UV_TRANSPORT",{}).trim();
        // Unvoiced material must never take the mapped dry read. A source-time
        // map that happens to be identity (a pre-assembled splice buffer) is
        // still a resampling clock for a consonant; the allowance therefore
        // follows "there is UV material", not "the clock is warped".
        const bool allowUv=!allVoiced&&(!controls.identity()||request.forceUvClock)
            &&juce::SystemStats::getEnvironmentVariable("HACHI_MLD5_UV_NORESAMPLE",{}).trim()!="0";
        const bool separateUv=allowUv&&(uvMode.isEmpty()||uvMode=="2");
        const bool boundedUv=allowUv&&!request.diagnosticContinuousSession&&uvMode=="1";
        MldUvTransport transport;
        const auto uvRead=[&](int i){return transport.read(i,count,request.input->getNumSamples(),request.sampleRate,
            [&](int j){return controls.mapped(double(j)/request.sampleRate)*request.sampleRate;},
            [&](int j){return !anyVoiced||!controls.voiced(double(j)/request.sampleRate);});};
        const bool exactVoicedIdentity = request.mld5UseNativeGrid && anyVoiced && request.sampleRate == renderRate
            && count == request.input->getNumSamples() && controls.identity()
            && request.sourceMidi == request.targetMidi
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
        if(exactVoicedIdentity)
        {
            // D1 identity (A1): period/OLA is not an identity operator on arbitrary
            // PCM. Only bypass for zero pitch/formant edits on the original clock;
            // amplitude is still applied sample-by-sample below. Keep F0 validation.
            for(float midi:request.sourceMidi) if(midi>0.f)
            {
                const auto hz=request.referencePitchHz*std::exp2((midi-69.)/12.);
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
            // P is the measured source clock. Q, target carrier, envelopes and
            // synthesis state must never be replayed from a previous edit.
            acache::Key periodKey(controls.vcPeriodTrial||request.diagnosticPiecewisePitch?"":"mld5-period-v1");
            periodKey.add(principalRate);periodKey.add(request.referencePitchHz);periodKey.add(controls.frameSeconds);
            periodKey.add(controls.sourceDuration);periodKey.add(request.sourceMidi);
            for(auto& p:controls.map){periodKey.add(p.targetSeconds);periodKey.add(p.sourceSeconds);}
            acache::Reader cached(periodKey);
            if(!cached.raw(periods.data(),periods.size()*sizeof(float))||!cached.done()||
               !std::all_of(periods.begin(),periods.end(),[&](float p){return p>=principalRate/4000.-.001&&p<=principalRate/20.+.001;})){
                for(std::size_t i=0;i<periods.size();++i){const auto midi=controls.source(controls.mapped(i*controls.frameSeconds,true));if(midi>0)nearest=midi;const auto hz=request.referencePitchHz*std::exp2((nearest-69.+((controls.vcPeriodTrial&1)?controls.vcSourceCorrection(i*controls.frameSeconds):0.))/12.);if(hz<20||hz>4000)throw std::runtime_error("Analysed source F0 is outside MLD5 period support");periods[i]=float(principalRate/hz);}
                if(periodKey.enabled()){acache::Writer out;out.raw(periods.data(),periods.size()*sizeof(float));out.save(periodKey);}
            }
            const melodyne_re::SampledFunctionView periodView{periods.data(),periods.size(),1./controls.frameSeconds};
            // Supply interpolation/FFT lookahead beyond a cropped voiced tail.
            // No timeline extension, borrowing from the next phone or UV loops.
            int supportPeriod=0;
            const auto supportMode=juce::SystemStats::getEnvironmentVariable("HACHI_MLD5_PERIOD_SUPPORT",{}).trim();
            if(request.exportMix&&!request.diagnosticContinuousSession&&!request.terminalComponentKnown
                &&(supportMode=="1"||supportMode=="guarded"))
            {
                const int n=pcm.getNumSamples();
                const int predicted=int(std::lround(periods.back()));
                if(predicted>=8&&n>=4*predicted&&controls.voiced(controls.targetDuration-1./renderRate)
                    &&controls.voiced(controls.mapped((n-3.*predicted)/principalRate,true)))
                {
                    double best=.88;
                    const int radius=std::max(1,predicted/10);
                    for(int lag=predicted-radius;lag<=predicted+radius;++lag)
                    {
                        double xx=0.,yy=0.,xy=0.;
                        for(int ch=0;ch<pcm.getNumChannels();++ch)
                        {
                            const auto* p=pcm.getReadPointer(ch);
                            for(int i=n-2*predicted;i<n;++i)
                            {
                                const double x=p[i],y=p[i-lag];xx+=x*x;yy+=y*y;xy+=x*y;
                            }
                        }
                        if(std::min(xx,yy)<.0001*predicted)continue;
                        const double score=2.*xy/(xx+yy);
                        if(score>best){best=score;supportPeriod=lag;}
                    }
                }
            }
            juce::AudioBuffer<float> work(request.input->getNumChannels(),workCount);work.clear();
            for(int channel=0;channel<pcm.getNumChannels();++channel)
            {
                std::vector<float> component(pcm.getReadPointer(channel),pcm.getReadPointer(channel)+pcm.getNumSamples());
                if(supportPeriod>0&&supportMode=="1")
                {
                    const int n=pcm.getNumSamples();component.resize(n+2*supportPeriod);
                    for(int i=n;i<int(component.size());++i)component[i]=component[i-supportPeriod];
                }
                Mld5AnalysisBank bank(component,principalRate);
                melodyne_re::PeriodRendererParameters parameters;parameters.source_sample_rate=principalRate;parameters.output_sample_rate=renderRate;parameters.output_count=std::size_t(workCount);parameters.probe_ratio=forceQ1Probe?1.f:q0;parameters.clip_output=false;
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
                    control.sourceAt=[&](double t){return controls.mapped(t);};control.pitchRatioAt=[&](double t){return controls.ratio(t);};control.probeRatioAt=[&](double t){return forceQ1Probe?1.f:controls.q(t);};control.processedFrames=!constantQ&&!forceQ1Probe;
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
                        if((knot<clockKnots&&duplicate(knot))||(knot>0&&duplicate(knot-1)))continue;
                        control.targetBoundaries.push_back(t);
                    }
                    std::sort(control.targetBoundaries.begin(),control.targetBoundaries.end());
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
                    const bool guarded=supportMode=="guarded"&&supportPeriod>0&&pcm.getNumChannels()==1;
                    Mld5NativeControl clock(guarded?control:std::move(control));auto result=melodyne_re::detail::render_period_component_controlled(component,periodView,parameters,&clock);
                    if(!result.ok)throw std::runtime_error(result.error);
                    if(guarded&&result.samples.size()==std::size_t(workCount))
                    {
                        // Only retry if a large, isolated discontinuity is followed by
                        // a sustained collapse. Validate the whole window, not just
                        // the old spike: a shifted click is not an improvement.
                        const auto width=std::min(workCount-1,int(renderRate*.006));
                        const auto& x=result.samples;
                        int cut=workCount;
                        while(cut>workCount-width&&std::abs(x[cut-1])<.012f)--cut;
                        if(cut>workCount-width&&workCount-cut>=int(renderRate*.00025)&&std::abs(x[cut-1])>.025f)
                        {
                            const auto step=[&](const auto& y){
                                float peak=0.f;
                                for(int i=workCount-width;i<workCount;++i)
                                    peak=std::max(peak,std::abs(y[i]-y[i-1]));
                                return peak;
                            };
                            const auto before=step(x);
                            if(before>.025f)
                            {
                                const int n=pcm.getNumSamples();component.resize(n+2*supportPeriod);
                                for(int i=n;i<int(component.size());++i)component[i]=component[i-supportPeriod];
                                Mld5NativeControl retryClock(std::move(control));
                                auto retry=melodyne_re::detail::render_period_component_controlled(component,periodView,parameters,&retryClock);
                                if(retry.ok&&retry.samples.size()==x.size())
                                {
                                    const int fade=std::max(2,int(renderRate*.0006));
                                    for(int i=workCount-width;i<workCount;++i)
                                    {
                                        const float u=std::min(1.f,float(i-workCount+width)/fade);
                                        const float v=std::min(1.f,float(workCount-1-i)/fade);
                                        retry.samples[i]=x[i]+(retry.samples[i]*v*v*(3.f-2.f*v)-x[i])*u*u*(3.f-2.f*u);
                                    }
                                    if(step(retry.samples)<before*.7f&&std::abs(retry.samples.back())<1.e-6f)
                                        std::copy(retry.samples.end()-width,retry.samples.end(),result.samples.end()-width);
                                }
                            }
                        }
                    }
                    if(channel==0&&controlCount<500&&juce::SystemStats::getEnvironmentVariable("HACHI_SEAM_TEST_MLD5_EVENTS",{})=="1")
                    {
                        std::ostringstream line;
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
                        writeDiagnostic(line);
                    }
                    samples=std::move(result.samples);
                    if(nativeElement&&request.terminalComponentKnown&&request.pendingQueueEmpty&&!request.allowZeroRemainder)
                        finishNativeElement(samples,[&controls](double t){return controls.nativeElementSource(t);},principalRate,renderRate,double(component.size()));
                }
                if(samples.size()!=std::size_t(workCount))throw std::runtime_error("MLD5 recovered DSP returned an invalid output length");work.copyFrom(channel,0,samples.data(),workCount);
                bank.commit();
            }
            if(separateUv)
                rendered=renderRate==request.sampleRate?std::move(work):resample(work,renderRate,request.sampleRate,count);
            else
            {
            // Both lanes meet on the SAME output grid before the one final
            // rate conversion. Do not mix a twice-filtered wet lane with an
            // unaligned native-rate dry lane after conversion.
            const bool convertCorrection=(controls.protectUvOnset||boundedUv)&&renderRate!=request.sampleRate&&!allVoiced;
            // Diagnostic only: 'wet' / 'dry' force the UV gate fully open or fully
            // closed, so a wet/dry phase cancellation inside the ramp shows up.
            const auto gateMode=juce::SystemStats::getEnvironmentVariable("HACHI_MLD5_TEST_GATE_MODE",{}).toLowerCase();
            // Diagnostic: smooth the wet/dry gate with a one-pole of the given
            // time constant, so the dry insertion cannot step the waveform.
            const auto gateSmoothMs=[&request]{
                if(request.diagnosticContinuousSession)return 0.0;
                const auto text=juce::SystemStats::getEnvironmentVariable("HACHI_MLD5_TEST_GATE_MS",{});
                if(text.trim()=="0")return 0.0;
                const auto ms=text.isEmpty()?(request.exportMix?8.0:0.0):text.getDoubleValue();
                return std::isfinite(ms)&&ms>0.0?std::clamp(ms,1.0,50.0):0.0;
            }();
            const auto gateAlpha=gateSmoothMs>0.0
                ?1.0-std::exp(-1.0/(renderRate*gateSmoothMs*.001)):1.0;
            float smoothedGate=-1.f;
            // Diagnostic: the dry lane is the raw recording while the wet lane is
            // re-synthesised with its own phase. Mixing them unaligned cancels at
            // mask=0.5, which shows up as an energy dip. Estimate one bounded lag
            // per owner and align the dry lane before mixing.
            double dryLagSamples=0.;
            // Default ON: aligning the dry lane to the wet phase never regressed a
            // measured metric. Set the variable to 0 to restore the old mix.
            static const bool dryAlign=[]{
                return false;
            }();
            const bool useDryAlign=[](const Mld5RenderRequest& r){
                const auto text=juce::SystemStats::getEnvironmentVariable("HACHI_MLD5_TEST_DRY_ALIGN",{});
                if(text.trim()=="0")return false;
                if(text.trim()=="1")return true;
                // Default: only the offline export path, so direct renderer calls
                // (and their bit-exact clock contract) keep their exact mix.
                return r.exportMix;
            }(request);
            juce::ignoreUnused(dryAlign);
            if(useDryAlign&&!allVoiced)
            {
                const auto probe=std::min(workCount,std::max(256,int(renderRate*.05)));
                const auto start=std::max(0,(workCount-probe)/2);
                const auto maxLag=std::max(2,int(renderRate*.001));
                double best=-1e300;int bestLag=0;
                for(int lag=-maxLag;lag<=maxLag;lag+=2)
                {
                    double acc=0.;
                    for(int i=start;i<start+probe;i+=8)
                    {
                        const auto t=double(i)/renderRate;
                        const auto src=controls.mapped(t)*principalRate+double(lag);
                        double dry=0.;for(int c=0;c<work.getNumChannels();++c)dry+=readOriginal(pcm,c,src);
                        acc+=double(work.getSample(0,i))*dry;
                    }
                    if(acc>best){best=acc;bestLag=lag;}
                }
                dryLagSamples=double(bestLag);
            }
             // The dry lane must not be resampled. Melodyne's own time change moves
             // whole periods (07_period_synthesis §3.0/§3.4); the envelope is
             // untouched unless Q != 1. Reading the original through the time map
             // rescales it: measured on real consonants, 2-4 kHz moves +13.7 dB
             // under a 45% stretch and -23.7 dB under a 60% one, while the vowels
             // stay within +-3 dB. So anchor the dry read at each entry into an
             // unpitched span and advance it 1:1 from there.
             // HACHI_MLD5_UV_NORESAMPLE=0 restores the mapped read.
             // Enabled by default: this is the user-confirmed fix (distorted
             // consonants largely gone). HACHI_MLD5_UV_NORESAMPLE=0 restores the
             // old mapped read, which resampled the consonant and shifted its
             // spectral envelope by up to +13.7 dB.
             static const bool dryNoResample=[]{
                 const auto text=juce::SystemStats::getEnvironmentVariable(
                     "HACHI_MLD5_UV_NORESAMPLE",{});
                 return text.trim()!="0";
             }();
             double dryAnchorPosition=controls.mapped(0.0)*principalRate+dryLagSamples;
             double dryAnchorTime=0.0;
             bool dryWasUnvoiced=false;
             bool dryAnchoring=false;
             for(int i=0;i<workCount;++i){const auto t=double(i)/renderRate;auto gate=controls.gate(t);
                 if(gateMode=="wet")gate=1.f;else if(gateMode=="dry")gate=0.f;
                 if(gateSmoothMs>0.0)
                 {
                     // Asymmetric: fast when opening (wet), slow when closing, so a
                     // hard step to the dry lane is softened without widening the
                     // mixed region that confuses the periodic tracker.
                     static const bool asymGate=[]{
                         const auto text=juce::SystemStats::getEnvironmentVariable("HACHI_MLD5_TEST_GATE_ASYM",{});
                         if(text.trim()=="0")return false;
                         if(text.trim()=="1")return true;
                         return true;
                     }();
                     const auto fastAlpha=asymGate?1.0-std::exp(-1.0/(renderRate*.001)):gateAlpha;
                     if(smoothedGate<0.f)smoothedGate=gate;
                     else
                     {
                         const auto alpha=gate>=smoothedGate?fastAlpha:gateAlpha;
                         smoothedGate=float(double(smoothedGate)+(double(gate)-double(smoothedGate))*alpha);
                     }
                     gate=smoothedGate;
                 }
                 static const bool eqGate=[]{
                     const auto text=juce::SystemStats::getEnvironmentVariable("HACHI_MLD5_TEST_EQGATE",{});
                     return text.trim()=="1";
                 }();
                 const auto gWet=eqGate?std::sin(gate*1.5707963267948966f):gate;
                 const auto gDry=eqGate?std::cos(gate*1.5707963267948966f):1.f-gate;
                 // Diagnostic: the recovered decoder's first frames are a startup
                 // transient that can be near-silent even when the recording is
                 // loud. Keep the dry lane dominant for a short ramp so an owner
                 // never begins with a hole.
                 static const double startupDryMs=[]{
                     const auto text=juce::SystemStats::getEnvironmentVariable(
                         "HACHI_MLD5_TEST_STARTUP_DRY_MS",{});
                     const auto ms=text.getDoubleValue();
                     return std::isfinite(ms)&&ms>0.0?std::clamp(ms,1.0,30.0):0.0;
                 }();
                 const auto wetShare=startupDryMs>0.0
                     ?std::min(gWet,float(t/(startupDryMs*.001)>1.0?1.0:t/(startupDryMs*.001)))
                     :gWet;
                 const auto dryShare=startupDryMs>0.0?std::max(0.f,1.f-wetShare):gDry;
                 double dryPosition=controls.mapped(t)*principalRate+dryLagSamples;
                 if(dryNoResample&&!boundedUv)
                 {
                     const bool unvoiced=dryShare>=0.5f;
                     // Only deviate from the time map where it would actually
                     // resample. A span whose local rate is already 1:1 keeps the
                     // exact mapped position, so the clock contract still holds.
                     const auto localRate=[](const Controls& c,double at)
                     {
                         constexpr double e=1.e-4;
                         return (c.mapped(at+e)-c.mapped(at-e))/(2.0*e);
                     }(controls,t);
                     const bool needsAnchoring=std::abs(localRate-1.0)>0.02;
                     if(unvoiced&&!dryWasUnvoiced)
                     {
                         dryAnchorPosition=dryPosition;
                         dryAnchorTime=t;
                         dryAnchoring=needsAnchoring;
                     }
                     else if(unvoiced&&dryAnchoring)
                         dryPosition=dryAnchorPosition+(t-dryAnchorTime)*principalRate;
                     dryWasUnvoiced=unvoiced;
                 }
                 const bool nativeUv=boundedUv&&renderRate==request.sampleRate&&!controls.voiced(t);
                 const auto taps=nativeUv?uvRead(i):MldUvTransport::Read{};
                 for(int c=0;c<work.getNumChannels();++c){const auto dry=nativeUv?taps.sample(pcm.getReadPointer(c)):readOriginal(pcm,c,dryPosition);work.setSample(c,i,convertCorrection?gate*(work.getSample(c,i)-dry):work.getSample(c,i)*wetShare+dry*dryShare);}}
            // Every rendered sample currently ends on a non-zero value and is then
            // followed by silence, which is a click at the end of every owner.
            // Taper the tail. It sits inside the owner's handover, so the mix does
            // not lose energy. Continuous sessions keep their bit-exact contract.
            // HACHI_MLD5_TEST_TERMINAL_FADE_MS=0 disables.
            // Continuous sessions keep their bit-exact contract, and direct
            // renderer calls (exportMix false) keep the exact mix their identity
            // tests require, so only host-routed owners are tapered.
            if(request.exportMix&&!request.diagnosticContinuousSession)
            {
                static const double terminalFadeMs=[]{
                    const auto text=juce::SystemStats::getEnvironmentVariable(
                        "HACHI_MLD5_TEST_TERMINAL_FADE_MS",{});
                    if(text.trim()=="0")return 0.0;
                    const auto ms=text.getDoubleValue();
                    // Opt-in: the continuous-session identity contract compares a
                    // split render against an unsplit one, so a taper applied to
                    // only one of them breaks it. Enable with an explicit value.
                    return std::isfinite(ms)&&ms>0.0?std::clamp(ms,0.5,20.0):0.0;
                }();
                if(terminalFadeMs>0.0&&workCount>4)
                {
                    const auto fadeSamples=std::min(workCount,
                        std::max(2,int(std::llround(terminalFadeMs*.001*renderRate))));
                    for(int i=0;i<fadeSamples;++i)
                    {
                        const auto phase=1.0-double(i)/double(fadeSamples);
                        const auto gain=static_cast<float>(phase*phase*(3.0-2.0*phase));
                        for(int c=0;c<work.getNumChannels();++c)
                            work.setSample(c,workCount-1-i,work.getSample(c,workCount-1-i)*gain);
                    }
                }
            }
            rendered=renderRate==request.sampleRate?std::move(work):resample(work,renderRate,request.sampleRate,count);
             // Resampling has memory. Convert only the synthesis correction,
             // then reassert its UV boundary on the destination grid. The dry
             // lane keeps its original source rate and unmodified time map.
             if(convertCorrection)for(int i=0;i<count;++i)
             {
                 const auto t=double(i)/request.sampleRate,source=controls.mapped(t)*request.sampleRate;
                  const bool wet=controls.gate(t)>0.f;
                  const bool useUv=boundedUv&&!controls.voiced(t);
                  const auto taps=useUv?uvRead(i):MldUvTransport::Read{};
                  for(int c=0;c<rendered.getNumChannels();++c)
                  {
                      const float dry=readOriginal(*request.input,c,source);
                      const float base=useUv?taps.sample(request.input->getReadPointer(c)):dry;
                      const float correction=wet?rendered.getSample(c,i):0.f;
                      rendered.setSample(c,i,base+(useUv&&wet?controls.gate(t)*(dry-base):0.f)+correction);
                  }
              }
            }
        }
        if(separateUv)
            mixMldUvSpans(rendered,*request.input,request.sampleRate,
                [&](int j){return controls.mapped(double(j)/request.sampleRate)*request.sampleRate;},
                [&](int j){return anyVoiced&&controls.voiced(double(j)/request.sampleRate);},
                juce::SystemStats::getEnvironmentVariable("HACHI_MLD_UV_RELEASE",{}).trim()=="1",
                juce::SystemStats::getEnvironmentVariable("HACHI_MLD_UV_POWER",{}).trim()=="1");
        // An entirely UV source requires no periodic synthesis. Its original
        // audible mask remains independent of hidden carrier preparation.
        const bool exactRawIdentity=!anyVoiced&&controls.identity();
        for(int i=0;i<count;++i)
        {
            const double t=double(i)/request.sampleRate;const auto pos=t/controls.frameSeconds;
             const float gain=std::clamp(curve(request.noteGain,pos,1.f),0.f,4.f);
             const auto taps=boundedUv&&!anyVoiced?uvRead(i):MldUvTransport::Read{};
            for(int c=0;c<rendered.getNumChannels();++c)
            {
                 const auto sample=exactVoicedIdentity?request.input->getSample(c,i):(anyVoiced||separateUv)?rendered.getSample(c,i):exactRawIdentity?(i<request.input->getNumSamples()?request.input->getSample(c,i):0.f):boundedUv?taps.sample(request.input->getReadPointer(c)):readOriginal(*request.input,c,controls.mapped(t)*request.sampleRate);
                const auto value=sample*gain;
                if(!std::isfinite(value))throw std::runtime_error("Non-finite recovered MLD5 output");rendered.setSample(c,i,value);
            }
        }
        // A finite periodic read can exhaust its support before the scheduled
        // end. Guard the actual cut, not every note edge. Never touch an
        // unvoiced release, passthrough PCM, or a shared continuous session.
        if(request.exportMix&&anyVoiced&&!exactVoicedIdentity&&!request.diagnosticContinuousSession
            &&juce::SystemStats::getEnvironmentVariable("HACHI_MLD5_CUT_GUARD",{}).trim()=="1")
        {
            const int width=std::max(8,int(std::round(request.sampleRate*.0015)));
            const int floorIndex=std::max(width,count-int(std::round(request.sampleRate*.004)));
            int cut=count;
            const auto peak=[&](int i){
                float v=0.f;
                for(int ch=0;ch<rendered.getNumChannels();++ch)v=std::max(v,std::abs(rendered.getSample(ch,i)));
                return v;
            };
            // Interpolation ringing is not voiced support. Require an abrupt
            // collapse into a quiet suffix, not a normal zero crossing.
            while(cut>floorIndex&&peak(cut-1)<.005f)--cut;
            if(cut>=floorIndex&&cut<count-3&&peak(cut-1)>.025f
                &&controls.voiced(double(cut-1)/request.sampleRate)&&controls.voiced(double(cut-width)/request.sampleRate))
            {
                for(int i=0;i<width;++i)
                {
                    const float t=float(i)/float(width-1),gain=t*t*(3.f-2.f*t);
                    for(int ch=0;ch<rendered.getNumChannels();++ch)
                        rendered.setSample(ch,cut-1-i,rendered.getSample(ch,cut-1-i)*gain);
                }
            }
        }
        // A recording can carry a silent stretch inside its own region. While it
        // plays the owner is inaudible and the mix drops into a hole. Fill that
        // stretch by looping the owner's own preceding audio: the material comes
        // from before the silence in the same recording, so no neighbouring
        // consonant is pulled in.
        const auto silenceHoldMs=[&request]{
            if(request.diagnosticContinuousSession)return 0.0;
            const auto text=juce::SystemStats::getEnvironmentVariable("HACHI_MLD5_TEST_SILENCE_HOLD_MS",{});
            const auto ms=text.getDoubleValue();
            return std::isfinite(ms)&&ms>0.0?std::clamp(ms,5.0,60.0):0.0;
        }();
        if(silenceHoldMs>0.0&&rendered.getNumSamples()>0)
        {
            const auto rate=request.sampleRate;
            const auto frame=int(std::max(1LL,static_cast<long long>(std::lround(rate*0.005))));
            const auto total=rendered.getNumSamples();
            const auto frames=int(total/frame);
            std::vector<float> env(std::size_t(frames),0.f);
            double sum=0.;
            for(int f=0;f<frames;++f)
            {
                double acc=0.;
                for(int c=0;c<rendered.getNumChannels();++c)
                    for(int i=0;i<frame;++i){const auto v=double(rendered.getSample(c,f*frame+i));acc+=v*v;}
                env[std::size_t(f)]=float(std::sqrt(acc/std::max(1,frame*rendered.getNumChannels())));
                sum+=env[std::size_t(f)];
            }
            const auto mean=float(sum/std::max(1,frames));
            if(mean>1.e-4f)
            {
                const auto threshold=0.2f*mean;
                const auto maxRun=int(std::ceil(silenceHoldMs/1000.0*rate/frame));
                int f=0;
                while(f<frames)
                {
                    if(env[std::size_t(f)]>threshold){++f;continue;}
                    int end=f;
                    while(end<frames&&env[std::size_t(end)]<=threshold)++end;
                    const auto run=end-f;
                    if(run>=6&&run<=maxRun)
                    {
                        const auto runLen=run*frame;
                        // Leading silence: fill from the owner audio that follows it.
                        const auto headFill=(f==0);
                        const auto sourceEnd=headFill?(end*frame):(f*frame);
                        const auto sourceStart=headFill?sourceEnd:std::max(0,sourceEnd-runLen);
                        const auto available=headFill
                            ?std::min(runLen,std::max(0,total-sourceEnd))
                            :(sourceEnd-sourceStart);
                        if(available>frame)
                        {
                            const auto fade=std::max(1,int(rate*0.002));
                            for(int i=0;i<runLen;++i)
                            {
                                const auto target=sourceEnd+i;
                                if(target>=total)break;
                                const auto source=sourceStart+(i%available);
                                const auto ramp=float(std::min(1.0,double(i)/double(fade)))*
                                    float(std::min(1.0,double(runLen-i)/double(fade)));
                                for(int c=0;c<rendered.getNumChannels();++c)
                                {
                                    const auto held=rendered.getSample(c,source);
                                    rendered.setSample(c,target,rendered.getSample(c,target)*(1.f-ramp)+held*ramp);
                                }
                            }
                        }
                    }
                    f=end;
                }
            }
        }
        return rendered;
    }
    catch(const std::exception& exception){if(error)*error=juce::String::fromUTF8(exception.what());return {};}
}
}
