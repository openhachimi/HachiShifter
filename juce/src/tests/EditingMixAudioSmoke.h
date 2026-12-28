#pragma once
#include "../AudioEngine.h"
#include <cmath>
#include <iostream>

namespace hachi::tests
{
inline bool smokeEditingMixAudio(const juce::File& output)
{
    if(output.exists()||output.createDirectory().failed())return false;
    bool ok=true;juce::String log,error;
    const auto check=[&](const juce::String& name,bool pass){ok&=pass;log<<name<<"="<<(pass?"PASS":"FAIL")<<"\n";};
    constexpr int rate=48000;
    const auto tone=[&](const juce::String& name,float level){
        const auto file=output.getChildFile(name+".wav");auto stream=file.createOutputStream();
        if(!stream||!stream->openedOk())return juce::File{};
        juce::WavAudioFormat format;
        std::unique_ptr<juce::AudioFormatWriter> writer(format.createWriterFor(stream.get(),rate,2,24,{},0));
        if(!writer)return juce::File{};
        (void)stream.release();
        juce::AudioBuffer<float> pcm(2,rate);
        for(int c=0;c<2;++c)for(int i=0;i<rate;++i)pcm.setSample(c,i,level);
        return writer->writeFromAudioSampleBuffer(pcm,0,rate)?file:juce::File{};
    };
    ProjectData data;
    const auto add=[&](const char* id,float value,bool reference,bool score){
        TrackData t;t.id=id;t.trackType=TrackType::hachi;t.compose=false;t.referenceOnly=reference;t.scoreReferenceOnly=score;
        ClipData c;c.id=juce::String(id)+"-clip";c.durationSeconds=c.sourceDurationSeconds=1.;c.sourceFile=tone(id,value);
        if(c.sourceFile==juce::File{})return false;
        t.clips.push_back(std::move(c));data.tracks.push_back(std::move(t));return true;
    };
    if(!add("edit",.03125f,false,false)||!add("reference",.0625f,true,false)
        ||!add("rest",.125f,false,false)||!add("picture",.25f,false,true))return false;
    // Local editing is only available for an editable melodic track. The
    // note-free stereo fixture still exercises the normal PCM reader path.
    data.tracks.front().compose=true;
    data.tracks.front().referenceTrackId="reference";
    AudioEngine audio(false);audio.prepareToPlay(512,rate);
    audio.setAuditionTrack("edit");audio.syncProject(data);
    const auto block=[&](bool local){
        audio.stop();audio.setPosition(.25);audio.setPlayUntil(0.);
        juce::AudioBuffer<float> pcm(2,512);pcm.clear();
        if(local){if(!audio.playEditingMix())return std::pair{false,-1.f};}
        else audio.play();
        audio.getNextAudioBlock({&pcm,0,pcm.getNumSamples()});
        return std::pair{true,pcm.getSample(0,256)};
    };
    const auto near=[](float a,float b){return std::abs(a-b)<1.e-6f;};
    const auto [beforeReady,before]=block(false);
    check("ordinary_mix_before_local",beforeReady&&near(before,.15625f));
    audio.stop();
    audio.setAuditionTrack("reference");
    audio.syncProject(data);
    check("material_only_sync",near(block(false).second,.0625f));
    audio.stop();

    // Exercise the live document path as well as synchronous preparation.
    // Distinct sample values reveal leakage even if several tracks overlap.
    auto session=data;
    session.tracks[2].accompaniment=true;
    auto second=session.tracks[1];
    second.id="second-material";
    second.clips.front()=session.tracks[3].clips.front();
    second.clips.front().id="second-material-clip";
    session.tracks.push_back(std::move(second));
    constexpr std::uint64_t document=427;
    const auto playFocus=[&](const juce::String& id){
        audio.stop();
        audio.setAuditionTrack(id);
        const auto generation=audio.queueSnapshot(std::make_shared<const ProjectData>(session),
                                                  false,WavExportComponent::full,document);
        const auto deadline=juce::Time::getMillisecondCounterHiRes()+10000.;
        while(audio.completedPreparationGeneration()<generation && juce::Time::getMillisecondCounterHiRes()<deadline)
            juce::Thread::sleep(2);
        if(!generation || audio.completedPreparationGeneration()!=generation)return -1.f;
        return block(false).second;
    };
    check("material_live_normal",near(playFocus("edit"),.15625f));
    check("material_live_only_first",near(playFocus("reference"),.0625f));
    audio.stop();
    const auto resumeAt=audio.position();
    audio.play();
    juce::AudioBuffer<float> resumed(2,512);
    resumed.clear();
    audio.getNextAudioBlock({&resumed,0,resumed.getNumSamples()});
    check("material_live_resume",audio.position()>resumeAt && near(resumed.getSample(0,256),.0625f)
        && near(resumed.getSample(1,256),.0625f) && near(audio.trackPeak("rest"),0.f)
        && near(audio.trackPeak("edit"),0.f));
    session.tracks[1].muted=true;
    audio.updateTrackMix(session,document);
    check("material_live_muted",near(block(false).second,0.f));
    session.tracks[1].muted=false;
    audio.updateTrackMix(session,document);
    check("material_live_unmute",near(block(false).second,.0625f));
    check("material_live_only_second",near(playFocus("second-material"),.25f));
    check("material_live_return_normal",near(playFocus("rest"),.15625f));
    session.tracks[0].solo=true;
    audio.updateTrackMix(session,document);
    check("material_live_manual_solo",near(block(false).second,.03125f));
    session.tracks[0].solo=false;
    audio.updateTrackMix(session,document);
    session.tracks.pop_back();
    check("material_live_deleted_focus",near(playFocus("second-material"),.15625f));
    check("material_live_no_focus",near(playFocus({}),.15625f));
    audio.stop();
    audio.setAuditionTrack("edit");

    audio.setEditingMixTrack("edit");audio.syncProject(data);
    const auto prepared=audio.completedPreparationGeneration();
    for(const auto [position,expected]:{std::pair{0.f,.03125f},std::pair{.25f,.0625f},std::pair{.5f,.09375f},
                                       std::pair{.75f,.15625f},std::pair{1.f,.21875f}})
    {
        audio.setEditingMixPosition(position);
        const auto [started,pcm]=block(true);
        log<<"position="<<juce::String(position,2)<<" PCM="<<juce::String(pcm,8)<<"\n";
        check("local_mix_"+juce::String(position,2),started&&near(pcm,expected)
            &&audio.completedPreparationGeneration()==prepared);
    }
    const auto exportFile=output.getChildFile("standard-export.wav");
    const bool exported=audio.exportWav(exportFile,error,{},0.,0.,{rate,2,24});
    juce::WavAudioFormat wav;
    auto reader=std::unique_ptr<juce::AudioFormatReader>(exported?wav.createReaderFor(exportFile.createInputStream().release(),true):nullptr);
    juce::AudioBuffer<float> exportedPcm(2,64);
    check("export_while_local_mix_armed_excludes_reference",reader&&reader->read(&exportedPcm,0,64,rate/4,true,true)
        &&near(exportedPcm.getSample(0,32),before)&&near(exportedPcm.getSample(1,32),before));
    const auto [liveReady,after]=block(false);
    check("normal_play_ignores_local_mix",liveReady&&after==before);
    data.tracks[1].muted=true;audio.syncProject(data);audio.setEditingMixPosition(.5f);
    const auto [mutedReady,muted]=block(true);
    check("local_mix_respects_reference_mute",mutedReady&&near(muted,.03125f));
    audio.stop();audio.setEditingMixTrack({});
    check("local_mix_requires_explicit_focus",!audio.playEditingMix());
    data.tracks[1].muted=false;
    ProjectModel roleModel;roleModel.resetDocument(data);juce::String roleError;
    check("role_swap_model_for_audio_fixture",roleModel.swapReferenceTrackRoles("edit","reference",roleError));
    const auto swapped=roleModel.snapshot();AudioEngine swappedAudio(false);swappedAudio.prepareToPlay(512,rate);
    swappedAudio.setAuditionTrack("reference");swappedAudio.syncProject(swapped);swappedAudio.setPosition(.25);swappedAudio.play();
    juce::AudioBuffer<float> swappedPcm(2,512);swappedPcm.clear();swappedAudio.getNextAudioBlock({&swappedPcm,0,512});
    log<<"role_swap_normal_pcm="<<juce::String(swappedPcm.getSample(0,256),8)<<"\n";
    check("role_swap_normal_render_uses_new_edit_audio",near(swappedPcm.getSample(0,256),.1875f));
    swappedAudio.setEditingMixTrack("reference");swappedAudio.syncProject(swapped);swappedAudio.setEditingMixPosition(.5f);swappedAudio.stop();swappedAudio.setPosition(.25);
    check("role_swap_local_monitor_blends_new_reference_pair",swappedAudio.playEditingMix());
    juce::AudioBuffer<float> swappedLocal(2,512);swappedLocal.clear();swappedAudio.getNextAudioBlock({&swappedLocal,0,512});
    check("role_swap_local_monitor_pcm_is_consistent",near(swappedLocal.getSample(0,256),.09375f));
    const auto writeRendered=[&](const juce::String& name,bool local)
    {
        AudioEngine renderAudio(false);renderAudio.prepareToPlay(512,rate);renderAudio.setAuditionTrack(local?"reference":"reference");renderAudio.syncProject(swapped);
        if(local){renderAudio.setEditingMixTrack("reference");renderAudio.setEditingMixPosition(.5f);}
        const auto deadline=juce::Time::getMillisecondCounterHiRes()+10000.;while(renderAudio.preparationPending()&&juce::Time::getMillisecondCounterHiRes()<deadline)juce::Thread::sleep(2);
        renderAudio.setPosition(0.);renderAudio.stop();if(local){if(!renderAudio.playEditingMix())return false;}else renderAudio.play();
        juce::AudioBuffer<float> full(2,rate);full.clear();int offset=0;
        while(offset<rate){const auto count=std::min(512,rate-offset);renderAudio.getNextAudioBlock({&full,offset,count});offset+=count;}
        auto file=output.getChildFile(name);auto stream=file.createOutputStream();if(!stream)return false;juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatWriter> writer(wav.createWriterFor(stream.get(),rate,2,24,{},0));if(!writer)return false;stream.release();return writer->writeFromAudioSampleBuffer(full,0,rate);
    };
    check("role_swap_rendered_wav_written",writeRendered("role-swap-normal.wav",false));
    swappedAudio.stop();
    if(error.isNotEmpty())log<<error<<"\n";
    std::cout<<log<<std::endl;
    return output.getChildFile("verification.txt").replaceWithText(log)&&ok;
}
}
