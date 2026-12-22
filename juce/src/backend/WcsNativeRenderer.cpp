#include "WcsNativeRenderer.h"
#include "NsfHifiganRenderer.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_cryptography/juce_cryptography.h>
#include <set>

namespace hachi::backend {
juce::File WcsNativeRenderer::executable()
{
    const auto overridePath=juce::SystemStats::getEnvironmentVariable("HACHI_WCS_NATIVE_ENGINE",{});
    if(overridePath.isNotEmpty())return juce::File(overridePath);
    return juce::File::getSpecialLocation(juce::File::currentExecutableFile).getParentDirectory()
        .getChildFile("engines/WCSNDM-native.exe");
}

static juce::AudioBuffer<float> renderPrepared(const juce::AudioBuffer<float>& source,
    double sampleRate,int targetSamples,const Mld5FileRenderRequest& request,
    const std::function<bool()>& cancelled,juce::String& error,PitchRenderBackend backend,const juce::String& groupProtocol)
{
    const bool k0=backend==PitchRenderBackend::wcsK0;
    const auto overrideK0=juce::SystemStats::getEnvironmentVariable("HACHI_WCS_K0_NATIVE_ENGINE",{});
    const auto engine=k0?(overrideK0.isNotEmpty()?juce::File(overrideK0):WcsNativeRenderer::executable().getSiblingFile("WCSNDM-K0-native.exe")):WcsNativeRenderer::executable();
    if(!engine.existsAsFile()){error="WCSNDM native engine missing: "+engine.getFullPathName();return {};}
    if(!std::isfinite(sampleRate)||sampleRate<=0||source.getNumSamples()<1||targetSamples<1
        ||request.targetMidi.empty()||!std::isfinite(request.framePeriodMs)||request.framePeriodMs<=0)
    {error="Invalid WCSNDM native source or pitch line";return {};}
    const auto root=juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("HachiWcsNative-jobs");
    const auto work=root.getChildFile(juce::Uuid().toString());
    if(!work.createDirectory()){error="Cannot create WCSNDM native workspace";return {};}
    struct Cleanup{juce::File dir;~Cleanup(){dir.deleteRecursively();}} cleanup{work};
    const double duration=targetSamples/sampleRate;
    juce::String protocol=groupProtocol;
    if(groupProtocol.isEmpty()){
    auto map=request.timeMap;
    if(map.empty())map={{0.,0.},{duration,source.getNumSamples()/sampleRate}};
    // Preserve duplicate-time seams: left limit uses the first knot,
    // the exact seam and right side use the last knot (upper-bound lookup).
    std::vector<TimeMapPoint> unique;
    for(const auto& p:map){
        if(!std::isfinite(p.targetSeconds)||!std::isfinite(p.sourceSeconds)||p.sourceSeconds<0
            ||(!unique.empty()&&p.targetSeconds<unique.back().targetSeconds))
        {error="Invalid WCSNDM native time map";return {};}
        unique.push_back(p);
    }
    // Host rounds output length to a sample; keep the final author knot at
    // that same sample rather than rejecting a sub-sample duration difference.
    const auto tolerance=1.0/sampleRate+1.e-8;
    if(unique.size()>=2&&std::abs(unique.back().targetSeconds-duration)<=tolerance)unique.back().targetSeconds=duration;
    if(unique.size()<2||std::abs(unique.front().targetSeconds)>tolerance||unique.back().targetSeconds<duration-tolerance)
    {error="Incomplete WCSNDM native time map: first="+juce::String(unique.empty()?0:unique.front().targetSeconds,9)
        +" last="+juce::String(unique.empty()?0:unique.back().targetSeconds,9)+" duration="+juce::String(duration,9);return {};}
    unique.front().targetSeconds=0.;
    protocol="WCS_NATIVE_4 "+juce::String(duration,12)+" "+juce::String(request.framePeriodMs/1000.,12)
        +" "+juce::String((int)request.targetMidi.size())+" "+juce::String((int)unique.size())+"\n";
    for(size_t i=0;i<request.targetMidi.size();++i){const auto midi=request.targetMidi[i];
        if(!std::isfinite(midi)){error="Non-finite native pitch";return {};}
        const auto formant=request.formantSemitones.empty()?0.f:request.formantSemitones[std::min(i,request.formantSemitones.size()-1)];
        if(!std::isfinite(formant)){error="Non-finite native formant";return {};}
        protocol+=juce::String(midi>0?440.*std::exp2((midi-69.)/12.):0.,12)+" "+juce::String(formant,9)+"\n";
    }
    for(const auto& p:unique)protocol+=juce::String(p.targetSeconds,12)+" "+juce::String(p.sourceSeconds,12)+"\n";
    for(size_t i=0;i<request.targetMidi.size();++i){
        const auto values=request.nativeWcsFlags.empty()?WcsNativeFlagValues{}:request.nativeWcsFlags[std::min(i,request.nativeWcsFlags.size()-1)];
        for(float v:values)protocol+=juce::String(v,7)+" ";protocol+="\n";
    }
    }
    const auto timeline=work.getChildFile("timeline.txt");
    if(!timeline.replaceWithText(protocol)){error="Cannot write native timeline";return {};}
    const juce::String kernel=k0?"K0":backend==PitchRenderBackend::wcsK1?"K1":backend==PitchRenderBackend::wcsK2?"K2":"HF";
    juce::AudioBuffer<float> result(source.getNumChannels(),targetSamples);result.clear();
    juce::AudioFormatManager formats;formats.registerBasicFormats();
    // A staged channel or group atlas can be shorter or longer than the import.
    // Carry the recording identity separately from the PCM used for synthesis.
    std::unique_ptr<juce::AudioFormatReader> original(request.sourceFile.existsAsFile()
        ? formats.createReaderFor(request.sourceFile) : nullptr);
    juce::DynamicObject::Ptr asset = new juce::DynamicObject();
    asset->setProperty("file",request.sourceFile.getFullPathName());
    if (request.recoveredWcsSource) asset->setProperty("recovered", true);
    asset->setProperty("samples",original ? original->lengthInSamples : juce::int64(source.getNumSamples()));
    asset->setProperty("rate",original ? original->sampleRate : sampleRate);
    if(!timeline.withFileExtension(".asset.json").replaceWithText(juce::JSON::toString(juce::var(asset.get()))))
    {error="Cannot write source identity for WCSNDM";return {};}
    const bool useOriginal = original && !request.sourceBuffer && !request.sourceAssembly
        && source.getNumChannels()==1 && original->numChannels==1 && request.sourceOffsetSeconds==0
        && original->lengthInSamples==source.getNumSamples() && original->sampleRate==sampleRate
        && (original->bitsPerSample==8 || original->bitsPerSample==16 || original->bitsPerSample==24)
        && request.sourceFile.hasFileExtension("wav");
    for(int ch=0;ch<source.getNumChannels();++ch){
        if(cancelled())return {};
        auto input=request.sourceFile;
        if(!useOriginal){
            juce::MemoryOutputStream identity;
            identity.writeDouble(sampleRate);identity.write(source.getReadPointer(ch),(size_t)source.getNumSamples()*sizeof(float));
            const auto hash=juce::SHA256(identity.getData(),identity.getDataSize()).toHexString();
            // Crops, channels and group inputs only exist for this worker job.
            // The PCM id also lets it locate pre-281 analysis on the first request.
            const auto staging=work.getChildFile("source-"+hash);
            if(!staging.createDirectory()){error="Cannot create WCSNDM source workspace";return {};}
            input=staging.getChildFile("source.wav");
            if(!input.existsAsFile()){
                auto stream=input.createOutputStream();
                juce::WavAudioFormat wav;
                std::unique_ptr<juce::AudioFormatWriter> writer(stream?wav.createWriterFor(stream.release(),sampleRate,1,24,{},0):nullptr);
                const float* samples[]={source.getReadPointer(ch)};
                if(!writer||!writer->writeFromFloatArrays(samples,1,source.getNumSamples()))
                {error="Cannot write WCSNDM source audio";return {};}
            }
        }
        const auto output=work.getChildFile("result-"+juce::String(ch)+".wav");
        juce::ChildProcess process;
        if(!process.start(juce::StringArray{engine.getFullPathName(),"--native-v1",input.getFullPathName(),output.getFullPathName(),kernel,timeline.getFullPathName()},0))
        {error="Cannot start WCSNDM native worker";return {};}
        const auto began=juce::Time::getMillisecondCounterHiRes();
        while(process.isRunning()){
            if(cancelled()||juce::Time::getMillisecondCounterHiRes()-began>300000.){
                process.kill();process.waitForProcessToFinish(2000);
                if(!cancelled())error="WCSNDM native synthesis timed out";
                return {};
            }
            juce::Thread::sleep(10);
        }
        if(process.getExitCode()!=0){error="WCSNDM "+kernel+": "+output.getSiblingFile(output.getFileName()+".log").loadFileAsString().getLastCharacters(1800);return {};}
        std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(output));
        if(!reader||reader->lengthInSamples<1){error="WCSNDM returned no audio";return {};}
        if(reader->lengthInSamples < (juce::int64)std::ceil(targetSamples*reader->sampleRate/sampleRate)){error="WCSNDM returned truncated audio";return {};}
        juce::AudioBuffer<float> decoded(1,(int)reader->lengthInSamples+8);decoded.clear();
        if(!reader->read(&decoded,0,(int)reader->lengthInSamples,0,true,false))
        {error="Could not decode WCSNDM output";return {};}
        for(int i=0;i<(int)reader->lengthInSamples;++i)if(!std::isfinite(decoded.getSample(0,i)))
        {error="WCSNDM returned non-finite audio";return {};}
        if(std::abs(reader->sampleRate-sampleRate)<.01)result.copyFrom(ch,0,decoded,0,0,targetSamples);
        else{juce::LagrangeInterpolator resampler;resampler.process(reader->sampleRate/sampleRate,decoded.getReadPointer(0),result.getWritePointer(ch),targetSamples);}
    }
    return result;
}
static juce::AudioBuffer<float> renderGroupKernel(const juce::AudioBuffer<float>& atlas,
    double rate, int samples, const Mld5FileRenderRequest& request, const std::vector<int>& offsets,
    PitchRenderBackend kernel, const std::function<bool()>& cancelled, juce::String& error)
{
    const auto& parts=*request.sourceAssembly;
    const double duration=samples/rate,step=request.framePeriodMs/1000.;
    const auto active=[&](size_t part){return request.wcsPartKernels.empty()||request.wcsPartKernels[part]==kernel;};
    juce::String protocol="WCS_NATIVE_GROUP_4 "+juce::String(duration,12)+" "+juce::String(step,12)+" "
        +juce::String(int(request.targetMidi.size()))+" "+juce::String(int(parts.size()))+"\n";
    for(float midi:request.targetMidi){if(!std::isfinite(midi)){error="Non-finite group pitch";return {};}
        protocol+=juce::String(midi>0?440.*std::exp2((midi-69.)/12.):0.,12)+" 0\n";}
    for(size_t pi=0;pi<parts.size();++pi){
        if(cancelled())return {};
        const auto& part=parts[pi];
        const double end=std::min(duration,part.supportTo),physicalEnd=(part.source->getNumSamples()-1)/part.sampleRate;
        double previous=-std::numeric_limits<double>::infinity();
        for(const auto& p:part.timeMap){if(!std::isfinite(p.targetSeconds)||!std::isfinite(p.sourceSeconds)||p.targetSeconds<previous){error="Invalid group time map";return {}; }previous=p.targetSeconds;}
        const auto sourceAt=[&](double t){
            const auto& map=part.timeMap;
            auto it=std::upper_bound(map.begin(),map.end(),t,[](double x,const auto& p){return x<p.targetSeconds;});
            if(it==map.begin())return it->sourceSeconds;
            if(it==map.end())return map.back().sourceSeconds;
            const auto& a=*(it-1);return a.sourceSeconds+(it->sourceSeconds-a.sourceSeconds)*(t-a.targetSeconds)/(it->targetSeconds-a.targetSeconds);
        };
        std::vector<TimeMapPoint> map{{part.supportFrom,sourceAt(part.supportFrom)}};
        for(const auto& p:part.timeMap)if(p.targetSeconds>part.supportFrom&&p.targetSeconds<end)map.push_back({p.targetSeconds,p.sourceSeconds});
        map.push_back({end,sourceAt(end)});
        protocol+=juce::String(part.supportFrom,12)+" "+juce::String(end,12)+" "+juce::String(int(map.size()))+"\n";
        for(size_t i=0;i<request.targetMidi.size();i++){
            // Evaluate end samples just inside support; exact support masking
            // remains in the worker, avoiding a 5 ms pre-fade at a butt joint.
            const double t=std::clamp(i*step,part.supportFrom,std::nextafter(end,part.supportFrom));
            const float gain=active(pi) ? (part.gainAt?part.gainAt(t):1.f) : 0.f;
            const float formant=part.formantAt?part.formantAt(t):0.f;
            const float midi=part.sourceMidiAt?part.sourceMidiAt(t):1.f;
            if(!std::isfinite(gain)||gain<0||!std::isfinite(formant)||!std::isfinite(midi)){error="Invalid group control";return {};}
            protocol+=juce::String(gain,10)+" "+juce::String(formant,9)+" "+juce::String(midi>0?1:0)+"\n";
        }
        for(const auto& p:map)protocol+=juce::String(p.targetSeconds,12)+" "+juce::String(offsets[pi]/rate+std::clamp(p.sourceSeconds,0.,physicalEnd),12)+"\n";
    }
    for(const auto& part:parts)for(size_t i=0;i<request.targetMidi.size();++i){
        const auto values=part.nativeWcsFlagsAt?part.nativeWcsFlagsAt(i*step):WcsNativeFlagValues{};
        for(float v:values)protocol+=juce::String(v,7)+" ";protocol+="\n";
    }
    auto result=renderPrepared(atlas,rate,samples,request,cancelled,error,kernel,protocol);
    // Resampling must not smear sound into genuine retained-group gaps.
    for(int i=0;i<result.getNumSamples();i++){
        const double t=i/rate;bool audible=false;
        for(size_t pi=0;pi<parts.size();++pi){
            const auto& part=parts[pi];
            if(active(pi)&&t>=part.supportFrom&&t<part.supportTo&&(!part.gainAt||part.gainAt(t)>0)){
                audible=true;break;
            }
        }
        if(!audible)for(int ch=0;ch<result.getNumChannels();ch++)result.setSample(ch,i,0.f);
    }
    return result;
}


