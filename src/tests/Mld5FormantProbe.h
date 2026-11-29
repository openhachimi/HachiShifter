#pragma once
#include "../backend/Mld5Renderer.h"
#include <cmath>
#include <iostream>
namespace hachi::tests {
// Controlled A6 fixture, not the original singer/analysis. Bypass the host's
// preserve-source shortcut by exercising the renderer directly. Export raw
// float samples so an independent spectral measurement can inspect each result.
inline bool probeMld5Formants(const juce::File& out)
{
    constexpr int rate=48000, count=rate;
    if(out.createDirectory().failed()) return false;
    juce::AudioBuffer<float> source(1,count);source.clear();
    // Periodic excitation passed through a three-resonator vocal tract. No
    // real recording, proprietary data or assumptions about detector output.
    const double centres[]{730.,1210.,2500.}, bandwidths[]{80.,100.,150.};
    for(int h=1;h*220<rate/2;++h){
        const auto omega=juce::MathConstants<double>::twoPi*h*220./rate;
        double amplitude=1./std::sqrt(double(h));
        for(int k=0;k<3;++k){
            const double radius=std::exp(-juce::MathConstants<double>::pi*bandwidths[k]/rate);
            const double c=juce::MathConstants<double>::twoPi*centres[k]/rate;
            amplitude/=std::sqrt((1+radius*radius-2*radius*std::cos(omega-c))*(1+radius*radius-2*radius*std::cos(omega+c)));
        }
        for(int i=0;i<count;++i)source.addSample(0,i,float(amplitude*std::sin(omega*i)));
    }
    source.applyGain(.3f/source.getMagnitude(0,count));
    const auto write=[&](const char* name,const juce::AudioBuffer<float>& pcm){return pcm.getNumChannels()==1&&pcm.getNumSamples()==count&&out.getChildFile(name).replaceWithData(pcm.getReadPointer(0),count*sizeof(float));};
    if(!write("source.f32",source))return false;
    backend::Mld5RenderRequest req;req.input=&source;req.sampleRate=rate;req.targetSamples=count;req.mld5UseNativeGrid=true;req.sourceMidi.assign(201,57.f);req.targetMidi=req.sourceMidi;
    for(int shift:{0,12}){req.formantSemitones.assign(201,float(shift));juce::String error;auto pcm=backend::Mld5Renderer{}.render(req,&error);if(error.isNotEmpty()||!write(shift?"octave.f32":"neutral.f32",pcm)){std::cerr<<error<<std::endl;return false;}}
    return true;
}
}
