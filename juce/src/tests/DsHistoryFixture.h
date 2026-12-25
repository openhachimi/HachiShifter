#pragma once
namespace hachi {
inline bool runDsHistoryFixture(){
    bool ok=true;const auto check=[&](const char* key,bool pass){ok&=pass;std::cout<<key<<'='<<pass<<std::endl;};
    using State=AudioEngine::RenderedClip;
    const auto make=[](const char* id,double offset,float value){
        auto s=std::make_shared<State>();s->sampleRate=1000;s->timelineOffsetSeconds=offset;
        s->buffer.setSize(1,100);std::fill_n(s->buffer.getWritePointer(0),100,value);
        s->lastAudibleSample=99;s->scheduled=true;s->finished=true;s->ready=true;
        UtauNoteWaveform w;w.noteId=id;w.startSeconds=2+offset;w.durationSeconds=.1;w.maxima={value};
        w.diffSingerParameters={{"DS:AUTO:ENE",{{0,-20}}}};s->utauWaveforms={w};return s;
    };
    AudioEngine engine(false);auto& history=engine.diffSingerPlaybackHistory["clip"];
    const auto a=make("a",-.05,.25f),b=make("b",.15,.5f),pending=make("pending",.45,.1f),failed=make("failed",.65,.1f);
    pending->ready=false;pending->finished=false;failed->ready=false;
    history.renders={a,failed,pending,b};auto mix=AudioEngine::diffSingerHistoryAudio(history,2.);
    check("only_ready_scopes",mix&&history.renders.size()==2&&history.renders.back()==pending&&mix->utauWaveforms.size()==2);
    if(!mix||mix->buffer.getNumSamples()<300)return false;
    check("negative_lead_and_gap",mix->timelineOffsetSeconds==-.05&&mix->buffer.getSample(0,0)==.25f&&mix->buffer.getSample(0,120)==0&&mix->buffer.getSample(0,299)==.5f);
    history.renders.push_back(make("a",-.05,.75f));mix=AudioEngine::diffSingerHistoryAudio(history,2.);
    check("revisit_replaces_not_sums",mix&&mix->buffer.getSample(0,12)==.75f&&mix->buffer.getSample(0,210)==.5f&&mix->utauWaveforms.size()==2);
    check("repeat_space_reuses_pcm",AudioEngine::diffSingerHistoryAudio(history,2.)==mix);
    auto clip=std::make_unique<AudioEngine::LoadedClip>();clip->clip.id="clip";clip->diffSinger=true;clip->rendered=failed;
    engine.loadedClips.push_back(std::move(clip));engine.refreshUtauWaveformSnapshot();
    const auto waves=engine.utauNoteWaveforms();check("failed_selection_keeps_display",waves&&waves->size()==2&&!waves->front().diffSingerParameters.empty());
    engine.loadedClips.front()->rendered=make("b",.15,.125f);engine.refreshUtauWaveformSnapshot();
    const auto refreshed=engine.utauNoteWaveforms();check("latest_display_is_unique",refreshed&&refreshed->size()==2&&std::any_of(refreshed->begin(),refreshed->end(),[](const auto& w){return w.noteId=="b"&&w.maxima.front()==.125f;}));
    check("history_mode",engine.selectAllRenderedUtauNotes()&&engine.renderedHistoryPlayback);
    engine.expectWaveformDocument(42);engine.refreshUtauWaveformSnapshot();
    check("old_graph_cannot_republish_parameters",!engine.utauNoteWaveforms());
    engine.publishedDocument=42;engine.refreshUtauWaveformSnapshot();
    check("new_graph_can_publish_parameters",engine.utauNoteWaveforms()&&engine.utauNoteWaveforms()->size()==2);
    engine.expectWaveformDocument(0);
    engine.setUtauRenderNoteSelection({"a"});check("marquee_exits_history",!engine.renderedHistoryPlayback&&engine.utauRenderNoteSelection.size()==1);
    engine.setUtauRenderNoteSelection({});engine.syncProject(ProjectData{});engine.refreshUtauWaveforms();
    check("empty_project_flushes_history",engine.diffSingerPlaybackHistory.empty()&&!engine.selectAllRenderedUtauNotes()&&engine.utauNoteWaveforms()->empty());
    ProjectData score;TrackData t;t.id="track";t.trackType=TrackType::diffSinger;t.pitchAlgorithm=PitchAlgorithm::utau;t.compose=true;
    ClipData c;c.id="clip";c.startSeconds=2;c.durationSeconds=1.;NoteData n;n.id="a";n.label="la";n.durationSeconds=.2;c.notes={n};t.clips={c};score.tracks={t};
    engine.diffSingerPlaybackHistory["clip"]={"outdated",{a}};
    engine.selectAllRenderedUtauNotes();engine.syncProject(score);engine.refreshUtauWaveforms();
    check("score_change_no_old_pcm_or_inference",engine.diffSingerPlaybackHistory.empty()&&engine.utauNoteWaveforms()->empty()&&!engine.renderProgress()&&!engine.hasCurrentRenderedAudio());
    engine.diffSingerPlaybackHistory["clip"]={"other-document",{b}};engine.publishedDocument=999;
    engine.utauRenderedNoteHistory.insert("a");engine.selectAllRenderedUtauNotes();engine.syncProject(score);engine.refreshUtauWaveforms();
    check("same_ids_new_document_isolated",engine.utauRenderNoteSelection.empty()&&engine.diffSingerPlaybackHistory.empty()&&engine.utauNoteWaveforms()->empty());
    auto utau=t;utau.trackType=TrackType::utau;utau.id="utau";auto& region=utau.clips.front();region.id="blank-clip";region.notes.clear();
    n.label="  ";n.id="blank";region.notes.push_back(n);n.id="unpitched";n.nativeUnpitched=true;region.notes.push_back(n);
    n.id="voiced";n.nativeUnpitched=false;n.label="la";region.notes.push_back(n);
    score.tracks[0].clips[0].notes[0].label="";score.tracks.push_back(utau);
    check("first_play_only_blank_utau",engine.selectAllRenderedUtauNotes(&score)&&engine.utauRenderNoteSelection==std::unordered_set<std::string>{"blank"});
    engine.setUtauRenderNoteSelection({"voiced"});check("explicit_marquee_no_extra_piano",engine.utauRenderNoteSelection==std::unordered_set<std::string>{"voiced"});
    check("history_plus_blank_not_ds",engine.selectAllRenderedUtauNotes(&score)&&engine.utauRenderNoteSelection==std::unordered_set<std::string>{"voiced","blank"});
    const auto key=AudioEngine::diagnosticUtauRenderKey(score,"blank-clip");score.tracks[1].utauPianoPreview=false;
    check("piano_toggle_invalidates_cache",key!=AudioEngine::diagnosticUtauRenderKey(score,"blank-clip"));
    check("disabled_piano_excludes_blanks",engine.selectAllRenderedUtauNotes(&score)&&engine.utauRenderNoteSelection==std::unordered_set<std::string>{"voiced"});
    score.tracks[1].utauPianoPreview=true;score.tracks[1].clips[0].muted=true;
    check("muted_clip_no_piano",engine.selectAllRenderedUtauNotes(&score)&&!engine.utauRenderNoteSelection.contains("blank"));
    auto preview=std::make_unique<AudioEngine::LoadedClip>();preview->rendered=make("blank",0,.1f);
    preview->rendered->hasEmptyLyricPreview=true;engine.loadedClips.push_back(std::move(preview));
    const auto forbidden=juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("preview-must-not-export",".wav");
    juce::String issue;
    check("export_rejects_preview_before_writing",!engine.exportWav(forbidden,issue)&&issue.contains("Empty-lyric")&&!forbidden.exists());
    return ok;
}
}
