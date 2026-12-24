#pragma once
namespace hachi {
inline bool MainComponent::diagnosticSelectionTransport()
{
    stopTimer();audio.stop();pianoRoll.setReadsVoicebankInBackground(false);
    const juce::ScopedValueSetter<decltype(pianoRoll.onNoteSelected)> quiet(pianoRoll.onNoteSelected,{});
    bool ok=true;const auto check=[&](const char* name,bool pass){ok&=pass;std::cout<<name<<'='<<pass<<std::endl;};
    ProjectData data;TrackData track;track.id="track";track.trackType=TrackType::utau;track.pitchAlgorithm=PitchAlgorithm::utau;track.compose=false;
    ClipData clip;clip.id="clip";clip.durationSeconds=clip.sourceDurationSeconds=4;
    for(int i=0;i<3;++i){NoteData note;note.id=juce::String(i);note.label="";note.startSeconds=.5+.5*i;note.durationSeconds=.25;clip.notes.push_back(note);}
    track.clips={clip};data.tracks={track};project.resetDocument(data);project.dispatchPendingMessages();
    pianoRoll.setFocusedTrack(track.id);pianoRoll.diagnosticRefresh();pianoRoll.setSelectedNoteIds({"2","0"});
    const auto original=project.savePoint();audio.setPosition(2.5);armSelectionPlayback();
    check("backward_selection_restarts",std::abs(audio.position()-.5)<.0001&&playbackRun&&playbackRun->getEnd()==1.75);
    armSelectionPlayback(.625);check("explicit_seek_preserved",std::abs(audio.position()-.625)<.0001);
    auto waves=std::make_shared<std::vector<UtauNoteWaveform>>();
    for(int i:{0,2}){UtauNoteWaveform w;const auto& n=clip.notes[size_t(i)];w.noteId=n.id;w.startSeconds=n.startSeconds;
        w.leadInSeconds=.125;w.durationSeconds=.5;w.audioHash=AudioEngine::utauNoteAudioHash(n);waves->push_back(w);}
    pianoRoll.setUtauNoteWaveforms(waves);bool isUtau=false;
    const auto span=pianoRoll.selectedNotesTimeSpan(&isUtau);
    check("cached_attack_and_tail",isUtau&&span&&span->getStart()==.375&&span->getEnd()==1.875);
    auto stale=std::make_shared<std::vector<UtauNoteWaveform>>(*waves);for(auto& w:*stale){++w.audioHash;w.durationSeconds=10;}
    pianoRoll.setUtauNoteWaveforms(stale);const auto nominal=pianoRoll.selectedNotesTimeSpan();
    check("stale_pcm_bounds_rejected",nominal&&nominal->getStart()==.5&&nominal->getEnd()==1.75);
    const auto queue=[&]{playWhenRenderReady=true;pendingAuditionStart=.7;pendingPlaybackScope=playbackRequestScope();};
    queue();pianoRoll.setSelectedNoteIds({"0","2"});cancelSupersededPlayback();
    check("same_ids_reverse_order_kept",playWhenRenderReady&&pendingAuditionStart==.7);
    togglePlayback();
    check("second_press_cancels_wait",!playWhenRenderReady&&!pendingAuditionStart&&!audio.isPlaying()&&!playbackRun);
    const auto rejected=[&]{cancelSupersededPlayback();return !playWhenRenderReady&&!pendingAuditionStart&&!audio.isPlaying()&&!playbackRun;};
    queue();pianoRoll.setSelectedNoteIds({"1"});check("different_notes_cancel_wait",rejected());
    queue();pianoRoll.clearNoteSelection();check("clear_cancels_wait",rejected());
    const auto oldTrack=selectedTrackId,oldClip=selectedClipId;
    queue();selectedTrackId="other-track";check("track_change_cancels_wait",rejected());selectedTrackId=oldTrack;
    queue();selectedClipId="other-clip";check("clip_change_cancels_wait",rejected());selectedClipId=oldClip;
    pianoRoll.clearNoteSelection();audio.setPosition(2.5);armSelectionPlayback();
    check("empty_selection_preserves_cursor",audio.position()==2.5&&!playbackRun&&project.savePoint()==original);
    queue();project.setTrackMuted(track.id,true);project.setTrackPan(track.id,.5f);cancelSupersededPlayback();
    check("pending_play_survives_mix_batch",playWhenRenderReady&&pendingAuditionStart==.7&&pendingPlaybackScope==playbackRequestScope());
    const bool undone=project.undo();cancelSupersededPlayback();
    check("pending_play_survives_mix_undo",undone&&playWhenRenderReady&&pendingAuditionStart==.7);
    project.setNoteLabel("0","music-change");project.setTrackVolume(track.id,.35f);
    check("mix_does_not_mask_musical_edit",rejected());
    queue();project.setNoteLabel("0","edited");check("revision_cancels_wait",rejected());
    queue();project.resetDocument(data);check("new_document_same_ids_cancels_wait",rejected());
    for(auto type:{TrackType::hachi,TrackType::diffSinger}){
        data.tracks.front().trackType=type;data.tracks.front().pitchAlgorithm=type==TrackType::hachi?PitchAlgorithm::mld5:PitchAlgorithm::utau;
        project.resetDocument(data);project.dispatchPendingMessages();pianoRoll.diagnosticRefresh();pianoRoll.setSelectedNoteIds({"0"});
        audio.setPosition(2.5);armSelectionPlayback();check("non_utau_keeps_cursor",audio.position()==2.5&&!playbackRun);
    }
    return ok;
}
}
