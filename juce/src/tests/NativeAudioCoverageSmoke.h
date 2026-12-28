#pragma once
#include "../PianoRollComponent.h"
#include "../NativeAudioOverlap.h"
#include "../AudioEngine.h"
#include <iostream>

namespace hachi
{
// Exercise the real roll and command stack. The optional input is only loaded
// in memory; fixtures and diagnostic output always live under output.
inline bool runNativeAudioCoverageSmoke(const juce::File& output,const juce::File& input)
{
    const auto root=output.getChildFile("coverage-"+juce::Uuid().toString());
    if(root.createDirectory().failed())return false;
    juce::String log;
    int failed=0;
    const auto check=[&](const juce::String& name,bool ok){
        if(!ok)++failed;
        log<<name<<(ok?"=PASS":"=FAIL")<<"\n";
    };
    const auto finish=[&]{
        std::cout<<log<<std::flush;
        return root.getChildFile("verification.txt").replaceWithText(log)&&failed==0;
    };
    const auto event=[](juce::Component& roll,juce::Point<float> at,juce::Point<float> down){
        auto mods=juce::ModifierKeys::leftButtonModifier|(at!=down?juce::ModifierKeys::altModifier:0);
        return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(),at,
            juce::ModifierKeys(mods),0,0,0,0,0,&roll,&roll,juce::Time::getCurrentTime(),down,
            juce::Time::getCurrentTime(),1,at!=down);
    };
    I18n strings;
    ProjectModel model;
    const bool sample=input!=juce::File{};
    if(sample)
    {
        juce::String error;
        if(!model.load(input,error)){check("load_copy",false);return finish();}
    }
    else
    {
        const auto audio=root.getChildFile("source.wav");
        {
            juce::AudioBuffer<float> pcm(1,96000);
            for(int i=0;i<96000;++i)pcm.setSample(0,i,.35f*float(std::sin(juce::MathConstants<double>::twoPi*220*i/48000.)));
            juce::WavAudioFormat format;auto stream=audio.createOutputStream();
            std::unique_ptr<juce::AudioFormatWriter> writer(stream?format.createWriterFor(stream.release(),48000,1,16,{},0):nullptr);
            if(!writer||!writer->writeFromAudioSampleBuffer(pcm,0,pcm.getNumSamples()))return false;
        }
        ProjectData data;
        TrackData t;t.id="track";t.compose=true;t.accompaniment=false;t.pitchAlgorithm=PitchAlgorithm::speech;
        t.allowNativeAudioOverlap=false;
        ClipData c;c.id="clip";c.sourceFile=audio;
        c.startSeconds=.875;c.audioStartSeconds=.125;c.audioDurationSeconds=c.sourceDurationSeconds=2.;
        c.durationSeconds=2.125;
        NoteData n;n.id="one";n.startSeconds=.375;n.durationSeconds=.5;n.midiNote=n.sourceMidiCenter=60;
        n.sourcePitchMeasured=true;n.consonantSeconds=0.;n.contour={{0.,0,0,true},{.5,0,0,true}};
        c.notes.push_back(n);
        n.id="two";n.startSeconds=1.375;n.midiNote=n.sourceMidiCenter=62;c.notes.push_back(n);
        auto previous=c;previous.id="previous";previous.startSeconds=0.;
        previous.audioStartSeconds=0.;previous.audioDurationSeconds=-1.;previous.durationSeconds=previous.sourceDurationSeconds=.5;
        previous.notes.resize(1);previous.notes.front().id="before";
        previous.notes.front().startSeconds=0.;
        t.clips={previous,c};data.tracks={t};model.replace(data);
        const auto legacy=root.getChildFile("legacy.hjpx");
        juce::String error;
        if (!model.save(legacy,error)||!model.load(legacy,error)){check("load_legacy",false);return finish();}
        const auto clean=model.snapshot();
        const auto cropped=nativeAudioWindows(clean.tracks.front());
        check("leading_interior_trailing_cut",cropped.size()==3&&std::abs(cropped[1].start-1.25)<1.e-7
            &&std::abs(cropped[1].end-1.75)<1.e-7&&std::abs(cropped[2].start-2.25)<1.e-7
            &&std::abs(cropped[2].end-2.75)<1.e-7&&std::abs(clean.tracks[0].clips[2].sourceOffsetSeconds-1.25)<1.e-7);
        const auto next=root.getChildFile("reopen.hjpx");
        ProjectModel reopened;
        check("roundtrip_stable",model.save(next,error)&&reopened.load(next,error)
            &&reopened.contentFingerprint()==model.contentFingerprint());

        auto& take=data.tracks[0].clips[1];
        const auto notes=take.notes;
        take.notes.clear();
        ProjectModel imported;imported.resetDocument(data);
        check("pending_recording_kept",std::abs(nativeAudioWindows(imported.snapshot().tracks[0])[1].end-3.)<1.e-7);
        check("analysis_occupancy",imported.setClipNotesIfEmpty(take.id,notes)
            &&nativeAudioWindows(imported.snapshot().tracks[0]).size()==3);
        take.notes=notes;
        auto middle=notes.front();middle.startSeconds=.875;middle.id="middle";
        take.notes.insert(take.notes.begin()+1,middle);
        take.sourceTimeMap={{.125,0},{.875,.6},{1.375,1.4},{2.125,2.}};
        TrackData music;music.id="backing";music.compose=false;music.accompaniment=true;
        auto backing=previous;backing.id="music";backing.notes.clear();music.clips={backing};
        data.tracks.push_back(music);
        ProjectModel cut;cut.resetDocument(data);
        const auto old=cut.contentFingerprint();
        cut.removeNotes({"middle"});
        auto after=cut.snapshot();
        const auto& kept=after.tracks.front().clips;
        check("regular_note_removes_source",kept.size()==3&&kept[1].notes.size()==1&&kept[2].notes.size()==1
            &&std::abs(kept[1].sourceOffsetSeconds+kept[1].sourceDurationSeconds-.6)<1.e-7
            &&std::abs(kept[2].sourceOffsetSeconds-1.4)<1.e-7&&std::abs(kept[2].startSeconds-2.25)<1.e-7);
        check("backing_unchanged",after.tracks[1].clips.size()==1&&after.tracks[1].clips[0].id=="music"
             &&after.tracks[1].clips[0].audioLength()==backing.audioLength());
        const auto newState=cut.contentFingerprint();
        check("delete_undo_redo",old!=newState&&cut.undo()&&cut.contentFingerprint()==old
            &&cut.redo()&&cut.contentFingerprint()==newState);
        check("cannot_refill_cut",cut.markNativeUnpitchedRegions(c.id)==0);
        cut.resetDocument(data);
        cut.removeNotesRippling({"middle"});
        const auto ripple=cut.snapshot();
        const auto& shifted=ripple.tracks.front().clips;
        check("ripple_preserves_source",shifted.size()==3&&std::abs(shifted[2].sourceOffsetSeconds-1.4)<1.e-7
            &&std::abs(shifted[2].startSeconds-1.75)<1.e-7&&shifted[2].notes.front().id=="two"
            &&ripple.tracks[1].clips.front().id=="music");
        take.notes.front().durationSeconds=1.25;
        cut.resetDocument(data);cut.removeNotes({"middle"});
        const auto united=nativeAudioWindows(cut.snapshot().tracks.front());
        check("overlap_ownership",united.size()==2&&std::abs(united[1].start-1.25)<1.e-7&&std::abs(united[1].end-2.75)<1.e-7);

        // The two retained islands have signal; all three unowned spans must
        // export as silence even though the fixture WAV has a continuous tone.
        auto render=clean;
        // Export stops at the end of the project. Put another note outside
        // the test range so the entire trailing silence can be measured.
        auto sentinel=previous;
        sentinel.startSeconds=3.25;sentinel.id="end";sentinel.notes[0].id="end-note";
        render.tracks.front().clips.push_back(sentinel);
        render.tracks.front().pitchAlgorithm=PitchAlgorithm::mld5;
        AudioEngine engine;engine.prepareToPlay(256,48000);engine.syncProject(render);
        for(int i=0;i<1000&&engine.renderProgress();++i)juce::Thread::sleep(10);
        WavExportOptions options;options.sampleRate=48000;options.channels=1;options.bitDepth=32;
        const auto dest=root.getChildFile("cut.wav");
        const bool exported=engine.hasCurrentRenderedAudio()&&engine.exportWav(dest,error,t.id,1.,3.,options);
        juce::AudioFormatManager formats;formats.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader(exported?formats.createReaderFor(dest):nullptr);
        juce::AudioBuffer<float> pcm(1,96000);
        const bool read=reader&&reader->lengthInSamples==96000&&reader->read(&pcm,0,96000,0,true,false);
        check("empty_spans_silent",read&&pcm.getMagnitude(0,0,12000)<1.e-7f
            &&pcm.getMagnitude(0,36000,24000)<1.e-7f&&pcm.getMagnitude(0,84000,12000)<1.e-7f);
        check("survivors_audible",read&&pcm.getRMSLevel(0,13000,22000)>.01f&&pcm.getRMSLevel(0,61000,22000)>.01f);
    }
    const auto before=model.snapshot();
    const auto lane=std::find_if(before.tracks.begin(),before.tracks.end(),[](const auto& t){
        return trackIsSpeech(t)&&trackShowsAllNativeRegions(t)&&t.clips.size()>=2&&!t.allowNativeAudioOverlap;
    });
    if(lane==before.tracks.end()){check("speech_track",false);return finish();}
    const auto& clip=lane->clips[1];
    if(clip.notes.empty())return false;
    const auto windows=nativeAudioWindows(*lane);
    if(windows.size()<2)return false;
    const double left=windows[1].start,first=clip.startSeconds+clip.notes.front().startSeconds;
    const double gap=left-windows[0].end;
    log<<"window_start="<<juce::String(left,7)<<" first_note="<<juce::String(first,7)
       <<" lead_ms="<<juce::String((first-left)*1000.,4)<<" free_ms="<<juce::String(gap*1000.,4)<<"\n";
    check("prefix_removed",std::abs(first-left)<1.e-7&&gap>.02);
    const auto trackIndex=size_t(lane-before.tracks.begin());
    PianoRollComponent roll(model,strings);roll.setReadsVoicebankInBackground(false);
    roll.setBounds(0,0,1550,2300);roll.setPixelsPerSecond(300);roll.setRowHeight(22);
    roll.setFocusedTrack(lane->id);roll.setFocusedClip(clip.id);
    roll.setTool(PianoRollComponent::Tool::note);roll.setShowNativeWaveforms(true);
    roll.diagnosticRefresh();
    const auto position=[&](double time,float midi){
        return juce::Point<float>(roll.diagnosticEdgeX(time),roll.diagnosticYForMidi(midi));
    };
    const auto head=position(left-gap*.5,clip.notes.front().midiNote);
    const auto picture=juce::Rectangle<int>(0,juce::roundToInt(head.y)-50,1400,108);
    for(int i=0;i<1000;++i)
    {
        roll.diagnosticDeliverThumbnails();
        if(roll.diagnosticPendingNativeWaveforms(picture)==0)break;
        juce::Thread::sleep(10);
    }
    const auto capture=[&](const juce::String& name){
        const auto image=roll.createComponentSnapshot(picture,false);
        auto out=root.getChildFile(name+".png").createOutputStream();
        check(name+"_image",image.isValid()&&out&&juce::PNGImageFormat().writeImageToStream(image,*out));
        return image;
    };
    const auto original=model.contentFingerprint();
    const auto withInk=capture("before");
    const auto click=[&](juce::Point<float> p){
        roll.setSelectedNoteIds({});roll.mouseDown(event(roll,p,p));
        const auto ids=roll.selectedNoteIds();roll.mouseUp(event(roll,p,p));return ids.size();
    };
    if(!sample)
    {
        check("no_synthetic_notes",roll.diagnosticHitCount()==3);
        check("real_gap_empty",click(position(.8,60))==0);
        check("interior_recording",click(position(2.,60))==0);
        check("tail_recording",click(position(2.87,62))==0);
        check("after_recording_empty",click(position(3.03,62))==0);
        check("note_hit_precedes_recording",click(position(1.5,60))==1);
    }
    roll.setSelectedNoteIds({});roll.setShowNativeWaveforms(false);roll.setShowNativeRenderedWaveforms(false);roll.setShowWaveforms(false);
    roll.setSelectedNoteIds({});
    const auto withoutInk=capture("outline");
    int inkPixels=0;
    const auto x1=juce::roundToInt(roll.diagnosticEdgeX(left-gap))+2,x2=juce::roundToInt(roll.diagnosticEdgeX(first))-2;
    for(int x=std::max(0,x1);x<std::min(x2,picture.getWidth());++x)
        for(int y=43;y<58;++y)if(withInk.getPixelAt(x,y)!=withoutInk.getPixelAt(x,y))++inkPixels;
    log<<"head_ink_pixels="<<inkPixels<<"\n";
    check("no_prefix_waveform",inkPixels==0);
    check("no_hidden_hit",click(head)==0);
    check("selection_does_not_edit",model.contentFingerprint()==original);
    roll.setShowNativeWaveforms(true);roll.setSelectedNoteIds({});
    const auto gesture=[&](float dx){
        const auto body=position(first+.5*clip.notes.front().durationSeconds,clip.notes.front().midiNote);
        std::vector<juce::String> group;
        for(const auto& note:clip.notes)group.push_back(note.id);
        roll.setSelectedNoteIds(group);
        const auto end=body.translated(dx,0.f);
        roll.mouseDown(event(roll,body,body));
        check("select_notes",roll.selectedNoteIds().size()==clip.notes.size());
        roll.mouseDrag(event(roll,end,body));
        if(dx<0)capture("drag");
        roll.mouseUp(event(roll,end,body));roll.diagnosticRefresh();
        const auto data=model.snapshot();
        const auto& after=data.tracks[trackIndex];
        const auto moved=nativeAudioWindows(after);
        const double expected=dx<0?std::max(-gap,double(dx)/300.):double(dx)/300.;
        bool ok=moved.size()==windows.size()&&after.clips.size()==lane->clips.size();
        if(ok)
        {
            log<<"requested="<<juce::String(dx/300.,5)<<" actual="<<juce::String(moved[1].start-left,7)<<"\n";
            ok=std::abs(moved[0].end-windows[0].end)<1.e-6&&std::abs(moved[1].start-left-expected)<1.e-6
                &&std::abs(moved[1].end-windows[1].end-expected)<1.e-6;
            const auto& c=after.clips[1];
            ok=ok&&c.notes.size()==clip.notes.size()&&c.sourceOffsetSeconds==clip.sourceOffsetSeconds;
            for(size_t i=0;ok&&i<c.notes.size();++i)
                ok=c.notes[i].id==clip.notes[i].id&&c.notes[i].midiNote==clip.notes[i].midiNote
                    &&std::abs(c.notes[i].durationSeconds-clip.notes[i].durationSeconds)<1.e-6
                    &&std::abs(c.startSeconds+c.notes[i].startSeconds-clip.startSeconds-clip.notes[i].startSeconds-expected)<1.e-6;
        }
        check(dx<0?"stop_at_recording":"move_all",ok);
        if(model.contentFingerprint()!=original){check("undo",model.undo()&&model.contentFingerprint()==original);roll.diagnosticRefresh();}
    };
    gesture(-150);gesture(-360);gesture(60);
    if(!sample)
    {
        auto overlappable=before;
        overlappable.tracks.front().allowNativeAudioOverlap=true;
        ProjectModel overlap;overlap.replace(overlappable);
        check("overlap_opt_in",overlap.moveNativeNotes({"one"},-.95,0.f)
            &&std::abs(nativeAudioWindows(overlap.snapshot().tracks.front())[1].start-.3)<1.e-6);
        auto world=before;
        world.tracks.front().pitchAlgorithm=PitchAlgorithm::world;
        model.replace(world);roll.diagnosticRefresh();
        check("native_world_gap",click(head)==0);
    }
    return finish();
}
}
