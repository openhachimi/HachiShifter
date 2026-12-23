#pragma once
#include "../ProjectModel.h"
#include "../AudioEngine.h"
#include <iostream>

namespace hachi
{
// Functional checks only: no timing loops, renderer, external audio or device.
inline bool projectSharingSmoke(const juce::File& folder)
{
    if(folder.exists()||folder.createDirectory().failed())return false;
    bool ok=true;
    const auto check=[&](const char* key,bool pass){ok&=pass;std::cout<<key<<'='<<pass<<std::endl;};
    ProjectData initial;TrackData t;t.id="voice";t.name="Voice";t.trackType=TrackType::hachi;
    t.pitchAlgorithm=PitchAlgorithm::mld5;t.compose=true;
    ClipData c;c.id="clip";c.durationSeconds=c.sourceDurationSeconds=1;
    NoteData n;n.id="n0";n.durationSeconds=.25;n.midiNote=60;n.label="a";
    c.notes.push_back(n);n.id="n1";n.startSeconds=.5;c.notes.push_back(n);
    t.clips={c};initial.tracks={t};ProjectModel model;model.resetDocument(initial);
    const auto read=[&]{return model.readSnapshot();};
    const auto first=read();const auto revision=model.revisionNumber(),doc=model.documentIdentity();
    check("same_readers",first==read());
    auto draft=model.snapshot();draft.tracks.front().clips.front().notes.front().label="draft";
    check("independent_draft",first->tracks.front().clips.front().notes.front().label=="a"&&first==read());
    model.setTrackVolume(t.id,1.f);model.setTrackPan(t.id,0.f);model.setTrackMuted("missing",true);
    check("unchanged_no_history",!model.canUndo()&&model.revisionNumber()==revision&&read()==first);
    model.setTrackVolume(t.id,.25f);model.setTrackPan(t.id,-2.f);model.setTrackName(t.id," Renamed ");
    model.setTrackSolo(t.id,true);model.setTrackMuted(t.id,true);
    const auto mixed=read();const auto& controls=mixed->tracks.front();
    check("pinned_view_not_mutated",first->tracks[0].volume==1.f&&controls.volume==.25f&&controls.pan==-1.f
          &&controls.solo&&controls.muted&&controls.name=="Renamed"&&read()==mixed);
    const auto rev=model.revisionNumber();
    check("missing_note_atomic",!model.setNoteGains({{"n0",.5f},{"missing",.5f}},rev)&&read()==mixed);
    check("batch_gain",model.setNoteGains({{"n0",.25f},{"n1",.75f}},rev)&&!model.setNoteGains({{"n0",.7f}},rev));
    const auto edited=read();const auto point=model.savePoint();
    model.setTrackEditorView(t.id,{200,1,3,77},doc);const auto view=read();
    model.setTrackEditorView(t.id,{200,1,3,77},doc);
    check("view_metadata_no_stale_read",view!=edited&&view==read()&&edited->trackEditorViews.empty()
          &&view->trackEditorViews.at(t.id).leftSeconds==3&&point==model.savePoint()&&model.revisionNumber()==rev+1);
    check("baseline_republishes",model.captureScoreBaseline(t.id)==2&&read()!=view&&read()->tracks[0].clips[0].notes[0].scoreBaseline.valid);
    const auto stamp=read();
    check("baseline_noop",model.captureScoreBaseline(t.id)==0&&read()==stamp);
    check("grid_republishes",model.setPitchGrid(PitchGrid::makeUnsnapped())&&read()!=stamp&&read()->pitchGrid.isUnsnapped()
          &&model.revisionNumber()==rev+1&&model.savePoint()==point);
    check("undo_batch",model.undo()&&read()->tracks.front().clips.front().notes.front().gain==1.f&&read()->lastActiveTrackId==t.id);
    const auto undone=read();
    check("redo_batch",model.redo()&&read()!=undone&&read()->tracks.front().clips.front().notes.back().gain==.75f);
    const auto previous=read();model.setAssetManagerVisible(!previous->assetManagerVisible);
    check("panel_republishes",read()!=previous&&read()->assetManagerVisible!=previous->assetManagerVisible);
    const auto panel=read();
    check("browser_republishes",model.setMaterialBrowserState("{}",panel->materialBrowserSessionId)&&read()!=panel&&read()->materialBrowserState=="{}");
    const auto file=folder.getChildFile("mix.hjpx");juce::String error;const auto saved=read();
    if(!model.save(file,error)||!model.load(file,error))return false;
    const auto reopened=read();model.setTrackEditorView(t.id,{320,1,4,67},doc);
    check("reload_and_old_callback",reopened!=saved&&reopened==read()&&model.documentIdentity()!=doc&&reopened->tracks[0].volume==.25f);
    auto& pending=initial.tracks[0].clips[0];pending.notes.clear();pending.nativeSourcePitchPending=true;
    pending.sourceFile=folder.getChildFile("derived.wav");model.resetDocument(initial);
    const auto empty=read();const auto sourceRev=model.revisionNumber();
    n.startSeconds=0;n.sourceMidiCenter=60;n.sourcePitchMeasured=true;n.contour={{0,0,0,true},{.2,15,0,true}};
    check("trim_republishes",model.setNativeTrimSourceAnalysis(pending.sourceFile,{n},{},model.documentIdentity())
          &&read()!=empty&&read()->tracks[0].clips[0].nativeSourcePitchComplete&&model.revisionNumber()==sourceRev);
    const auto trim=read();
    check("segmentation_republishes",model.setClipNotesIfEmpty(c.id,{n})&&read()!=trim&&trim->tracks[0].clips[0].notes.empty()
          &&!read()->tracks[0].clips[0].notes.empty()&&!model.canUndo());
    // A raw backing track only. No resampler, inference, or physical device.
    const auto source=folder.getChildFile("backing.wav");
    juce::AudioBuffer<float> pcm(2,44100);
    for(int i=0;i<44100;++i){pcm.setSample(0,i,.12f+.01f*(i%5));pcm.setSample(1,i,.08f+.01f*(i%7));}
    juce::WavAudioFormat wav;auto stream=source.createOutputStream();if(!stream)return false;
    std::unique_ptr<juce::AudioFormatWriter> writer(wav.createWriterFor(stream.get(),44100,2,16,{},0));
    if(!writer)return false;stream.release();if(!writer->writeFromAudioSampleBuffer(pcm,0,44100))return false;writer.reset();
    ProjectData mix;TrackData row;row.id="backing";row.accompaniment=true;row.compose=false;
    ClipData backing;backing.id="raw";backing.sourceFile=source;backing.durationSeconds=backing.sourceDurationSeconds=1;
    row.clips={backing};mix.tracks={row};
    AudioEngine live(false),control(false);constexpr int frames=512;constexpr double end=.5+(3*frames+125)/44100.;
    for(auto* e:{&live,&control}){
        e->prepareToPlay(frames,44100);e->syncProject(mix);
        e->setUtauRenderNoteSelection({"previous"});e->setUtauRenderNoteSelection({"current"});
        e->diffSingerPlaybackHistory["singer"].contextKey="previous-take";
        e->setPosition(.5);e->setPlayUntil(end);e->masterLimiterGain.store(.4f);e->play();
    }
    juce::AudioBuffer<float> actual(2,frames),expected(2,frames);
    const auto block=[&]{
        live.getNextAudioBlock({&actual,0,frames});control.getNextAudioBlock({&expected,0,frames});
        for(int ch=0;ch<2;++ch)if(!std::equal(actual.getReadPointer(ch),actual.getReadPointer(ch)+frames,expected.getReadPointer(ch)))return false;
        return actual.getMagnitude(0,frames)>.001f&&live.position()==control.position()&&live.isPlaying()==control.isPlaying();
    };
    const auto intact=[&]{return live.isPlaying()&&live.position()==control.position()&&live.playUntilSeconds.load()==end
        &&live.playbackSampleRate()==44100&&live.masterLimiterGain.load()==control.masterLimiterGain.load()
        &&live.trackPeak(row.id)>0&&live.trackPeak(row.id)==control.trackPeak(row.id)
        &&live.diagnosticRenderPriorityPosition()==control.diagnosticRenderPriorityPosition()
        &&live.utauRenderedNoteHistory==control.utauRenderedNoteHistory&&live.utauRenderNoteSelection==control.utauRenderNoteSelection
        &&live.utauRenderRequestGeneration==control.utauRenderRequestGeneration&&live.diffSingerPlaybackHistory.at("singer").contextKey=="previous-take";};
    check("transport_primed",block()&&intact());
    const auto stem=[&](AudioEngine& e,const juce::File& path,ExportWait wait={}){return e.exportWav(path,error,row.id,.25,.75,{32000,1,24},wait);};
    const auto current=folder.getChildFile("during.wav");
    check("live_export_preserves_transport",stem(live,current)&&error.isEmpty()&&intact());
    check("failed_export_preserves_transport",!stem(live,current.getChildFile("blocked.wav"))&&error.isNotEmpty()&&intact());
    const auto previousHash=juce::SHA256(current).toHexString();int calls=0;ExportWait cancel;
    cancel.cancelDuringWrite=true;cancel.cancelled=[&]{return ++calls>=6;};
    check("cancel_preserves_previous_file",!stem(live,current,cancel)&&error.containsIgnoreCase("cancel")&&intact()&&juce::SHA256(current).toHexString()==previousHash);
    auto offline=live.createExportSession();
    check("session_clean",offline&&!offline->isPlaying()&&offline->position()==0&&offline->devices().getCurrentAudioDevice()==nullptr
        &&offline->playUntilSeconds.load()==0&&offline->masterLimiterGain.load()==1.f&&offline->utauRenderNoteSelection.empty()&&offline->diffSingerPlaybackHistory.empty());
    offline->syncProject(mix,true);check("offline_prepare_preserves_transport",intact());
    check("selection_sample_exact",block()&&live.isPlaying()&&block()&&live.isPlaying()&&block()&&!live.isPlaying()
        &&std::abs(live.position()-end)<1.e-9&&actual.getMagnitude(125,frames-125)==0.f);
    mix.tracks[0].volume=0.f;live.syncProject(mix);
    const auto frozen=folder.getChildFile("frozen.wav"),silent=folder.getChildFile("silent.wav");
    const auto readStem=[&](const juce::File& path,juce::AudioBuffer<float>& samples){
        auto in=path.createInputStream();if(!in)return false;
        std::unique_ptr<juce::AudioFormatReader> r(wav.createReaderFor(in.release(),true));
        return r&&r->sampleRate==32000&&r->numChannels==1&&r->bitsPerSample==24&&r->lengthInSamples==16000&&r->read(&samples,0,16000,0,true,false);
    };
    juce::AudioBuffer<float> a(1,16000),b(1,16000);
    check("offline_frozen_after_live_change",stem(*offline,frozen)&&readStem(current,a)&&a.getMagnitude(0,16000)>.001f&&readStem(frozen,b)
        &&std::equal(a.getReadPointer(0),a.getReadPointer(0)+16000,b.getReadPointer(0)));
    check("live_uses_changed_mix",stem(live,silent)&&readStem(silent,b)&&b.getMagnitude(0,16000)==0.f);
    return ok;
}
}
