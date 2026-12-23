#pragma once
#include "../backend/Mld5Renderer.h"
#include "../backend/RenderService.h"
#include "../Mld5OriginalAnalysis.h"
#include "../ProjectModel.h"
#include "pitch_cache.hpp"
#include <cstring>
#include <iostream>

namespace hachi::tests
{
// The oracle files are generated independently by the supplied reference.
// Derive the host ratios from raw arrays, not from the golden ratio lane.
inline bool smokeMld5SampledElement(const juce::File& fixture,const juce::File& out,const juce::File& coldProject={})
{
    if(!fixture.isDirectory()||out.exists()||out.createDirectory().failed())return false;
    const auto read=[&](const juce::String& name,std::size_t count){
        juce::MemoryBlock data;const auto file=fixture.getChildFile(name+".f32");
        if(file.getSize()!=juce::int64(count*sizeof(float))||!file.loadFileAsData(data)||data.getSize()!=count*sizeof(float))return std::vector<float>{};
        std::vector<float> values(count);std::memcpy(values.data(),data.getData(),data.getSize());return values;
    };
    constexpr int count=2591;
    const auto pcm=read("source",count),periods=read("periods",25),amplitude=read("amplitude",25);
    if(pcm.empty()||periods.empty()||amplitude.empty())return false;
    juce::AudioBuffer<float> audio(1,count);audio.copyFrom(0,0,pcm.data(),count);
    using Mode=backend::Mld5SampledElementRequest::RateControl;
    backend::Mld5Renderer renderer;
    juce::String log,error;bool ok=true;
    for(const auto* profile:{"unit","edited"})
    {
        const auto expectedRates=read(juce::String(profile)+"-rate",25);
        const auto expectedDisplay=read(juce::String(profile)+"-display-cents",25);
        const auto expectedSource=read(juce::String(profile)+"-source-cents",25);
        melodyne_re::PitchCacheParameters params;
        params.source_sample_rate=44100.; params.control_resolution=441.; params.source_duration=count/44100.;
        // Candidate source centre is explicit here; it is not inferred for an import.
        params.source_pitch_center=6031.f; params.element_pitch_center=7099.9970703125f;
        if(juce::String(profile)=="edited"){params.modulation_factor=.65f;params.drift_factor=.45f;}
        const auto cache=melodyne_re::build_pitch_cache_reference_unjoined(periods,amplitude,params);
        const auto exactLane=[](const auto& a,const auto& b){return a.size()==25&&b.size()==25&&std::memcmp(a.data(),b.data(),25*sizeof(float))==0;};
        const bool exactCache=cache.ok&&exactLane(cache.playback_ratio,expectedRates)
            &&exactLane(cache.source_cents,expectedSource)&&exactLane(cache.display_pitch,expectedDisplay);
        log<<profile<<"_derived_cache="<<(exactCache?"PASS":"FAIL")<<" "<<cache.error.c_str()<<"\n";ok&=exactCache;
        params.has_join=true;
        const bool joinRejected=!melodyne_re::build_pitch_cache_reference_unjoined(periods,amplitude,params).ok;
        log<<profile<<"_joined_cache_rejected="<<(joinRejected?"PASS":"FAIL")<<"\n";ok&=joinRejected;
        const auto& ratios=cache.playback_ratio;
        for(const auto mode:{Mode::targetTime,Mode::cachedSourceTime})
        {
            const auto stem=juce::String(profile)+(mode==Mode::cachedSourceTime?"-cached":"-default");
            const auto expected=read(stem,count);
            const backend::Mld5SampledElementRequest request{&audio,44100.,periods,ratios,441.,441.,mode};
            const auto actual=renderer.renderSampledElement(request,&error);
            const bool exact=expected.size()==count&&actual.getNumSamples()==count&&actual.getNumChannels()==1
                &&std::memcmp(expected.data(),actual.getReadPointer(0),count*sizeof(float))==0;
            log<<stem<<"="<<(exact?"PASS":"FAIL")<<" "<<error<<"\n";ok&=exact;
            if(actual.getNumSamples()==count&&actual.getNumChannels()==1)
                ok&=out.getChildFile(stem+".f32").replaceWithData(actual.getReadPointer(0),count*sizeof(float));
        }
    }
    const std::vector<float> corrupted{0.f};
    const backend::Mld5SampledElementRequest invalid{&audio,44100.,periods,corrupted,441.,441.};
    const bool rejected=renderer.renderSampledElement(invalid,&error).getNumSamples()==0&&error.isNotEmpty();
    log<<"invalid_ratio_refused_without_fallback="<<(rejected?"PASS":"FAIL")<<"\n";ok&=rejected;
    if(coldProject!=juce::File{})
    {
        const auto check=[&](const juce::String& label,bool pass){log<<label<<"="<<(pass?"PASS":"FAIL")<<"\n";ok&=pass;};
        const auto before=juce::SHA256(coldProject).toHexString();
        ProjectModel model;
        std::optional<ClipData> owner; int matches=0;
        if(model.load(coldProject,error))for(const auto& track:model.snapshot().tracks)for(const auto& clip:track.clips)
            if(clip.mld5OriginalAnalysis&&clip.mld5OriginalAnalysis->elementObject==941)
            {owner=clip;++matches;}
        const bool proven=matches==1&&owner->mld5OriginalAnalysis->mpdSha256=="f9d601ca72167abda64b698dcb759120b7ef6b0053f3f78775986cb072343691"
            &&owner->mld5OriginalAnalysis->resolvedMediaSha256=="4fa6c1b42e1d914561f02af8b6dc7eaf7af4b741625a46a4ba2451ae5d679889"
            &&owner->parts.empty()&&owner->notes.size()==1&&owner->sourceOffsetSeconds==0.
            &&!owner->glideConnectedToNext&&!owner->glideConnectedFromPrevious;
        check("cold_fixture_unique_verified_owner",proven);
        if(proven)
        {
            const auto mediaBefore=juce::SHA256(owner->sourceFile).toHexString();
            backend::RenderService service;
            const auto run=[&](backend::Mld5VerifiedElementRender request){
                struct Reply {juce::WaitableEvent ready;backend::RenderedAudio output;};
                auto reply=std::make_shared<Reply>();
                service.renderMld5VerifiedElement(std::move(request),[reply](backend::RenderedAudio result){reply->output=std::move(result);reply->ready.signal();});
                if(!reply->ready.wait(30000)){service.cancelAll();return backend::RenderedAudio{};}
                return std::move(reply->output);
            };
            backend::Mld5VerifiedElementRender request;
            request.sourceFile=owner->sourceFile;request.analysis=owner->mld5OriginalAnalysis;
            request.sourceCentreCents=6031.f;request.elementCentreCents=7099.9970703125f;
            request.zeroOriginsVerified=true; // explicit fixture convention, never set by ordinary import
            for(const auto* profile:{"unit","edited"})for(auto mode:{Mode::targetTime,Mode::cachedSourceTime})
            {
                const bool edited=juce::String(profile)=="edited";
                request.modulation=edited?.65f:1.f;request.drift=edited?.45f:1.f;request.rateControl=mode;
                const auto stem=juce::String(profile)+(mode==Mode::cachedSourceTime?"-cached":"-default");
                const auto expected=read(stem,count);
                const auto result=run(request);
                check("service_"+stem,result.backend=="mld5-reference-sampled-element-v1"&&result.warning.isEmpty()
                    &&result.sampleRate==44100.&&expected.size()==count&&result.buffer.getNumSamples()==count
                    &&result.buffer.getNumChannels()==1&&std::memcmp(result.buffer.getReadPointer(0),expected.data(),count*sizeof(float))==0);
                if(result.warning.isNotEmpty())log<<result.warning<<"\n";
            }
            if(fixture.getChildFile("sibilant.f32").existsAsFile())
            {
                auto mix=request;
                mix.outputAlignedSibilant=std::make_shared<const std::vector<float>>(read("sibilant",count+1));
                check("service_explicit_sibilant_fixture",mix.outputAlignedSibilant->size()==count+1);
                const float gains[]{-.5f,.5f,1.f,6.f};
                for(const auto* profile:{"unit","edited"})for(auto mode:{Mode::targetTime,Mode::cachedSourceTime})for(int g=0;g<4;++g)
                {
                    const bool edited=juce::String(profile)=="edited";
                    mix.modulation=edited?.65f:1.f;mix.drift=edited?.45f:1.f;mix.rateControl=mode;mix.overallGain=gains[g];
                    const auto stem=juce::String(profile)+(mode==Mode::cachedSourceTime?"-cached":"-default")+"-mix-"+juce::String(g);
                    const auto expected=read(stem,count);
                    const auto mixed=run(mix);
                    check("service_"+stem,mixed.warning.isEmpty()&&mixed.sampleRate==44100.&&expected.size()==count
                        &&mixed.buffer.getNumSamples()==count&&mixed.buffer.getNumChannels()==1
                        &&std::memcmp(mixed.buffer.getReadPointer(0),expected.data(),count*sizeof(float))==0);
                }
                mix.overallGain=std::numeric_limits<float>::quiet_NaN();
                const auto badMix=run(mix);
                check("service_nonfinite_mix_gain_rejected",badMix.buffer.getNumSamples()==0&&badMix.warning.isNotEmpty());
            }
            auto missingOrigin=request;missingOrigin.zeroOriginsVerified=false;
            auto rejection=run(std::move(missingOrigin));
            check("service_missing_origin_refused",rejection.buffer.getNumSamples()==0&&rejection.warning.contains("verified MLD5 element inputs"));
            auto changed=std::make_shared<Mld5OriginalAnalysis>(*request.analysis);
            auto hash=changed->resolvedMediaSha256;changed->resolvedMediaSha256=juce::String(hash[0]=='0'?"1":"0")+hash.substring(1);
            request.analysis=std::move(changed);rejection=run(request);
            check("service_stale_media_hash_refused",rejection.buffer.getNumSamples()==0&&rejection.warning.contains("hash does not match"));
            check("service_source_unchanged",juce::SHA256(owner->sourceFile).toHexString()==mediaBefore);
        }
        check("service_project_unchanged",juce::SHA256(coldProject).toHexString()==before);
    }
    std::cout<<log<<std::endl;
    return out.getChildFile("verification.txt").replaceWithText(log)&&ok;
}
}
