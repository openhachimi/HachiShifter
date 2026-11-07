#include "Mld5Renderer.h"
#include "output_gain_control.hpp"
#include "Mld5NativeControl.h"
#include "Mld5SourcePitchRecovery.h"
#include "primitives.hpp"
#include <juce_cryptography/juce_cryptography.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace hachi::backend
{
namespace
{
constexpr double renderRate=48000.;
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
struct Controls
{
    const Mld5RenderRequest& request;
    std::vector<TimeMapPoint> map;
    double frameSeconds,sourceDuration,targetDuration;
    std::vector<float> pitchCarrier,probeCarrier;
    explicit Controls(const Mld5RenderRequest& value,int output):request(value),map(value.timeMap),frameSeconds(value.framePeriodMs*.001),sourceDuration(value.input->getNumSamples()/value.sampleRate),targetDuration(output/value.sampleRate)
    {
        if(map.empty())map={{0,0},{targetDuration,sourceDuration}};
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
    float source(double t)const{return curve(request.sourceMidi,t/frameSeconds,0,true);}
    float target(double t)const{return curve(request.targetMidi,t/frameSeconds,source(t),true);}
    bool voiced(double t)const{return source(t)>0&&target(t)>0;}
    void preparePitchCarrier()
    {
        const auto count=std::max<std::size_t>(2,std::max(request.sourceMidi.size(),request.targetMidi.size()));
        pitchCarrier.assign(count,std::numeric_limits<float>::quiet_NaN());probeCarrier=pitchCarrier;
        for(std::size_t i=0;i<count;++i){const auto t=i*frameSeconds;if(voiced(t)){pitchCarrier[i]=float(std::exp2(double(target(t)-source(t))/12.));probeCarrier[i]=float(pitchCarrier[i]/std::exp2(double(curve(request.formantSemitones,double(i)))/12.));}}
        for(auto* lane:{&pitchCarrier,&probeCarrier})
        {
            float held=std::numeric_limits<float>::quiet_NaN();for(auto& value:*lane){if(std::isfinite(value))held=value;else if(std::isfinite(held))value=held;}
            held=1.f;for(auto it=lane->rbegin();it!=lane->rend();++it){if(std::isfinite(*it))held=*it;else *it=held;}
        }
        for(std::size_t i=0;i+1<count;++i)if(!voiced(i*frameSeconds)&&voiced((i+1)*frameSeconds))
        {pitchCarrier[i]=pitchCarrier[i+1];probeCarrier[i]=probeCarrier[i+1];}
        // 音MAD/人力 projects deliberately drag notes 4+ octaves (e.g. MIDI 79
        // -> 25).  The DSP supports 1/16..16; one such note used to throw and
        // silence the whole track render.  Hold the extreme note at the limit.
        for(auto* lane:{&pitchCarrier,&probeCarrier})for(auto& value:*lane)value=std::clamp(value,1.f/16.f,16.f);
        // Carrier controls prewarm the wet path through UV. The audible UV mask
        // stays untouched; never open the gate at unity then jump pitch/Q later.
    }
    double ratio(double t)const{return curve(pitchCarrier,t/frameSeconds,1.f);}
    float q(double t)const{return curve(probeCarrier,t/frameSeconds,1.f);}
    float gate(double t)const{const auto pos=t/frameSeconds,a=std::floor(pos),blend=pos-a;return float((voiced(a*frameSeconds)?1.-blend:0.)+(voiced((a+1)*frameSeconds)?blend:0.));}
    bool identity()const{for(const auto& p:map)if(p.sourceSeconds!=p.targetSeconds)return false;return true;}
};
float readOriginal(const juce::AudioBuffer<float>& pcm,int channel,double position)
{
    if(position<0||position>=pcm.getNumSamples())return 0;
    const auto first=int(position);const auto fraction=float(position-first);
    const auto at=[&](int index){return index>=0&&index<pcm.getNumSamples()?pcm.getSample(channel,index):0.f;};
    return melodyne_re::lagrange_cubic(at(first-1),at(first),at(first+1),at(first+2),fraction);
}
int recoverUnknownSource(Mld5RenderRequest& request,const Controls& controls,
    std::vector<Mld5SourcePitchRecovery::RecoveryFrame>* diagnosticFrames=nullptr)
{
    const auto size=request.sourceMidi.size();if(size==0||request.targetMidi.size()!=size||request.sourceMidiHint.size()!=size||request.targetMidiIntent.size()!=size)return 0;
    bool eligible=false;for(std::size_t i=0;i<size;++i)eligible|=request.sourceMidi[i]==0&&request.targetMidi[i]==0&&request.sourceMidiHint[i]>0&&request.targetMidiIntent[i]>0;
    if(!eligible)return 0;
    int channel=0;double strongest=-1;for(int c=0;c<request.input->getNumChannels();++c){double power=0;for(int i=0;i<request.input->getNumSamples();++i){const auto v=request.input->getSample(c,i);power+=double(v)*v;}if(power>strongest){strongest=power;channel=c;}}
    const auto* data=request.input->getReadPointer(channel);const std::vector<float> pcm(data,data+request.input->getNumSamples());
    const auto recovered=Mld5SourcePitchRecovery::recover(pcm,request.sampleRate,controls.frameSeconds,[&](double t){return controls.mapped(t);},request.sourceMidiHint,request.targetMidiIntent,request.sourceMidi,request.targetMidi);
    if(diagnosticFrames)*diagnosticFrames=recovered;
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

// Diagnostic only: HACHI_MLD5_DUMP=<folder> writes every request's input PCM,
// control arrays and output, so host-side inputs can be audited per note.
namespace
{
juce::var makeMld5RequestJson(const Mld5RenderRequest& request)
{
    auto* json=new juce::DynamicObject();
    const auto arr=[](const std::vector<float>& v){juce::Array<juce::var> a;for(auto x:v)a.add(x);return juce::var(a);};
    json->setProperty("sample_rate",request.sampleRate);json->setProperty("frame_period_ms",request.framePeriodMs);
    json->setProperty("source_file",request.diagnosticSourceFile);
    json->setProperty("source_offset_seconds",request.diagnosticSourceOffsetSeconds);
    json->setProperty("source_duration_seconds",request.diagnosticSourceDurationSeconds);
    json->setProperty("target_samples",request.targetSamples);json->setProperty("input_samples",request.input?request.input->getNumSamples():0);
    json->setProperty("source_midi",arr(request.sourceMidi));json->setProperty("target_midi",arr(request.targetMidi));
    json->setProperty("formant",arr(request.formantSemitones));json->setProperty("note_gain",arr(request.noteGain));
    json->setProperty("source_hint",arr(request.sourceMidiHint));json->setProperty("target_intent",arr(request.targetMidiIntent));
    json->setProperty("source_pitch_grid","target_seconds");json->setProperty("target_pitch_grid","target_seconds");
    json->setProperty("time_map_input_unit","target_seconds");
    json->setProperty("time_map_output_unit","source_seconds_local_to_input_pcm");
    juce::Array<juce::var> map;for(const auto& p:request.timeMap){juce::Array<juce::var> pt;pt.add(p.targetSeconds);pt.add(p.sourceSeconds);map.add(juce::var(pt));}
    json->setProperty("time_map",juce::var(map));
    return juce::var(json);
}
struct Mld5DiagnosticIdentity
{
    juce::String sourcePcmSha256;
    juce::String requestSha256;
};
Mld5DiagnosticIdentity makeMld5DiagnosticIdentity(const Mld5RenderRequest& request)
{
    juce::MemoryBlock pcm;
    if(request.input)
        for(int c=0;c<request.input->getNumChannels();++c)
            pcm.append(request.input->getReadPointer(c),std::size_t(request.input->getNumSamples())*sizeof(float));
    Mld5DiagnosticIdentity identity;
    identity.sourcePcmSha256=juce::SHA256(pcm.getData(),pcm.getSize()).toHexString();
    const auto descriptor=juce::JSON::toString(makeMld5RequestJson(request),true)
        +"\nsource_pcm_sha256="+identity.sourcePcmSha256
        +"\nimplementation="+juce::String(Mld5Renderer::implementationId);
    identity.requestSha256=juce::SHA256(descriptor.toRawUTF8(),descriptor.getNumBytesAsUTF8()).toHexString();
    return identity;
}
void dumpMld5(const Mld5RenderRequest& request,const juce::AudioBuffer<float>* output,int index,
              const Mld5DiagnosticIdentity& identity)
{
    const auto folder=juce::SystemStats::getEnvironmentVariable("HACHI_MLD5_DUMP",{});
    if(folder.isEmpty())return;
    const juce::File dir(folder);dir.createDirectory();
    const auto stem=juce::String(index).paddedLeft('0',5);
    const auto writeWav=[&](const juce::AudioBuffer<float>& buffer,const juce::String& name)
    {
        const auto file=dir.getChildFile(name);file.deleteFile();
        std::unique_ptr<juce::OutputStream> stream(file.createOutputStream());if(!stream)return;
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatWriter> writer(wav.createWriterFor(stream.get(),request.sampleRate,juce::uint32(buffer.getNumChannels()),32,{},0));
        if(!writer)return;stream.release();writer->writeFromAudioSampleBuffer(buffer,0,buffer.getNumSamples());
    };
    if(output==nullptr)
    {
        if(request.input)writeWav(*request.input,stem+"_in.wav");
        auto json=makeMld5RequestJson(request);
        if(auto* object=json.getDynamicObject())
        {
            object->setProperty("source_pcm_sha256",identity.sourcePcmSha256);
            object->setProperty("request_sha256",identity.requestSha256);
            object->setProperty("implementation",Mld5Renderer::implementationId);
        }
        dir.getChildFile(stem+"_req.json").replaceWithText(juce::JSON::toString(json,true));
    }
    else writeWav(*output,stem+"_out.wav");
}
void dumpMld5FinalControls(const Mld5RenderRequest& request, const Controls& controls,
    const std::vector<Mld5SourcePitchRecovery::RecoveryFrame>& recovered, int index,
    const Mld5DiagnosticIdentity& identity)
{
    if (index < 0) return;
    const auto folder=juce::SystemStats::getEnvironmentVariable("HACHI_MLD5_DUMP",{});
    if (folder.isEmpty()) return;
    const juce::File dir(folder); dir.createDirectory();
    const auto stem=juce::String(index).paddedLeft('0',5);
    const auto arr=[](const std::vector<float>& values)
    {
        juce::Array<juce::var> result;
        for (const auto value : values) result.add(value);
        return juce::var(result);
    };
    auto* json=new juce::DynamicObject();
    json->setProperty("source_pcm_sha256",identity.sourcePcmSha256);
    json->setProperty("request_sha256",identity.requestSha256);
    json->setProperty("implementation",Mld5Renderer::implementationId);
    json->setProperty("frame_period_seconds",controls.frameSeconds);
    json->setProperty("target_duration_seconds",controls.targetDuration);
    json->setProperty("gate_mix_rate",renderRate);
    json->setProperty("recovered_count", static_cast<juce::int64>(recovered.size()));
    juce::Array<juce::var> recoveredRows;
    for (const auto& frame : recovered)
    {
        auto* row=new juce::DynamicObject();
        row->setProperty("index", static_cast<juce::int64>(frame.index));
        row->setProperty("source_seconds", frame.sourceSeconds);
        row->setProperty("source_midi", frame.sourceMidi);
        row->setProperty("target_midi", frame.targetMidi);
        row->setProperty("confidence", frame.confidence);
        recoveredRows.add(juce::var(row));
    }
    json->setProperty("recovered_frames", juce::var(recoveredRows));
    json->setProperty("source_midi_final", arr(request.sourceMidi));
    json->setProperty("target_midi_final", arr(request.targetMidi));
    const auto count=std::max<std::size_t>(2,std::size_t(std::ceil(controls.targetDuration/controls.frameSeconds))+1);
    juce::Array<juce::var> times, voiced, gates, switches;
    bool previous=false;
    for (std::size_t i=0;i<count;++i)
    {
        const auto t=std::min(controls.targetDuration,i*controls.frameSeconds);
        const auto isVoiced=controls.voiced(t);
        times.add(t); voiced.add(isVoiced); gates.add(controls.gate(t));
        if (i>0 && isVoiced!=previous) switches.add(t);
        previous=isVoiced;
    }
    json->setProperty("control_grid_seconds", juce::var(times));
    json->setProperty("control_grid_voiced", juce::var(voiced));
    json->setProperty("control_grid_gate", juce::var(gates));
    json->setProperty("gate_switch_seconds", juce::var(switches));
    dir.getChildFile(stem+"_final.json").replaceWithText(juce::JSON::toString(juce::var(json),true));
}
std::atomic<int> mld5DumpCounter{0};
}

juce::AudioBuffer<float> Mld5Renderer::render(const Mld5RenderRequest& inputRequest,juce::String* error) const
{
    const auto dumpIndex=juce::SystemStats::getEnvironmentVariable("HACHI_MLD5_DUMP",{}).isNotEmpty()?mld5DumpCounter.fetch_add(1):-1;
    const auto identity=dumpIndex>=0?makeMld5DiagnosticIdentity(inputRequest):Mld5DiagnosticIdentity{};
    if(dumpIndex>=0)dumpMld5(inputRequest,nullptr,dumpIndex,identity);
    auto rendered=renderImpl(inputRequest,error,dumpIndex,identity.sourcePcmSha256,identity.requestSha256);
    if(dumpIndex>=0)dumpMld5(inputRequest,&rendered,dumpIndex,identity);
    return rendered;
}

juce::AudioBuffer<float> Mld5Renderer::renderImpl(const Mld5RenderRequest& inputRequest,juce::String* error,
                                                  int diagnosticDumpIndex,
                                                  const juce::String& sourcePcmSha256,
                                                  const juce::String& requestSha256) const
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
        const auto principalRate=std::min(request.sampleRate,renderRate); // no forced 48k→32k→48k round trip
        const auto principalSamples=request.input->getNumSamples()*principalRate/request.sampleRate;
        const auto internalSamples=count*renderRate/request.sampleRate;
        if(!std::isfinite(targetPoints)||!std::isfinite(sourcePoints)||targetPoints>5000000||sourcePoints>5000000||principalSamples>100000000||internalSamples>100000000)throw std::runtime_error("MLD5 internal control/audio allocation exceeds safety limit");
        Controls controls(request,count);
        std::vector<Mld5SourcePitchRecovery::RecoveryFrame> recoveredFrames;
        const auto recovered=recoverUnknownSource(request,controls,diagnosticDumpIndex>=0?&recoveredFrames:nullptr);
        if (diagnosticDumpIndex>=0)
            dumpMld5FinalControls(request,controls,recoveredFrames,diagnosticDumpIndex,
                                  {sourcePcmSha256,requestSha256});
        if(request.sourceRecoveryObserver)request.sourceRecoveryObserver(recovered);
        controls.preparePitchCarrier();const auto workCount=std::max(1,int(std::llround(internalSamples)));
        const auto controlCount=std::max<std::size_t>(2,std::size_t(std::ceil(controls.targetDuration/controls.frameSeconds))+1);
        bool anyVoiced=false,allVoiced=true,constantQ=true;const auto q0=controls.q(0);
        for(std::size_t i=0;i<controlCount;++i){const auto t=std::min(controls.targetDuration,i*controls.frameSeconds);anyVoiced|=controls.voiced(t);allVoiced&=controls.voiced(t);constantQ&=std::abs(controls.q(t)-q0)<1.e-6f;if(controls.ratio(t)<1./16||controls.ratio(t)>16||controls.q(t)<1./16||controls.q(t)>16)throw std::runtime_error("MLD5 pitch/formant ratio outside supported range");}
        juce::AudioBuffer<float> rendered(request.input->getNumChannels(),count);rendered.clear();
        if(anyVoiced)
        {
            const auto pcm=resample(*request.input,request.sampleRate,principalRate,std::max(1,int(std::llround(controls.sourceDuration*principalRate))));
            // Library P is source samples on SOURCE seconds, whereas Hachi's
            // sourceMidi is already sampled on TARGET time. Invert the clock
            // once here for P; never warp target controls a second time.
            const auto periodCount=std::max<std::size_t>(2,std::size_t(std::ceil(controls.sourceDuration/controls.frameSeconds))+2);std::vector<float> periods(periodCount);
            float nearest=0;for(float value:request.sourceMidi)if(value>0){nearest=value;break;}
            if(nearest<=0)throw std::runtime_error("MLD5 has no positive analysed source pitch");
            for(std::size_t i=0;i<periods.size();++i){const auto midi=controls.source(controls.mapped(i*controls.frameSeconds,true));if(midi>0)nearest=midi;const auto hz=440.*std::exp2((nearest-69.)/12.);if(hz<20||hz>4000)throw std::runtime_error("Analysed source F0 is outside MLD5 period support");periods[i]=float(principalRate/hz);}
            const melodyne_re::SampledFunctionView periodView{periods.data(),periods.size(),1./controls.frameSeconds};
            juce::AudioBuffer<float> work(request.input->getNumChannels(),workCount);work.clear();
            for(int channel=0;channel<pcm.getNumChannels();++channel)
            {
                const std::vector<float> component(pcm.getReadPointer(channel),pcm.getReadPointer(channel)+pcm.getNumSamples());
                melodyne_re::PeriodRendererParameters parameters;parameters.source_sample_rate=principalRate;parameters.output_sample_rate=renderRate;parameters.output_count=std::size_t(workCount);parameters.probe_ratio=q0;parameters.clip_output=false;
                std::vector<float> samples;
                if(controls.identity()&&allVoiced&&constantQ)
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
                    control.sourceAt=[&](double t){return controls.mapped(t);};control.pitchRatioAt=[&](double t){return controls.ratio(t);};control.probeRatioAt=[&](double t){return controls.q(t);};control.processedFrames=!constantQ;
                    for(const auto& point:controls.map)if(point.targetSeconds>0&&point.targetSeconds<control.duration)control.targetBoundaries.push_back(point.targetSeconds);
                    for(std::size_t i=1;i<controlCount;++i){const auto t=i*controls.frameSeconds;if(t<control.duration)control.targetBoundaries.push_back(t);}
                    std::sort(control.targetBoundaries.begin(),control.targetBoundaries.end());control.targetBoundaries.erase(std::unique(control.targetBoundaries.begin(),control.targetBoundaries.end()),control.targetBoundaries.end());
                    Mld5NativeControl clock(std::move(control));auto result=melodyne_re::detail::render_period_component_controlled(component,periodView,parameters,&clock);
                    if(!result.ok)throw std::runtime_error(result.error);samples=std::move(result.samples);
                }
                if(samples.size()!=std::size_t(workCount))throw std::runtime_error("MLD5 recovered DSP returned an invalid output length");work.copyFrom(channel,0,samples.data(),workCount);
            }
            // Both lanes meet on the SAME output grid before the one final
            // rate conversion. Do not mix a twice-filtered wet lane with an
            // unaligned native-rate dry lane after conversion.
            for(int i=0;i<workCount;++i){const auto t=double(i)/renderRate;const auto gate=controls.gate(t);for(int c=0;c<work.getNumChannels();++c){const auto dry=readOriginal(pcm,c,controls.mapped(t)*principalRate);work.setSample(c,i,work.getSample(c,i)*gate+dry*(1.f-gate));}}
            rendered=resample(work,renderRate,request.sampleRate,count);
        }
        // An entirely UV source requires no periodic synthesis. Its original
        // audible mask remains independent of hidden carrier preparation.
        const bool exactRawIdentity=!anyVoiced&&controls.identity();
        for(int i=0;i<count;++i)
        {
            const double t=double(i)/request.sampleRate;const auto pos=t/controls.frameSeconds;
            const float gain=std::clamp(curve(request.noteGain,pos,1.f),0.f,4.f);
            for(int c=0;c<rendered.getNumChannels();++c)
            {
                const auto sample=anyVoiced?rendered.getSample(c,i):exactRawIdentity?(i<request.input->getNumSamples()?request.input->getSample(c,i):0.f):readOriginal(*request.input,c,controls.mapped(t)*request.sampleRate);
                const auto value=sample*gain;
                if(!std::isfinite(value))throw std::runtime_error("Non-finite recovered MLD5 output");rendered.setSample(c,i,value);
            }
        }
        return rendered;
    }
    catch(const std::exception& exception){if(error)*error=juce::String::fromUTF8(exception.what());return {};}
}
}
