#pragma once
#include "../AudioEngine.h"
#include <iostream>

namespace hachi
{
// The upstream solo regression is a fixed audition window, not a general
// verdict on arbitrary projects. Never save the changed solo state.
inline bool pianoProjectInspection(const juce::File& file, const juce::File& folder)
{
    if (!file.existsAsFile() || folder.exists() || folder.createDirectory().failed()) return false;
    const auto hash = juce::SHA256(file).toHexString();
    ProjectModel model;
    juce::String error;
    if (!model.load(file,error)) { std::cerr << error << std::endl; return false; }
    auto data = model.snapshot();
    const auto measure = [](const ProjectData& project) -> std::optional<float>
    {
        AudioEngine audio(false);
        audio.prepareToPlay(512,44100);
        std::vector<juce::String> selected;
        for (const auto& track : project.tracks)
            for (const auto& clip : track.clips)
                if (!clip.notes.empty()) selected.push_back(clip.notes.front().id);
        if (selected.empty()) return {};
        audio.setUtauRenderNoteSelection(selected);
        audio.syncProject(project);
        const auto deadline = juce::Time::getMillisecondCounterHiRes()+60000.;
        while (audio.renderProgress()) {
            if (juce::Time::getMillisecondCounterHiRes()>=deadline) return {};
            juce::Thread::sleep(10);
        }
        audio.setPosition(16.8);
        audio.play();
        juce::AudioBuffer<float> samples(2,22050);
        samples.clear();
        for (int p=0;p<samples.getNumSamples();p+=512) {
            juce::AudioSourceChannelInfo block(&samples,p,std::min(512,samples.getNumSamples()-p));
            audio.getNextAudioBlock(block);
        }
        audio.stop();
        std::cout << "warnings=" << audio.activeRenderWarnings() << std::endl;
        return samples.getRMSLevel(0,0,samples.getNumSamples());
    };
    const auto original=measure(data);
    if (!original) return false;
    for (auto& track:data.tracks) track.solo=false;
    const auto cleared=measure(data);
    if (!cleared) return false;
    const bool unchanged=file.existsAsFile() && hash==juce::SHA256(file).toHexString();
    std::cout << "saved_project_rms=" << *original << "|without_solo_rms=" << *cleared
              << "|original_untouched=" << unchanged << std::endl;
    return *original==0 && *cleared>.001f && unchanged;
}
}
