#pragma once
#include "../MainComponent.h"
#include <cmath>
#include <iostream>
#if JUCE_WINDOWS
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#ifdef near
#undef near
#endif
#ifdef far
#undef far
#endif
#ifdef small
#undef small
#endif
#endif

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
#if JUCE_WINDOWS
    // Use the real drop handlers and actual analyser, without touching a user project.
    const auto materialDrop=[&]{
        const auto file=output.getChildFile("material-test.wav");
        {
            auto stream=file.createOutputStream();
            if(!stream||!stream->openedOk())return false;
            juce::WavAudioFormat wav;
            std::unique_ptr<juce::AudioFormatWriter> writer(wav.createWriterFor(stream.get(),48000,1,24,{},0));
            if(!writer)return false;
            (void)stream.release();
            juce::AudioBuffer<float> signal(1,48000);
            for(int i=0;i<signal.getNumSamples();++i){
                const double t=i/48000.,phase=juce::MathConstants<double>::twoPi*261.6256*t;
                signal.setSample(0,i,float(.24*std::clamp(std::min(t-.04,.96-t)*40.,0.,1.)
                    *(std::sin(phase)+.48*std::sin(phase*2)+.3*std::sin(phase*3))));
            }
            if(!writer->writeFromAudioSampleBuffer(signal,0,signal.getNumSamples()))return false;
        }
        const auto waitForNotes=[&](std::optional<std::uint64_t> beforeImport=std::nullopt){
            const auto deadline=juce::Time::getMillisecondCounterHiRes()+45000.;
            while((pendingNativeAnalyses>0 || (beforeImport&&project.revisionNumber()==*beforeImport))
                  && juce::Time::getMillisecondCounterHiRes()<deadline){
                MSG msg{};
                for(int i=0;i<64 && PeekMessageW(&msg,nullptr,0,0,PM_REMOVE);++i){
                    if(msg.message==WM_QUIT){PostQuitMessage(int(msg.wParam));return false;}
                    TranslateMessage(&msg);DispatchMessageW(&msg);
                }
                juce::Thread::sleep(4);
            }
            project.dispatchPendingMessages();
            return pendingNativeAnalyses==0;
        };
        project.resetDocument(ProjectData{});
        project.dispatchPendingMessages();
        tracksCollapsed=false;
        setSize(1320,890);resized();
        addReferenceTrackFromMenu();
        project.dispatchPendingMessages();
        const auto material=selectedTrackId;
        const auto created=project.snapshot();
        const bool ready=created.tracks.size()==1&&created.tracks.front().referenceOnly
            &&created.tracks.front().compose&&pianoRoll.hasFocusedTrack(material)&&projectedTrackEditable;
        check("material_created_in_tuning_mode",ready);
        if(!ready)return false;
        pianoRoll.setPixelsPerSecond(160.f);pianoViewport.setViewPosition(0,pianoViewport.getViewPositionY());
        const auto roll=pianoViewport.getBounds();
        const int firstX=roll.getX()+98;
        const auto firstStart=audioDropTarget(firstX,roll.getCentreY()).first;
        filesDropped({file.getFullPathName()},firstX,roll.getCentreY());
        if(!waitForNotes())return false;
        const auto first=project.snapshot();
        const bool kept=first.tracks.size()==1&&first.tracks.front().clips.size()==1
            &&first.tracks.front().id==material&&first.tracks.front().referenceOnly;
        check("material_roll_drop_reuses_lane",kept);
        if(!kept)return false;
        const auto& clip=first.tracks.front().clips.front();
        check("material_drop_position",std::abs(clip.startSeconds-firstStart)<1.e-6);
        const auto note=std::find_if(clip.notes.begin(),clip.notes.end(),[](const auto& n){return !n.nativeUnpitched;});
        log<<"material_notes="<<int(clip.notes.size())<<" backend="<<lastNativeAnalysisBackend<<"\n";
        check("material_analysis_pitch",note!=clip.notes.end()&&clip.nativeSourcePitch&&!clip.nativeSourcePitch->empty());
        if(note==clip.notes.end()){log<<lastNativeAnalysisTrace<<"\n";return false;}
        pianoRoll.diagnosticRefresh();
        (void)pianoRoll.createComponentSnapshot(pianoRoll.getLocalBounds().withWidth(640));
        bool visible=false;
        for(std::size_t i=0;i<pianoRoll.diagnosticHitCount();++i)
            visible|=pianoRoll.diagnosticHitNoteId(i)==note->id;
        check("material_note_visible_and_pickable",visible&&pianoRoll.separationToolsAvailable()&&timeHandleButton.isEnabled());
        bool hints=false;
        auto menu=clipContextMenu(clip.id,clip.startSeconds+.3);
        for(juce::PopupMenu::MenuItemIterator it(menu,true);it.next();)
            if(it.getItem().itemID==3&&it.getItem().isEnabled)hints=true;
        clipContextMenuItemChosen(3,clip.id,clip.startSeconds+.3);
        check("material_note_hints",hints&&project.snapshot().tracks.front().clips.front().showNoteHints);
        const auto targetMidi=note->midiNote+2.f;
        project.setNotesMidi({note->id},targetMidi);
        const auto edited=project.snapshot();
        const auto& notes=edited.tracks.front().clips.front().notes;
        check("material_pitch_edit",std::any_of(notes.begin(),notes.end(),[&](const auto& n){
            return n.id==note->id&&std::abs(n.midiNote-targetMidi)<1.e-5f;}));
        const auto song=output.getChildFile("material.hspx");
        ProjectModel restored;juce::String error;
        const bool persisted=project.save(song,error)&&restored.load(song,error);
        const auto saved=restored.snapshot();
        check("material_reopen_keeps_role_and_tuning",persisted&&saved.tracks.size()==1&&saved.tracks.front().compose
            &&saved.tracks.front().referenceOnly&&!saved.tracks.front().clips.empty()
            &&saved.tracks.front().clips.front().showNoteHints);
        if(persisted&&saved.tracks.size()==1){
            AudioEngine rendered(false);
            rendered.prepareToPlay(512,48000);
            rendered.setAuditionTrack(material);
            rendered.syncProject(saved);
            const auto renderDeadline=juce::Time::getMillisecondCounterHiRes()+45000.;
            while(rendered.renderProgress()&&juce::Time::getMillisecondCounterHiRes()<renderDeadline)
                juce::Thread::sleep(5);
            const auto pitched=output.getChildFile("material-pitched.wav");
            check("material_tuned_audio_rendered",rendered.exportWav(pitched,error,{},0.,0.,{48000,2,24}));
            if(error.isNotEmpty())log<<error<<"\n";
        }
        project.setTrackCompose(material,false);
        project.dispatchPendingMessages();
        const auto disabled = project.serializeState();
        ProjectModel reopened;
        check("material_explicit_off_survives_reopen",reopened.loadSerializedState(disabled,{},error)
            && !reopened.snapshot().tracks.front().compose);
        auto legacy = juce::ValueTree::readFromData(disabled.getData(),disabled.getSize());
        auto oldTrack = legacy.getChildWithName("Track");
        oldTrack.removeProperty("materialTuningVersion",nullptr);
        oldTrack.getChildWithName("Clip").setProperty("showNoteHints",false,nullptr);
        legacy.setProperty("lastActiveTrackId",material,nullptr);
        const auto loadLegacy = [&]{
            juce::MemoryOutputStream bytes;
            legacy.writeToStream(bytes);
            return reopened.loadSerializedState(bytes.getMemoryBlock(),{},error);
        };
        if (!loadLegacy()) return false;
        const auto upgraded = reopened.snapshot();
        const auto& lane = upgraded.tracks.front();
        check("material_legacy_notes_restore_tuning",lane.referenceOnly && lane.compose && lane.clips.size()==1
            && !lane.clips.front().showNoteHints && lane.clips.front().notes.size()==notes.size()
            && lane.clips.front().nativeSourcePitch && lane.clips.front().notes.front().id==notes.front().id);
        oldTrack.setProperty("referenceOnly",false,nullptr);
        check("material_ordinary_track_stays_off",loadLegacy()&&!reopened.snapshot().tracks.front().compose);
        oldTrack.setProperty("referenceOnly",true,nullptr);
        juce::ValueTree partner("Track");
        partner.setProperty("id","partner",nullptr);
        partner.setProperty("referenceTrackId",material,nullptr);
        legacy.addChild(partner,-1,nullptr);
        check("material_paired_reference_stays_off",loadLegacy()&&!reopened.snapshot().tracks.front().compose);
        ProjectModel transfer;
        auto transferData=first;
        transferData.tracks.front().referenceOnly=false;
        TrackData target;
        target.id="material-target";target.compose=false;target.referenceOnly=true;target.trackType=TrackType::hachi;
        transferData.tracks.push_back(target);
        transfer.resetDocument(std::move(transferData));
        const auto arrived = [&]{
            const auto snapshot=transfer.snapshot();
            const auto& dest=snapshot.tracks.back();
            return snapshot.tracks.size()==2 && dest.compose && dest.referenceOnly
                && dest.clips.size()==1 && !dest.clips.front().notes.empty();
        };
        transfer.moveClips({clip.id},0.,1);
        check("material_move_shows_notes_and_undo",arrived() && transfer.undo() && !transfer.snapshot().tracks.back().compose);
        check("material_copy_shows_notes_and_undo",transfer.duplicateClip(clip.id,0.,target.id).isNotEmpty()
            && arrived() && transfer.undo() && !transfer.snapshot().tracks.back().compose);
        std::map<juce::String,juce::String> mapping;
        check("material_batch_copy_shows_notes",transfer.duplicateClips({clip.id},0.,target.id,mapping).size()==1 && arrived());
        timelineViewport.setViewPosition(0,0);
        const int rowY=timelineViewport.getY()+timeline.getRulerHeight()+timeline.getRowHeight()/2;
        const int rowX=timelineViewport.getX()+timeline.pixelForSeconds(2.);
        const auto header=audioDropTarget(trackViewport.getX()+20,rowY);
        check("material_header_targets_playhead",header.second==material&&std::abs(header.first-audio.position())<1.e-6);
        filesDropped({file.getFullPathName(),file.getFullPathName()},rowX,rowY);
        if(!waitForNotes())return false;
        const auto placed=project.snapshot();
        const auto& clips=placed.tracks.front().clips;
        check("material_old_lane_timeline_multidrop",placed.tracks.size()==1&&placed.tracks.front().compose
            &&placed.tracks.front().referenceOnly&&clips.size()==3&&clips[2].startSeconds>=clips[1].startSeconds+.999);
        ProjectModel old;
        const auto id=old.addTrack("legacy",false,true);
        const auto added=old.addAudioFile(file,1.,.5,id,nullptr,UtauMode::mou,false);
        const bool enabled=added.isNotEmpty()&&old.snapshot().tracks.front().compose;
        check("material_insert_undo_preserves_old_switch",enabled&&old.undo()&&!old.snapshot().tracks.front().compose
            &&old.snapshot().tracks.front().clips.empty()&&old.redo()&&old.snapshot().tracks.front().compose);
        ProjectModel bank;
        const auto bankId=bank.addTrack("material",false,true);
        SampleRegionSetting row;row.name="sample";row.materialAudioId="sample";row.materialRegionId="part";
        row.regionStartSeconds=.01;row.alignmentSeconds=.02;row.regionEndSeconds=.25;
        const auto part=bank.addMaterialPronunciations(file,{row},{"part"},.75,bankId,error);
        const auto bankData=bank.snapshot();
        check("material_annotated_drop_reuses_lane",part.isNotEmpty()&&bankData.tracks.size()==1
            &&bankData.tracks.front().referenceOnly&&bankData.tracks.front().compose
            &&bankData.tracks.front().clips.size()==1&&!bankData.tracks.front().clips.front().notes.empty());
        const auto library=output.getChildFile("test-library");
        const auto source=library.getChildFile("annotated.wav");
        if(library.createDirectory().failed()||!file.copyFileTo(source))return false;
        OttoMaterialIO::Document manifest;
        manifest.audio={{row.materialAudioId,source.getFileName(),{row}}};
        if(!OttoMaterialIO::saveDocument(library.getChildFile("otto.ini"),manifest,error))return false;
        setAssetManagerVisible(true);
        if(!assetManager||assetManager->diagnosticRegisterFolder(library)<0)return false;
        project.setTrackCompose(material,false);
        project.dispatchPendingMessages();
        const auto revision=project.revisionNumber();
        const auto payload=assetManager->pronunciationDragDescription(source,{row.materialRegionId},row.materialAudioId);
        const auto point=pianoViewport.getPosition()+juce::Point<int>(150,40);
        juce::DragAndDropTarget::SourceDetails drop(payload,assetManager.get(),point);
        if(!isInterestedInDragSource(drop))return false;
        itemDropped(drop);
        if(!waitForNotes(revision))return false;
        const auto dragged=project.snapshot();
        check("material_manager_drop_reuses_lane",dragged.tracks.size()==1&&dragged.tracks.front().clips.size()==4
            &&dragged.tracks.front().compose&&dragged.tracks.front().referenceOnly&&dragged.tracks.front().id==material
            &&std::any_of(dragged.tracks.front().clips.begin(),dragged.tracks.front().clips.end(),
                [&](const auto& c){return c.sourceFile==source&&!c.notes.empty();}));
        return true;
    };
    check("material_drop_completed",materialDrop());
    // Optional fixture. Parse the whole file but render only the last active material track.
    const auto legacyFile=fixture.getChildFile("legacy-material.hjpx");
    if (legacyFile.existsAsFile())
    {
        const auto inspectLegacy=[&]{
            ProjectModel original;juce::String error;
            if (!original.load(legacyFile,error)) return false;
            auto state=original.snapshot();
            const auto focus=state.lastActiveTrackId;
            std::erase_if(state.tracks,[&](const auto& track){return track.id!=focus;});
            if(state.tracks.size()!=1 || !state.tracks.front().referenceOnly) return false;
            state.nativeConnections.clear();state.nativeVirtualGroups.clear();
            state.consonantMerges.clear();state.logicalTransitions.clear();
            project.resetDocument(std::move(state));
            setSize(1820,1120);resized();
            if(!finishProjectLoad(legacyFile,false,false,{}))return false;
            project.dispatchPendingMessages();
            const auto view=pianoViewport.getViewArea();
            const auto shot=pianoRoll.createComponentSnapshot(view);
            if(auto out=output.getChildFile("legacy-roll.png").createOutputStream())
                juce::PNGImageFormat().writeImageToStream(shot,*out);
            const auto active=project.snapshot();
            const auto& lane=active.tracks.front();
            std::set<juce::String> visibleIds;
            for(size_t i=0;i<pianoRoll.diagnosticHitCount();++i)
                if(view.toFloat().intersects(pianoRoll.diagnosticHitBounds(i)))
                    visibleIds.insert(pianoRoll.diagnosticHitNoteId(i));
            int total=0, pitched=0;
            for(const auto& c:lane.clips)for(const auto& n:c.notes)
            {
                ++total;
                if(!n.nativeUnpitched && visibleIds.contains(n.id)
                    && pianoRoll.diagnosticPitchLineAt(n.id,c.startSeconds+n.startSeconds+n.durationSeconds*.5))
                    ++pitched;
            }
            log<<"legacy_notes="<<total<<" visible="<<int(visibleIds.size())<<" visible_pitched="<<pitched
                <<" compose="<<int(lane.compose)<<" editable="<<int(projectedTrackEditable)<<"\n";
            return lane.compose && selectedTrackId==focus && pianoRoll.hasFocusedTrack(focus)
                && projectedTrackEditable && pitched>0;
        };
        check("material_legacy_project_visible",inspectLegacy());
    }
#endif
    std::cout<<log<<std::endl;
    return output.getChildFile("verification.txt").replaceWithText(log)&&ok;
}
}