juce::AudioBuffer<float> WcsNativeRenderer::render(const juce::AudioBuffer<float>& source,
    double rate,int samples,const Mld5FileRenderRequest& request,
    const std::function<bool()>& cancelled,juce::String& error)
{
    if(!request.sourceAssembly){
        if(request.wcsKernelSpans.empty())return renderPrepared(source,rate,samples,request,cancelled,error,request.pitchBackend,{});
        juce::AudioBuffer<float> mixed(source.getNumChannels(),samples);mixed.clear();
        std::set<PitchRenderBackend> kernels;
        const auto& spans=request.wcsKernelSpans;
        for(const auto& span:spans)kernels.insert(span.kernel);
        const auto sampleAt=[&](double t){return juce::jlimit(0,samples,int(std::llround(t*rate)));};
        const auto halfWindow=[&](size_t i){
            if(i==0||i==spans.size())return 0;
            return std::min({int(std::round(rate*.0015)),(sampleAt(spans[i-1].to)-sampleAt(spans[i-1].from))/2,
                (sampleAt(spans[i].to)-sampleAt(spans[i].from))/2});
        };
        for(auto kernel:kernels){
            auto pcm=renderPrepared(source,rate,samples,request,cancelled,error,kernel,{});
            if(cancelled()||pcm.getNumSamples()!=samples)return {};
            for(size_t j=0;j<spans.size();j++)if(spans[j].kernel==kernel){
                const int a=sampleAt(spans[j].from),b=sampleAt(spans[j].to),left=halfWindow(j),right=halfWindow(j+1);
                for(int i=a-left;i<b+right;i++){
                    const float weight=left&&i<a+left?float(i-a+left)/(2*left):
                        right&&i>=b-right?float(b+right-i)/(2*right):1.f;
                    for(int ch=0;ch<mixed.getNumChannels();ch++)mixed.addSample(ch,i,weight*pcm.getSample(ch,i));
                }
            }
        }
        return mixed;
    }
    const auto& parts=*request.sourceAssembly;
    if(!request.wcsPartKernels.empty() && request.wcsPartKernels.size()!=parts.size()){
        error="Invalid WCS group kernel assignments";return {};
    }
    if(parts.size()<2||parts.size()>256||rate<=0||!std::isfinite(rate)||samples<1||request.targetMidi.empty()
        ||!std::isfinite(request.framePeriodMs)||request.framePeriodMs<=0){error="Invalid WCS native assembly";return {};}
    const double duration=samples/rate;
    int channels=1;juce::int64 length=0;const int guard=int(std::ceil(rate*.12));
    std::vector<int> offsets,counts;
    for(const auto& part:parts){
        if(!part.source||part.source->getNumSamples()<1||part.source->getNumChannels()<1||!std::isfinite(part.sampleRate)||part.sampleRate<=0
            ||!std::isfinite(part.supportFrom)||!std::isfinite(part.supportTo)||part.supportFrom<0||part.supportTo<=part.supportFrom
            ||part.supportTo>duration+1./rate||part.timeMap.size()<2){error="Invalid WCS group member";return {};}
        channels=std::max(channels,std::min(2,part.source->getNumChannels()));
        const auto count=std::llround(part.source->getNumSamples()*rate/part.sampleRate);
        if(count<1||length+count+2*guard>std::numeric_limits<int>::max()){error="WCS group source is too large";return {};}
        offsets.push_back(int(length)+guard);counts.push_back(int(count));length+=count+2*guard;
    }
    // Original-clock PCM atlas, separated by analysis guards. No stretch or
    // crossfade is baked into PCM; the worker assembles source parameters.
    juce::AudioBuffer<float> atlas(channels,int(length));atlas.clear();
    for(size_t pi=0;pi<parts.size();++pi){
        if(cancelled())return {};
        const auto& part=parts[pi];
        for(int ch=0;ch<channels;ch++){
            const auto* in=part.source->getReadPointer(std::min(ch,part.source->getNumChannels()-1));
            for(int i=0;i<counts[pi];i++){
                const double x=std::min(double(part.source->getNumSamples()-1),i*part.sampleRate/rate);
                const int a=int(x),b=std::min(a+1,part.source->getNumSamples()-1);
                const float value=in[a]+float(x-a)*(in[b]-in[a]);
                if(!std::isfinite(value)){error="Non-finite group source";return {};}
                atlas.setSample(ch,offsets[pi]+i,value);
            }
        }
    }
    if(request.wcsPartKernels.empty())
        return renderGroupKernel(atlas,rate,samples,request,offsets,request.pitchBackend,cancelled,error);
    const std::set<PitchRenderBackend> kernels(request.wcsPartKernels.begin(),request.wcsPartKernels.end());
    juce::AudioBuffer<float> mixed;
    for(auto kernel:kernels){
        auto pcm=renderGroupKernel(atlas,rate,samples,request,offsets,kernel,cancelled,error);
        if(cancelled()||pcm.getNumSamples()!=samples)return {};
        if(!mixed.getNumSamples()){mixed=std::move(pcm);continue;}
        for(int ch=0;ch<mixed.getNumChannels();ch++)mixed.addFrom(ch,0,pcm,ch,0,samples);
    }
    return mixed;
}

}
