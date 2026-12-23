#pragma once
#include "../MainComponent.h"
#include <cmath>
#include <iostream>

namespace hachi
{
bool MainComponent::diagnosticEditingMixMenu(const juce::File& fixture,const juce::File& output)
{
    if(output.exists()||output.createDirectory().failed())return false;
    stopTimer();stopOtoPreviews();audio.devices().closeAudioDevice();audio.prepareToPlay(512,48000);
    const juce::ScopedValueSetter offline(editingMixOfflineForTest,true);
    juce::String log;bool ok=true;
    const auto check=[&](const char* label,bool pass){log<<label<<"="<<(pass?"PASS":"FAIL")<<"\n";ok&=pass;};
    ProjectData data;
    for(const auto* id:{"edit","reference","rest","picture"})
    {
        const juce::String key(id);
        TrackData track;track.id=track.name=key;track.trackType=TrackType::hachi;
        track.compose=key=="edit";track.referenceOnly=key=="reference";track.scoreReferenceOnly=key=="picture";
        if(track.compose)track.referenceTrackId="reference";
        ClipData clip;clip.id=key+"-clip";clip.sourceFile=fixture.getChildFile(key+".wav");
        clip.durationSeconds=clip.sourceDurationSeconds=1.;
        if(!clip.sourceFile.existsAsFile())return false;
        track.clips.push_back(std::move(clip));data.tracks.push_back(std::move(track));
    }
    project.resetDocument(data);project.dispatchPendingMessages();diagnosticSelectTrack("edit");
    const auto original=project.contentFingerprint();const auto revision=project.revisionNumber();
    const auto menuItems=[&]{
        int count=0;auto menu=getMenuForIndex(2,{});
        for(juce::PopupMenu::MenuItemIterator it(menu,true);it.next();)
            if(it.getItem().itemID>=editingMixFirstMenuItem&&it.getItem().itemID<=editingMixLastMenuItem)++count;
        return count;
    };
    check("track_menu_contains_three_local_playback_commands",menuItems()==3);
    const auto prepared=[&]{
        const auto deadline=juce::Time::getMillisecondCounterHiRes()+10000.;
        while(audio.preparationPending()&&juce::Time::getMillisecondCounterHiRes()<deadline)juce::Thread::sleep(2);
        return !audio.preparationPending();
    };
    audio.setPosition(.25);
    menuItemSelected(editingMixFirstMenuItem+1,2);
    check("initial_request_armed_while_focus_is_current",pendingEditingMixTrack=="edit");
    if(stopButton.onClick)stopButton.onClick();
    const auto firstReady=prepared();finishPendingEditingMixPlayback();
    check("stop_cancels_pending_local_start",firstReady&&pendingEditingMixTrack.isEmpty()&&!audio.isPlaying());
    const auto levels=std::array{.03125f,.09375f,.21875f};
    const char* labels[]{"menu_edit_only_pcm","menu_edit_plus_reference_pcm","menu_all_tracks_pcm"};
    for(int i=0;i<3;++i)
    {
        audio.setPosition(.25);menuItemSelected(editingMixFirstMenuItem+i,2);
        const bool ready=prepared();finishPendingEditingMixPlayback();
        juce::AudioBuffer<float> pcm(2,512);pcm.clear();audio.getNextAudioBlock({&pcm,0,512});
        check(labels[i],ready&&audio.isPlaying()&&pendingEditingMixTrack.isEmpty()
            &&std::abs(pcm.getSample(0,256)-levels[std::size_t(i)])<1.e-6f
            &&std::abs(pcm.getSample(1,256)-levels[std::size_t(i)])<1.e-6f);
    }
    setSize(1280,760);
    const auto generation=audio.completedPreparationGeneration();
    const auto beforeFader=audio.position();
    menuItemSelected(editingMixFaderMenuItem,2);
    check("local_fader_opens_at_selected_mix",editingMixFader!=nullptr&&editingMixFader->getValue()==1.&&audio.isPlaying());
    if(editingMixFader!=nullptr)
    {
        editingMixFader->setValue(.25,juce::sendNotificationSync);
        juce::AudioBuffer<float> faderPcm(2,512);faderPcm.clear();audio.getNextAudioBlock({&faderPcm,0,512});
        check("live_fader_interpolates_without_seek_or_preparation",audio.isPlaying()
            &&std::abs(audio.position()-beforeFader-512./48000.)<1.e-7
            &&std::abs(faderPcm.getSample(0,256)-.0625f)<1.e-6f
            &&!audio.preparationPending()&&audio.completedPreparationGeneration()==generation);
    }
    if(editingMixFaderPopup!=nullptr)editingMixFaderPopup->dismiss();
    audio.stop();audio.setPosition(.1);
    pianoRoll.setTool(PianoRollComponent::Tool::note);
    pianoRoll.setPixelsPerSecond(160.f);pianoViewport.setViewPosition(0,pianoViewport.getViewPositionY());
    const auto y=float(pianoViewport.getViewPositionY()+40);
    const auto click=[&](juce::Point<float> pt,int modifiers){
        const auto now=juce::Time::getCurrentTime();
        return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(),pt,
            juce::ModifierKeys(modifiers),0,0,0,0,0,&pianoRoll,&pianoRoll,now,pt,now,2,false);
    };
    constexpr auto left=juce::ModifierKeys::leftButtonModifier;
    pianoRoll.mouseDoubleClick(click({20.f,y},left));
    pianoRoll.mouseDoubleClick(click({98.f,y},left|juce::ModifierKeys::shiftModifier));
    check("keyboard_and_modified_double_clicks_do_not_start_local",!audio.isPlaying()&&pendingEditingMixTrack.isEmpty());
    pianoRoll.mouseDoubleClick(click({98.f,y},left));
    const bool seekReady=prepared();finishPendingEditingMixPlayback();
    const auto start=audio.position();
    juce::AudioBuffer<float> gesturePcm(2,512);gesturePcm.clear();audio.getNextAudioBlock({&gesturePcm,0,512});
    check("plain_background_double_click_starts_at_pointer_with_last_mix",seekReady&&audio.isPlaying()
        &&std::abs(start-.25)<1.e-6&&std::abs(gesturePcm.getSample(0,256)-.0625f)<1.e-6f);
    diagnosticSelectTrack("rest");
    gesturePcm.clear();audio.getNextAudioBlock({&gesturePcm,0,512});
    check("track_switch_keeps_local_mix_and_clock",audio.isPlaying()&&audio.position()>start&&deferredSongSync
        &&std::abs(gesturePcm.getSample(0,256)-.0625f)<1.e-6f);
    togglePlayback();check("local_stop_applies_focus",!audio.isPlaying()&&!deferredSongSync&&prepared());
    menuItemSelected(editingMixFirstMenuItem,2);
    finishPendingEditingMixPlayback();
    check("noneditable_track_cannot_dispatch_local_playback",!audio.isPlaying()&&pendingEditingMixTrack.isEmpty());
    check("commands_leave_project_and_revision_unchanged",project.contentFingerprint()==original&&project.revisionNumber()==revision);
    audio.stop();
    std::cout<<log<<std::endl;
    return output.getChildFile("verification.txt").replaceWithText(log)&&ok;
}
}
