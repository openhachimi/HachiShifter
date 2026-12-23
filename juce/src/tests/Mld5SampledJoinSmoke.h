#pragma once
#include "../backend/Mld5SampledJoin.h"
#include "../backend/RenderService.h"
#include <cstring>
#include <iostream>

namespace hachi::tests
{
inline bool smokeMld5SampledJoin(const juce::File& fixture,const juce::File& out)
{
    if(!fixture.isDirectory()||out.exists()||out.createDirectory().failed())return false;
    using namespace backend;
    juce::String log;bool ok=true;
    RenderService service;
    const auto run=[&](std::shared_ptr<const juce::AudioBuffer<float>> pcm,Mld5SampledJoinPlan plan,bool terminal,
                        std::shared_ptr<const std::vector<float>> sibilant={},float gain=1.f){
        struct Reply {juce::WaitableEvent ready;RenderedAudio output;};
        auto reply=std::make_shared<Reply>();
        service.renderMld5SampledJoin(std::move(pcm),std::move(plan),{terminal,std::move(sibilant),gain},[reply](RenderedAudio result){
            reply->output=std::move(result);reply->ready.signal();
        });
        if(!reply->ready.wait(30000)){service.cancelAll();return RenderedAudio{};}
        return std::move(reply->output);
    };
    const auto check=[&](const juce::String& tag,bool result){log<<tag<<"="<<(result?"PASS":"FAIL")<<"\n";ok&=result;};
    const auto exact=[&](const juce::String& stem,const juce::AudioBuffer<float>& audio,int samples){
        juce::MemoryBlock expected;const auto file=fixture.getChildFile(stem+".f32");
        return file.getSize()==juce::int64(samples*sizeof(float))&&file.loadFileAsData(expected)
            &&expected.getSize()==std::size_t(samples)*sizeof(float)&&audio.getNumSamples()==samples&&audio.getNumChannels()==1
            &&std::memcmp(expected.getData(),audio.getReadPointer(0),expected.getSize())==0;
    };
    constexpr double tau=6.283185307179586;
    for(int rate:{44100,48000})for(bool varying:{false,true})for(bool warp:{false,true})for(bool padded:{false,true})
    {
        if(padded&&(warp||rate!=48000))continue;
        auto principal=std::make_shared<juce::AudioBuffer<float>>(1,rate);
        for(int i=0;i<rate;++i){const auto t=double(i)/rate,z=tau*220*t;principal->setSample(0,i,float((.8+.2*std::sin(tau*1.7*t))*(.31*std::sin(z)+.12*std::sin(2*z+.5)+.07*std::sin(3*z+.2)+.02*std::sin(7*z))));}
        const auto seam=warp?.45:.5;
        std::vector<float> periods(102,float(rate/220.)),ratios[2];
        std::vector<TimeMapPoint> maps[2];Mld5SampledJoinElement elem[2];
        for(int j=0;j<2;++j)
        {
            maps[j]={{0.,0.},{.5,j?1.-seam:seam}};
            if(warp)maps[j].insert(maps[j].begin()+1,{j?.23:.19,j?.29:.13});
            for(int i=0;i<100+(j==1||padded);++i){const auto t=j*.5+i*.005;ratios[j].push_back(float(std::exp2((varying?(j?5.:3.)+1.5*std::sin(tau*2.6*t)+.25*std::sin(tau*7.2*t):3.)/12.)));}
            auto& e=elem[j];e.startSeconds=j*.5;e.sourceStartSeconds=j*seam;e.durationSeconds=.5;e.outputSamples=rate/2;
            e.periodResolution=e.ratioResolution=200.;e.periods=periods;e.playbackRatios=ratios[j];e.timeMap=maps[j];e.joinsNext=j==0;
        }
        Mld5SampledJoinSource source;source.sourceRate=source.outputRate=rate;source.sourceSamples=rate;source.sameMonoPcmVerified=true;
        const auto plan=planMld5SampledJoin(source,elem[0],elem[1]);
        const auto tag=juce::String("oracle-")+juce::String(rate)+(varying?"-vary":"-fixed")+(warp?"-warp":"-linear");
        check(tag+(padded?"-padded-plan":"-plan"),bool(plan)&&plan.periods.size()==204
            &&plan.playbackRatios.size()==std::size_t(padded?202:201)&&plan.timeMap.size()==std::size_t(warp?5:2));
        if(!plan){log<<plan.error<<"\n";continue;}
        const auto stem=tag+(padded?"-padded-joined":"-joined");
        const auto compare=[&](const juce::String& file,bool terminal){
            const auto result=run(principal,plan,terminal);
            check(file,result.backend=="mld5-reference-sampled-join-v1"&&result.warning.isEmpty()
                &&result.sampleRate==rate&&exact(file,result.buffer,rate));
            if(result.warning.isNotEmpty())log<<result.warning<<"\n";
        };
        compare(stem,false);
        if(!padded)compare(stem+"-terminal",true);
        if(warp&&rate==48000)
        {
            // The reference vector has sparse output-clock events near the
            // seam and tail, plus one beyond the end that must be truncated.
            constexpr std::size_t n=48009;
            juce::MemoryBlock bytes;
            const auto file=fixture.getChildFile("oracle-sib-input.f32");
            const bool readable=file.getSize()==juce::int64(n*sizeof(float))&&file.loadFileAsData(bytes)
                &&bytes.getSize()==n*sizeof(float);
            check(tag+"-sibilant-fixture",readable);
            if(readable)
            {
                auto sibilant=std::make_shared<std::vector<float>>(n);
                std::memcpy(sibilant->data(),bytes.getData(),bytes.getSize());
                for(bool terminal:{false,true})for(int gain2:{-1,1,2,12})
                {
                    const auto label=juce::String(varying?"oracle-sib-vary":"oracle-sib-fixed")
                        +(terminal?"-end-g":"-open-g")+juce::String(gain2)+"-mix";
                    const auto result=run(principal,plan,terminal,sibilant,float(gain2)*.5f);
                    check(label,result.backend=="mld5-reference-sampled-join-v1"&&result.warning.isEmpty()
                        &&result.sampleRate==rate&&exact(label,result.buffer,rate));
                }
            }
        }
        if(!warp&&!padded&&!varying&&rate==48000)
        {
            const auto reject=[&](auto left,auto right){return !planMld5SampledJoin(source,left,right);};
            auto l=elem[0],r=elem[1];l.joinsNext=false;check("ordinary_adjacency_not_promoted",reject(l,r));
            const auto refused=run(principal,planMld5SampledJoin(source,l,r),false);
            check("queue_refused_plan_does_not_render_a_fallback",refused.buffer.getNumSamples()==0&&refused.warning.isNotEmpty());
            const auto truncated=run(std::make_shared<juce::AudioBuffer<float>>(1,rate-1),plan,false);
            check("queue_refuses_truncated_source",truncated.buffer.getNumSamples()==0&&truncated.warning.isNotEmpty());
            l=elem[0];r.gain=.75f;check("reject_different_gain",reject(l,r));
            r=elem[1];r.formantSemitones=5.f;check("reject_different_formant",reject(l,r));
            r=elem[1];r.ratioResolution=201.;check("reject_different_resolution",reject(l,r));
            r=elem[1];r.sourceStartSeconds+=.01;check("reject_source_discontinuity",reject(l,r));
            r=elem[1];source.sameMonoPcmVerified=false;check("reject_unverified_source",reject(l,r));
        }
    }
    std::cout<<log<<std::endl;
    return out.getChildFile("verification.txt").replaceWithText(log)&&ok;
}
}
