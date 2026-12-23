#pragma once
#include "../MainComponent.h"
#include "../backend/McpServer.h"
#include <iostream>

namespace hachi
{
inline bool MainComponent::diagnosticUtauSelectionScope(const juce::File& output)
{
    using namespace backend;
    stopTimer(); audio.stop(); bool ok=true; int checks=0;
    const auto check=[&](const juce::String& name,bool value)
    { ++checks;ok &= value;std::cout<<name<<"="<<value<<std::endl; };
    check("output",output.createDirectory().wasOk());
    pianoRoll.setReadsVoicebankInBackground(false);setSize(1400,1000);
    const auto pump=[&]
    {
       #if JUCE_WINDOWS
        MSG message{};
        for(int i=0;i<256&&PeekMessageW(&message,nullptr,0,0,PM_REMOVE);++i)
        {if(message.message==WM_QUIT){PostQuitMessage(static_cast<int>(message.wParam));break;}TranslateMessage(&message);DispatchMessageW(&message);}
       #endif
        project.dispatchPendingMessages();
    };
    const auto noteJson=[](const NoteData& n){return juce::JSON::toString(McpServer::noteJson(n),false);};
    for(int mode=0;mode<4;++mode)
    {
        ProjectData data;TrackData track;track.id="scope-track";track.trackType=TrackType::utau;
        track.compose=false;track.pitchAlgorithm=PitchAlgorithm::utau;
        track.utauMode=mode==1?UtauMode::jie:mode==2?UtauMode::mou:UtauMode::classic;
        track.chineseCvvc=mode==3;
        ClipData clip;clip.id="scope-clip";clip.durationSeconds=15;
        for(int i=0;i<5;++i)
        {NoteData n;n.id="n"+juce::String(i);n.startSeconds=i<3?i:10+(i-3)*.1;
         n.durationSeconds=.6;n.midiNote=60+i;n.label=i<3?"aa":"unknown-distant";clip.notes.push_back(n);}
        track.clips.push_back(clip);data.tracks.push_back(track);
        auto other=track;other.id="other-track";other.clips[0].id="other-clip";
        for(auto& n:other.clips[0].notes)n.id="other-"+n.id;
        data.tracks.push_back(other);
        project.resetDocument(data);project.dispatchPendingMessages();
        selectedTrackId=track.id;selectedClipId=clip.id;selectedNoteId="n0";
        pianoRoll.setFocusedTrack(track.id);refreshProjectControls();
        pianoRoll.setSelectedNoteIds({"n0","n2"});refreshSelectedNoteParameter();
        const auto before=project.snapshot();
        const auto untouched=[&]
        {
            const auto now=project.snapshot();
            for(int i:{1,3,4})if(noteJson(now.tracks[0].clips[0].notes[i])!=noteJson(before.tracks[0].clips[0].notes[i]))return false;
            for(int i=0;i<5;++i)if(noteJson(now.tracks[1].clips[0].notes[i])!=noteJson(before.tracks[1].clips[0].notes[i]))return false;
            return true;
        };
        noteConsonantVelocityEditor.setText("137",false);noteConsonantVelocityDirty=true;commitNoteConsonantVelocity();
        noteFlagsEditor.setText("g12",false);noteFlagsDirty=true;commitNoteFlags();
        flagCurveButton.setToggleState(true,juce::dontSendNotification);flagCurveButton.onClick();
        project.dispatchPendingMessages();
        const auto edited=project.snapshot();
        check(juce::String(mode)+"_velocity_flags_exact_noncontiguous_selection",untouched()
            &&edited.tracks[0].clips[0].notes[0].utauConsonantVelocity==137
            &&edited.tracks[0].clips[0].notes[2].utauFlags=="g12"
            &&edited.tracks[0].clips[0].notes[2].utauFlagCurveEnabled);
        pianoRoll.setSelectedNoteIds({"n0"});
        pianoRoll.diagnosticShowBatchLyrics("n0");
        auto* dialog=dynamic_cast<juce::AlertWindow*>(juce::Component::getCurrentlyModalComponent());
        check("batch_dialog_opens",dialog!=nullptr);
        if(dialog){dialog->getTextEditor("lyrics")->setText("one two three");dialog->exitModalState(1);pump();}
        check(juce::String(mode)+"_single_selected_batch_does_not_fill_following_notes",untouched()
            &&project.snapshot().tracks[0].clips[0].notes[0].label=="one"
            &&project.snapshot().tracks[0].clips[0].notes[2].label=="aa");
        pianoRoll.setSelectedNoteIds({"n2","n0"});pianoRoll.diagnosticShowBatchLyrics("n0");
        dialog=dynamic_cast<juce::AlertWindow*>(juce::Component::getCurrentlyModalComponent());
        if(dialog){dialog->getTextEditor("lyrics")->setText("first second excess");dialog->exitModalState(1);pump();}
        check(juce::String(mode)+"_batch_uses_time_order_and_skips_unselected",untouched()
            &&project.snapshot().tracks[0].clips[0].notes[0].label=="first"
            &&project.snapshot().tracks[0].clips[0].notes[2].label=="second");
        pianoRoll.diagnosticShowBatchLyrics("n0");
        dialog=dynamic_cast<juce::AlertWindow*>(juce::Component::getCurrentlyModalComponent());
        if(!dialog)return false;
        dialog->getTextEditor("lyrics")->setText("stale");pianoRoll.setSelectedNoteIds({"n1"});dialog->exitModalState(1);pump();
        check("changed_selection_aborts_batch",untouched()&&project.snapshot().tracks[0].clips[0].notes[0].label=="first");
        pianoRoll.setSelectedNoteIds({"n0"});pianoRoll.diagnosticShowBatchLyrics("n0");
        dialog=dynamic_cast<juce::AlertWindow*>(juce::Component::getCurrentlyModalComponent());
        if(!dialog)return false;
        dialog->getTextEditor("lyrics")->setText("stale");pianoRoll.clearNoteSelection();dialog->exitModalState(1);pump();
        check("cleared_single_selection_aborts_batch",untouched()&&project.snapshot().tracks[0].clips[0].notes[0].label=="first");
        const auto stamp=project.contentFingerprint();pianoRoll.clearNoteSelection();
        check("empty_envelope_preset_does_not_edit",pianoRoll.applyEnvelopePreset(PianoRollComponent::envelopePresets().front())==0
            &&project.contentFingerprint()==stamp);
        if(mode!=3)
        {
            pianoRoll.setSelectedNoteIds({"n0","n2"});
            check("selected_envelope_preset",pianoRoll.applyEnvelopePreset(PianoRollComponent::envelopePresets().front())==2&&untouched());
            check("envelope_undo_keeps_other_notes",project.undo()&&project.contentFingerprint()==stamp);
        }
        std::vector<juce::String> scope;juce::String error;
        check("omitted_scope_uses_current",McpServer::resolveUtauRenderSelection(data,juce::JSON::parse("{}"),{"n0"},scope,error)&&scope==std::vector<juce::String>{"n0"});
        check("empty_scope_stays_empty",McpServer::resolveUtauRenderSelection(data,juce::JSON::parse(R"({"note_ids":[]})"),{"n0"},scope,error)&&scope.empty());
        check("headless_omitted_scope_is_empty",McpServer::resolveUtauRenderSelection(data,juce::JSON::parse("{}"),{},scope,error)&&scope.empty());
        check("invalid_scope_rejected",!McpServer::resolveUtauRenderSelection(data,juce::JSON::parse(R"({"note_ids":["deleted"]})"),{},scope,error));
        check("whole_scope_explicit",McpServer::resolveUtauRenderSelection(data,juce::JSON::parse(R"({"whole_project":true})"),{},scope,error)&&scope.size()==10);
        check("ambiguous_scope_rejected",!McpServer::resolveUtauRenderSelection(data,juce::JSON::parse(R"({"whole_project":true,"note_ids":[]})"),{},scope,error));
        const auto saved=output.getChildFile("mode-"+juce::String(mode)+".hjpx");ProjectModel reopened;
        check("selection_edits_roundtrip",project.save(saved,error)&&reopened.load(saved,error)
            &&noteJson(reopened.snapshot().tracks[0].clips[0].notes[1])==noteJson(before.tracks[0].clips[0].notes[1]));
    }
    for(auto type:{TrackType::hachi,TrackType::diffSinger}){
        ProjectData data;TrackData track;track.id="scope";track.trackType=type;track.compose=false;
        track.pitchAlgorithm=type==TrackType::hachi?PitchAlgorithm::mld5:PitchAlgorithm::utau;
        ClipData clip;clip.id="clip";clip.durationSeconds=4;
        for(int i=0;i<3;++i){NoteData n;n.id="scope-"+juce::String(i);n.startSeconds=i;n.durationSeconds=.5;n.label="a";clip.notes.push_back(n);}
        track.clips={clip};data.tracks={track};project.resetDocument(data);project.dispatchPendingMessages();
        pianoRoll.setFocusedTrack(track.id);pianoRoll.diagnosticRefresh();pianoRoll.setSelectedNoteIds({"scope-1"});
        const auto ids=pianoRoll.diagnosticBatchTargets("scope-1");
        check("native_phrase_or_ds_one",ids==(type==TrackType::hachi?std::vector<juce::String>{"scope-1","scope-2"}:std::vector<juce::String>{"scope-1"}));
        pianoRoll.diagnosticShowBatchLyrics("scope-1");
        auto* dialog=dynamic_cast<juce::AlertWindow*>(juce::Component::getCurrentlyModalComponent());
        if(!dialog)return false;
        dialog->getTextEditor("lyrics")->setText("wrong-document");project.resetDocument(data);dialog->exitModalState(1);pump();
        check("same_ids_new_project_aborts_batch",project.snapshot().tracks[0].clips[0].notes[1].label=="a"&&!project.canUndo());
    }
    std::cout<<"checks="<<checks<<" passed="<<ok<<std::endl;
    return ok;
}
}
