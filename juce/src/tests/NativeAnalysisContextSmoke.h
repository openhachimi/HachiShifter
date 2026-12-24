#pragma once
#include "../backend/NsfHifiganRenderer.h"
#include <iostream>
namespace hachi
{
inline bool runNativeAnalysisContextSmoke(const juce::File& output)
{
    const auto root=output.getChildFile("analysis-window-"+juce::Uuid().toString());root.createDirectory();
    // Metadata-only model pack fixture: never load this stub into ONNX or claim inference.
    if(!root.getChildFile("pc_nsf_hifigan.onnx").replaceWithText("metadata-test-only"))return false;
    const auto config=root.getChildFile("config.json");juce::String log;bool ok=true;
    const auto check=[&](const char* name,bool pass){ok&=pass;log+=juce::String(name)+"="+(pass?"PASS":"FAIL")+"\n";std::cout<<name<<"="<<pass<<std::endl;};
    struct Case{int rate,window,fft,hop,mels;};
    for(const auto c:{Case{44100,2048,2048,512,128},Case{48000,960,1024,240,80},Case{24000,1024,1024,256,80},Case{32000,640,1024,160,80}})
    {
        auto* value=new juce::DynamicObject;value->setProperty("sampling_rate",c.rate);value->setProperty("win_size",c.window);value->setProperty("n_fft",c.fft);value->setProperty("hop_size",c.hop);value->setProperty("num_mels",c.mels);value->setProperty("fmin",40);value->setProperty("fmax",c.rate*.45);
        check("write_owned_config",config.replaceWithText(juce::JSON::toString(juce::var(value))));
        const auto context=backend::NsfHifiganRenderer::sourceAnalysisContextSeconds(root);
        check("actual_configured_half_window_not_material_specific_24ms",std::abs(context-.5*c.window/c.rate)<1.e-12);
    }
    const auto stamp=config.getLastModificationTime();
    check("invalid_window_rejected_not_guessed",config.replaceWithText(R"({"sampling_rate":48000,"win_size":2049,"n_fft":2048,"hop_size":256,"num_mels":80,"fmin":40,"fmax":20000})")&&backend::NsfHifiganRenderer::sourceAnalysisContextSeconds(root)==0.);
    config.setLastModificationTime(stamp);
    check("changed_config_no_stale_revision_cache",config.replaceWithText(R"({"sampling_rate":48000,"win_size":480,"n_fft":1024,"hop_size":120,"num_mels":80,"fmin":40,"fmax":20000})")&&std::abs(backend::NsfHifiganRenderer::sourceAnalysisContextSeconds(root)-.005)<1.e-12);
    return output.getChildFile("analysis-context-verification.txt").replaceWithText(log)&&ok;
}
}
