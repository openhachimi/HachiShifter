#pragma once
#include "../backend/Mld5Renderer.h"
#include <cmath>
#include <cstring>
#include <iostream>

namespace hachi::tests
{
inline bool smokeMld5SampledCrossRate(const juce::File& fixture,const juce::File& out)
{
    if(!fixture.isDirectory()||out.exists()||out.createDirectory().failed())return false;
    using Request=backend::Mld5SampledElementRequest;
    namespace m5=hachi::backend;
    juce::String log,error;bool ok=true;
    const auto check=[&](const juce::String& label,bool pass){log<<label<<"="<<(pass?"PASS":"FAIL")<<"\n";ok&=pass;};
    constexpr double tau=6.283185307179586;
    for(int fs:{44100,48000,96000})for(int fo:{44100,48000,96000})
    {
        if(fs==fo||(fs!=48000&&fo!=48000))continue;
        juce::AudioBuffer<float> principal(1,fs);
        for(int i=0;i<fs;++i){const auto t=double(i)/fs,z=tau*220.*t;principal.setSample(0,i,float((.8+.2*std::sin(tau*1.7*t))*(.31*std::sin(z)+.12*std::sin(2*z+.5)+.07*std::sin(3*z+.2)+.02*std::sin(7*z))));}
        std::vector<float> periods(202,float(fs/220.)),ratios;
        for(int i=0;i<=200;++i){const auto t=i*.005;ratios.push_back(float(std::exp2((3.+1.9*std::sin(tau*2.6*t)+.55*std::sin(tau*7.2*t))/12.)));}
        const m5::TimeMapPoint linear[]{{0.,0.},{1.,1.}},warp[]{{0.,0.},{.1937,.1541},{.5293,.6549},{.8111,.8923},{1.,1.}};
        Request r;r.principal=&principal;r.sampleRate=fs;r.outputSampleRate=fo;r.outputSampleCount=fo;
        r.periods=periods;r.playbackRatios=ratios;r.periodResolution=r.ratioResolution=200.;
        for(const auto* mode:{"linear","warp","cached"})for(bool terminal:{false,true})
        {
            r.timeMap=juce::String(mode)=="warp"?std::span<const m5::TimeMapPoint>(warp):std::span<const m5::TimeMapPoint>(linear);
            r.rateControl=juce::String(mode)=="cached"?Request::RateControl::cachedSourceTime:Request::RateControl::targetTime;
            r.terminalAndQueueEmpty=terminal;
            const auto tag=juce::String(fs)+"-"+juce::String(fo)+"-"+mode+(terminal?"-end":"-open");
            const auto file=fixture.getChildFile(tag+".f32");juce::MemoryBlock expected;
            const auto result=m5::Mld5Renderer{}.renderSampledElement(r,&error);
            const bool exact=error.isEmpty()&&result.getNumChannels()==1&&result.getNumSamples()==fo
                &&file.getSize()==juce::int64(fo*sizeof(float))&&file.loadFileAsData(expected)
                &&expected.getSize()==std::size_t(fo)*sizeof(float)
                &&std::memcmp(expected.getData(),result.getReadPointer(0),expected.getSize())==0;
            check(tag,exact);if(error.isNotEmpty())log<<error<<"\n";
            if(result.getNumChannels()==1&&result.getNumSamples()==fo)
                ok&=out.getChildFile(tag+".f32").replaceWithData(result.getReadPointer(0),std::size_t(fo)*sizeof(float));
        }
        auto invalid=r;invalid.outputSampleCount=0;
        check("partial_output_grid_rejected",m5::Mld5Renderer{}.renderSampledElement(invalid,&error).getNumSamples()==0&&error.contains("output grid"));
        invalid=r;invalid.timeMap=warp;
        check("cached_clock_cannot_accept_warp",m5::Mld5Renderer{}.renderSampledElement(invalid,&error).getNumSamples()==0&&error.contains("identity"));
    }
    std::cout<<log<<std::endl;
    return out.getChildFile("verification.txt").replaceWithText(log)&&ok;
}
}
