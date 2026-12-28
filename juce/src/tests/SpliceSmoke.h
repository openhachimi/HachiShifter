#pragma once
#include "../NativeTrimSource.h"
#include "../backend/AnalysisService.h"
#include "../SpliceEditor.h"
#include "../ImportedScoreReference.h"
namespace hachi
{
inline bool runSpliceSmoke(const juce::File& dir)
{
    if(dir.createDirectory().failed())return false;
    bool ok=true;juce::String err;
    auto check=[&](const char* name,bool pass){std::cout<<name<<"="<<pass<<" "<<err<<std::endl;ok&=pass;err.clear();};
    ProjectData seed;TrackData t;t.id="lead";t.trackType=TrackType::hachi;t.name="Vocal";t.pitchAlgorithm=PitchAlgorithm::mld5;seed.tracks.push_back(t);
    ProjectModel m;m.resetDocument(seed);AudioEngine engine(false);engine.prepareToPlay(256,48000);I18n strings;
    strings.setLanguage(I18n::Language::zhCN);SpliceEditor editor(m,engine,strings);editor.setSize(1420,710);editor.setVisible(true);editor.showTrack("lead",0);
    check("default_score_snap",editor.snap.getSelectedId()==SpliceReference::automatic);
    editor.snap.setSelectedId(SpliceReference::tenMs,juce::dontSendNotification);
    const auto wav=dir.getChildFile("wa.wav");juce::WavAudioFormat f;auto stream=wav.createOutputStream();if(!stream)return false;
    std::unique_ptr<juce::AudioFormatWriter> writer(f.createWriterFor(stream.release(),48000,1,24,{},0));if(!writer)return false;
    juce::AudioBuffer<float> pcm(1,24000);for(int i=0;i<24000;++i)pcm.setSample(0,i,.3f*std::sin(float(i)*.036f)*std::sin(float(i)*.000131f));
    if(!writer->writeFromAudioSampleBuffer(pcm,0,24000))return false;writer.reset();
    check("default_three",m.snapshot().tracks[0].spliceLanes==defaultSpliceLanes);
    ProjectModel custom;custom.resetDocument(seed);const auto customFile=dir.getChildFile("custom.hjpx");
    check("manual_one_survives_reload",custom.setSpliceLanes(t.id,{SpliceKind::normal},err)&&custom.save(customFile,err)&&custom.load(customFile,err)&&custom.snapshot().tracks.front().spliceLanes.size()==1);
    const std::vector<SpliceKind> lanes{SpliceKind::normal,SpliceKind::transition,SpliceKind::raw};
    check("three_types",m.setSpliceLanes("lead",lanes,err));auto four=lanes;four.push_back(SpliceKind::normal);
    check("no_fourth",!m.setSpliceLanes("lead",four,err));m.dispatchPendingMessages();
    auto drop=[&](int x,int y){editor.filesDropped({wav.getFullPathName()},x,y);m.dispatchPendingMessages();};
    drop(203,545);auto raw=m.snapshot();check("drop_raw",raw.tracks[0].clips.size()==1&&isRawSpliceClip(raw.tracks[0],raw.tracks[0].clips.front()));if(!ok)return false;
    const auto id=raw.tracks[0].clips.front().id;
    check("gain",m.editSpliceClip("lead",id,2,.2,.5,.5,0,0,m.revisionNumber(),err));m.dispatchPendingMessages();
    engine.syncProject(m.snapshot());WavExportOptions options;options.sampleRate=48000;options.channels=2;options.bitDepth=32;
    const auto file=dir.getChildFile("dry.wav");check("raw_export",engine.exportWav(file,err,t.id,0,.7,options));
    juce::AudioFormatManager fm;fm.registerBasicFormats();std::unique_ptr<juce::AudioFormatReader> r(fm.createReaderFor(file));
    juce::AudioBuffer<float> output(2,33600);output.clear();if(r)r->read(&output,0,33600,0,true,true);
    check("raw_audible_gain_and_offset",r&&output.getMagnitude(0,9000)<.00001f&&output.getMagnitude(10500,20000)>.06f&&output.getMagnitude(10500,20000)<.16f);
    const auto rawOnly=m.snapshot();
    drop(203,180);check("overlap_two",m.snapshot().tracks[0].clips.size()==2);const auto rev=m.revisionNumber();drop(203,350);
    check("third_rejected_atomically",m.revisionNumber()==rev&&m.snapshot().tracks[0].clips.size()==2);
    drop(450,350);check("third_lane_free_time",m.snapshot().tracks[0].clips.size()==3);
    const auto projectFile=dir.getChildFile("splice.hjpx");ProjectModel cold;
    check("save_reload",m.save(projectFile,err)&&cold.load(projectFile,err)&&cold.snapshot().tracks[0].spliceLanes==lanes&&cold.snapshot().tracks[0].clips.size()==3);
    check("split",m.splitSpliceClip("lead",id,.45,err)&&m.snapshot().tracks[0].clips.size()==4);
    check("undo_split",m.undo()&&m.snapshot().tracks[0].clips.size()==3);
    check("remove",m.removeSpliceClip("lead",id,err)&&m.snapshot().tracks[0].clips.size()==2);
    check("undo_remove",m.undo()&&m.snapshot().tracks[0].clips.size()==3);
    m.dispatchPendingMessages();editor.refresh();
    const auto deadline=juce::Time::getMillisecondCounterHiRes()+3000.;while(!editor.diagnosticWaveReady()&&juce::Time::getMillisecondCounterHiRes()<deadline)juce::Thread::sleep(10);
    check("waveforms_decoded",editor.diagnosticWaveReady());
    const auto& live=m.snapshot();auto dragged=live.tracks[0].clips.back();
    check("stretch",m.editSpliceClip(t.id,dragged.id,1,1.2,.63,.7,.035,.055,m.revisionNumber(),err));m.dispatchPendingMessages();
    check("raw_no_stretch",!m.editSpliceClip(t.id,id,2,.2,.8,.4,0,0,m.revisionNumber(),err));
    auto image=editor.createComponentSnapshot(editor.getLocalBounds());
    if(auto out=dir.getChildFile("splice.png").createOutputStream())juce::PNGImageFormat().writeImageToStream(image,*out);
    const auto mouse=[&](float x,float y,float from,float top){return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(),{x,y},juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier),0,0,0,0,0,&editor,&editor,juce::Time::getCurrentTime(),{from,top},juce::Time::getCurrentTime(),1,x!=from||y!=top);};
    editor.mouseDown(mouse(590,330,590,330));editor.mouseDrag(mouse(651,170,590,330));editor.mouseUp(mouse(651,170,590,330));m.dispatchPendingMessages();
    const auto after=m.snapshot();check("drag_across_lanes",after.tracks.front().clips.back().spliceLane==0&&std::abs(after.tracks.front().clips.back().startSeconds-1.4)<.00001);
    check("undo_drag",m.undo()&&m.snapshot().tracks.front().clips.back().spliceLane==1);
    MainComponent main;main.setSize(1500,970);main.diagnosticProject().resetDocument(m.snapshot());main.diagnosticProject().dispatchPendingMessages();main.resized();
    auto* open=dynamic_cast<juce::TextButton*>(main.findChildWithID("view.splice"));auto* close=dynamic_cast<juce::TextButton*>(main.findChildWithID("view.tuning"));
    auto icon=[&](const char* name){return dynamic_cast<juce::Button*>(main.findChildWithID(juce::String("icon.")+name));};
    const auto toolBounds=main.toolBanks[5].getBounds();
    check("modes_at_left",open&&close&&close->getRight()<=open->getX()&&open->getRight()<=icon("wrench")->getX()&&icon("wrench")->getRight()<=main.toolBanks[0].getX()&&open->getY()==toolBounds.getY());
    if(open)open->onClick();auto* view=dynamic_cast<SpliceEditor*>(main.findChildWithID("editor.splice"));
    check("clean_tuning_default",main.pianoRoll.usesCleanNotes()&&!main.pianoRoll.showsOriginalPitchLine());
    check("follow_initially_off",!main.followButton.getToggleState()&&!main.viewOptions.followPlayback);
    check("open_main_editor",view&&view->isVisible()&&view->getHeight()>160);
    check("one_shared_tool_row",view&&toolBounds==main.toolBanks[5].getBounds()&&toolBounds.getBottom()<=view->getY()&&main.toolBanks[5].isEnabled()&&main.toolBanks[5].enabledAt(1)&&!main.toolBanks[0].enabledAt(1)&&!main.toolBanks[4].isEnabled()&&icon("wrench")->isEnabled()&&open->getToggleState());
    main.toolBanks[5].invoke(0);check("icon_selects_split",view&&view->splitting()&&icon("separation")->getToggleState());
    if(view)view->keyPressed(juce::KeyPress(juce::KeyPress::F6Key));check("f6_updates_shared_icon",icon("separationType")->getToggleState());
    main.toolBanks[0].invoke(0);check("icon_selects_pointer",view&&view->mode==SpliceEditor::pointer&&icon("pointer")->getToggleState());
    if(view){const auto until=juce::Time::getMillisecondCounterHiRes()+2500.;while(!view->diagnosticWaveReady()&&juce::Time::getMillisecondCounterHiRes()<until)juce::Thread::sleep(10);
        if(auto out=dir.getChildFile("main.png").createOutputStream())juce::PNGImageFormat().writeImageToStream(main.createComponentSnapshot(main.getLocalBounds()),*out);}
    if(close)close->onClick();check("return_single_parent_track",view&&!view->isVisible()&&main.diagnosticProject().snapshot().tracks.size()==1);
    check("restore_tuning_toolbar",icon("draw")->isEnabled()&&icon("wrench")->isEnabled()&&icon("trim")->isEnabled());
    if(view){
        auto& p=main.project;const auto& presets=PianoRollComponent::envelopePresets();
        p.resetDocument(rawOnly);p.dispatchPendingMessages();main.diagnosticSelectTrack("lead");main.setSpliceView(true);
        const auto rawId=rawOnly.tracks[0].clips[0].notes[0].id;
        view->choose(rawId);const auto beforePreset=p.contentFingerprint();const auto initial=p.revisionNumber();
        check("splice_preset_visible",view->presets.isVisible()&&view->presets.isEnabled()&&view->presets.getWidth()>60);
        view->presets.setSelectedId(int(presets.size()),juce::sendNotificationSync);
        const auto applied=p.snapshot();const auto& stored=applied.tracks[0].clips[0].notes[0].amplitudeEnvelope;
        check("splice_preset_single_transaction",p.revisionNumber()==initial+1&&stored.size()>=3&&view->current()&&view->curveFor(*view->current()));
        const auto curve=view->current()&&view->curveFor(*view->current())?*view->curveFor(*view->current()):std::vector<AmplitudeEnvelopePoint>{};
        const auto sameCurve=[](const auto& a,const auto& b){return a.size()>=3&&a.size()==b.size()&&std::equal(a.begin(),a.end(),b.begin(),[](const auto& x,const auto& y){
            return std::abs(x.timeSeconds-y.timeSeconds)<1.e-8&&std::abs(x.gainDb-y.gainDb)<1.e-4f&&x.linearToNext==y.linearToNext;});};
        const auto edited=p.contentFingerprint();
        engine.syncProject(applied);const auto file2=dir.getChildFile("raw-preset.wav");
        check("raw_preset_export",engine.exportWav(file2,err,t.id,0,.7,options));
        std::unique_ptr<juce::AudioFormatReader> shaped(fm.createReaderFor(file2));juce::AudioBuffer<float> samples(2,33600);samples.clear();
        check("raw_preset_changes_tail_not_body",shaped&&shaped->read(&samples,0,33600,0,true,true)
            &&output.getRMSLevel(0,33480,120)>1.e-5f&&samples.getRMSLevel(0,33480,120)<.3f*output.getRMSLevel(0,33480,120)
            &&std::abs(samples.getRMSLevel(0,12000,12000)-output.getRMSLevel(0,12000,12000))<1.e-6f);
        main.setSpliceView(false);const auto shown=main.pianoRoll.diagnosticDisplayEnvelope(rawId);
        check("splice_to_tuning_envelope",sameCurve(shown,curve));
        check("preset_undo_redo",p.undo()&&p.contentFingerprint()==beforePreset&&p.redo()&&p.contentFingerprint()==edited);
        p.dispatchPendingMessages();main.pianoRoll.setSelectedNoteIds({rawId});main.envelopePresetMenu.setSelectedId(1,juce::sendNotificationSync);
        main.setSpliceView(true);const auto revised=main.pianoRoll.diagnosticDisplayEnvelope(rawId);
        check("tuning_to_splice_envelope",p.contentFingerprint()!=edited&&view->current()&&view->current()->note==rawId
            &&view->curveFor(*view->current())&&sameCurve(*view->curveFor(*view->current()),revised)&&!sameCurve(revised,curve));
        const auto saved=dir.getChildFile("preset.hjpx");ProjectModel restored;
        check("preset_cold_reopen",p.save(saved,err)&&restored.load(saved,err)&&restored.contentFingerprint()==p.contentFingerprint());
        const auto levelsBefore=p.contentFingerprint();
        view->gain.setValue(-6.,juce::sendNotificationSync);
        const auto level=std::pow(10.,-.3);const auto rawLevel=p.snapshot();
        check("splice_note_gain_keeps_clip_gain",std::abs(rawLevel.tracks[0].clips[0].notes[0].gain-level)<1.e-6
            &&rawLevel.tracks[0].clips[0].gain==.5f&&main.selectedNoteId==rawId);
        engine.syncProject(rawLevel);const auto gainFile=dir.getChildFile("raw-level.wav");
        const bool gainWritten=engine.exportWav(gainFile,err,t.id,0,.7,options);
        std::unique_ptr<juce::AudioFormatReader> levelReader(fm.createReaderFor(gainFile));
        check("raw_gain_once",gainWritten&&levelReader&&levelReader->read(&samples,0,33600,0,true,true)
            &&std::abs(samples.getRMSLevel(0,17500,1500)/output.getRMSLevel(0,17500,1500)-level)<.01);
        check("splice_gain_undo_redo",p.undo()&&p.contentFingerprint()==levelsBefore&&p.redo());p.dispatchPendingMessages();
        main.setSpliceView(false);main.parameterMode=MainComponent::ParameterMode::volume;main.refreshSelectedNoteParameter();
        check("tuning_reads_splice_level",std::abs(main.smoothSlider.getValue()+6.)<.01);
        main.smoothSlider.setValue(-12.,juce::dontSendNotification);main.applySelectedNoteParameter();
        main.setSpliceView(true);
        check("splice_reads_tuning_level",std::abs(view->gain.getValue()+12.)<.01&&std::abs(view->clipLevel.getValue()+6.)<.1);
        view->clipLevel.setValue(-3.,juce::sendNotificationSync);view->inMs.setText("15",juce::sendNotificationSync);
        const auto faded=p.snapshot();const auto& c=faded.tracks[0].clips[0];
        check("clip_fade_and_gain_keep_note_level",std::abs(c.gain-std::pow(10.,-.15))<1.e-6&&std::abs(c.fadeInSeconds-.015)<1.e-7
            &&std::abs(c.notes[0].gain-std::pow(10.,-.6))<1.e-6);
        main.setSpliceView(false);
    }
    {
        // A real GUI document and actual callback blocks, without a device.
        main.audio.devices().closeAudioDevice();main.audio.prepareToPlay(128,48000);
        auto fixture=seed;auto& lane=fixture.tracks[0];lane.compose=true;lane.volume=1;lane.normalizeVolume=false;
        ClipData clip;clip.id="audible";clip.sourceFile=wav;clip.durationSeconds=clip.sourceDurationSeconds=.5;
        NoteData note;note.id="audible-note";note.label="wa";note.durationSeconds=.5;note.midiNote=62;note.sourceMidiCenter=57;note.sourcePitchMeasured=true;
        for(int i=0;i<=100;++i)note.contour.push_back({i*.005,0,0,true});clip.notes={note};lane.clips={clip};
        TrackData spare;spare.id="spare";spare.trackType=TrackType::hachi;spare.compose=true;fixture.tracks.push_back(spare);
        auto& a=main.audio;auto& p=main.project;const auto settle=[&]{for(int i=0;i<3000&&a.renderProgress();++i)juce::Thread::sleep(5);return !a.renderProgress();};
        p.resetDocument(fixture);p.dispatchPendingMessages();main.diagnosticSelectTrack("lead");check("transport_fixture",settle());
        auto block=[&]{juce::AudioBuffer<float> b(2,128);a.getNextAudioBlock({&b,0,128});return b;};
        a.setPosition(.2);a.play();auto baseline=block();a.setPosition(.2);const auto gen=a.requestedPreparationGeneration();
        main.diagnosticSelectTrack("spare");main.diagnosticSelectTrack("lead");main.toolBanks[0].invoke(1);main.toolBanks[0].invoke(0);
        main.setSpliceView(true);main.setSpliceView(false);
        check("switch_tracks_tools_and_views_keeps_clock",a.isPlaying()&&std::abs(a.position()-.2)<.00001);
        p.transposeNote(note.id,3);p.dispatchPendingMessages();p.setTrackVolume("lead",.2f);p.dispatchPendingMessages();p.setTrackMuted("lead",true);p.dispatchPendingMessages();
        auto heard=block();check("mute_immediate_with_pending_music_edit",a.playingProject()&&a.position()>.2&&main.deferredSongSync&&a.requestedPreparationGeneration()==gen
            &&baseline.getMagnitude(0,128)>.001f&&heard.getMagnitude(0,128)==0);
        p.setTrackMuted("lead",false);p.dispatchPendingMessages();a.setPosition(.2);auto scaled=block();
        bool samePcm=true;for(int i=0;i<128;++i)samePcm&=std::abs(scaled.getSample(0,i)-baseline.getSample(0,i)*.2f)<1.e-6f;
        check("mix_changes_but_music_pcm_pinned",samePcm&&a.playingProject()&&a.requestedPreparationGeneration()==gen);
        p.setTrackMuted("lead",true);p.dispatchPendingMessages();
        main.togglePlayback();check("stop_publishes_only_latest",!a.isPlaying()&&!main.deferredSongSync&&a.requestedPreparationGeneration()==gen+1&&settle());
        a.setPosition(.2);a.play();check("next_run_uses_mute",block().getMagnitude(0,128)==0);a.stop();
        p.setTrackMuted("lead",false);p.dispatchPendingMessages();settle();a.setPosition(.2);a.setPlayUntil(.201);a.play();
        p.setTrackVolume("lead",.5f);p.dispatchPendingMessages();block();main.timerCallback();
        check("natural_end_refreshes",!a.isPlaying()&&!main.deferredSongSync&&settle());a.setPlayUntil(0);
        const auto testFile=dir.getChildFile("after-stop.wav");
        check("stopped_export_current",a.exportWav(testFile,err,"lead",0,.5,options)&&testFile.getSize()>1024);
        for(const bool muted:{true,false}){
            auto initial=fixture;initial.tracks[0].muted=muted;initial.tracks[1].solo=!muted;
            p.resetDocument(initial);p.dispatchPendingMessages();main.diagnosticSelectTrack("lead");check("prepared_hidden_lane",settle());
            const auto generation=a.requestedPreparationGeneration();a.setPosition(.2);a.play();
            check("initial_mix_silent",block().getMagnitude(0,128)==0&&a.isPlaying());
            if(muted)p.setTrackMuted("lead",false);else p.setTrackSolo("spare",false);
            p.dispatchPendingMessages();auto audible=block();
            check(muted?"first_unmute_immediate":"first_unsolo_immediate",audible.getMagnitude(0,128)>.001f&&a.isPlaying()
                &&a.requestedPreparationGeneration()==generation&&!main.deferredSongSync);
            p.setTrackPan("lead",1);p.setTrackVolume("lead",.5f);p.dispatchPendingMessages();auto right=block();
            check("pan_and_volume_live",right.getMagnitude(0,0,128)<1.e-6f&&right.getMagnitude(1,0,128)>.001f&&a.isPlaying());
            p.setTrackSolo("spare",true);p.dispatchPendingMessages();check("solo_mutes_other",block().getMagnitude(0,128)==0);
            const bool undo=p.undo();p.dispatchPendingMessages();check("undo_solo_live",undo&&block().getMagnitude(0,128)>.001f);
            const bool redo=p.redo();p.dispatchPendingMessages();check("redo_solo_live",redo&&block().getMagnitude(0,128)==0);
            check("mix_does_not_queue_or_defer",a.playingProject()&&a.requestedPreparationGeneration()==generation&&!main.deferredSongSync);
            a.stop();main.timerCallback();p.setTrackSolo("spare",false);p.dispatchPendingMessages();
            check("stopped_mix_no_resubmit",a.requestedPreparationGeneration()==generation&&!main.deferredSongSync);
        }
        p.resetDocument(fixture);p.dispatchPendingMessages();main.diagnosticSelectTrack("lead");check("mix_click_ready",settle());
        auto& list=main.trackList;const auto loopGeneration=a.requestedPreparationGeneration();
        const auto click=[&](float x,float y){const auto now=juce::Time::getCurrentTime();return juce::MouseEvent(
            juce::Desktop::getInstance().getMainMouseSource(),{x,y},juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier),
            0,0,0,0,0,&list,&list,now,{x,y},now,1,false);};
        a.setPosition(.2);a.play();const auto mute=click(53,68);list.mouseDown(mute);
        check("header_mute_before_notification",a.isPlaying()&&block().getMagnitude(0,128)==0&&p.trackListSnapshot().tracks[0].muted);
        list.mouseUp(mute);list.mouseDown(mute);list.mouseUp(mute);
        check("second_click_before_notification",block().getMagnitude(0,128)>.001f&&!p.trackListSnapshot().tracks[0].muted);
        p.dispatchPendingMessages();const auto rail=click(170,68);const auto beforeDrag=p.revisionNumber();list.mouseDown(rail);
        check("fader_sounds_before_release",block().getMagnitude(0,128)==0&&p.revisionNumber()==beforeDrag);
        list.mouseUp(rail);p.dispatchPendingMessages();check("fader_one_history",p.revisionNumber()==beforeDrag+1&&p.undo());p.dispatchPendingMessages();
        const auto pan=click(170,110);list.mouseDown(pan);auto leftOnly=block();
        check("pan_sounds_before_release",leftOnly.getMagnitude(1,0,128)<1.e-6f&&leftOnly.getMagnitude(0,0,128)>.001f);
        list.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey));list.mouseUp(pan);
        check("pan_cancel_restores_mix",block().getMagnitude(1,0,128)>.001f&&p.trackListSnapshot().tracks[0].pan==0);
        const auto solo=click(84,164);list.mouseDown(solo);list.mouseUp(solo);p.dispatchPendingMessages();
        check("solo_does_not_steal_focus_or_restart",main.selectedTrackId=="lead"&&a.isPlaying()&&block().getMagnitude(0,128)==0
            &&!main.deferredSongSync&&a.requestedPreparationGeneration()==loopGeneration);
        a.setPosition(.2);a.play();p.setTrackMuted("lead",true);p.dispatchPendingMessages();
        p.resetDocument(seed);p.dispatchPendingMessages();
        check("new_document_drops_previous_audio",!a.isPlaying()&&!main.deferredSongSync&&settle()&&!a.hasCurrentRenderedAudio());
        p.resetDocument(m.snapshot());p.dispatchPendingMessages();main.diagnosticSelectTrack("lead");
    }
    if(view&&open&&close)
    {
        const auto chosen=dragged.notes.front().id;
        main.diagnosticSelectNotes({chosen});open->onClick();
        check("tuning_selection_to_splice",view->selectedId()==chosen);
        view->adjust(.025);
        const auto notes=main.diagnosticPianoRoll().diagnosticNotes();
        check("splice_to_tuning_without_reopening",std::any_of(notes.begin(),notes.end(),[&](const auto& n){return n.id==chosen&&std::abs(n.start-1.225)<1.e-6;}));
        close->onClick();main.diagnosticProject().undo();open->onClick();
        check("immediate_switch_after_undo",view->current()&&std::abs(view->current()->start-1.2)<1.e-6);
        close->onClick();
    }
    if(view&&open&&close)
    {
        auto input=seed;auto& clip=input.tracks.front().clips.emplace_back();clip.id="melody";clip.durationSeconds=4.;
        for(int i=0;i<5;++i){auto& n=clip.notes.emplace_back();n.id="song-"+juce::String(i);n.startSeconds=.5+.625*i;n.durationSeconds=.5;n.midiNote=float(65-i*2);n.label=juce::StringArray{"wa","ta","shi","no","a"}[i];}
        const auto midi=dir.getChildFile("score.mid");check("write_input_midi",ProjectModel::writeMidiFile(input,midi,err));
        auto& project=main.diagnosticProject();project.resetDocument({});project.dispatchPendingMessages();open->onClick();
        main.addTrackFromMenu(TrackType::utau);project.dispatchPendingMessages();
        const auto empty=project.snapshot();
        check("splice_new_utau_returns_to_mou_tuning",!main.spliceView&&main.drawNoteButton.isVisible()
            &&empty.tracks.size()==1&&trackAllowsUtauNoteDrawing(empty.tracks.front())
            &&empty.tracks.front().utauMode==UtauMode::mou&&empty.tracks.front().clips.empty());
        project.resetDocument({});project.dispatchPendingMessages();open->onClick();
        main.openExternalFile(midi);project.dispatchPendingMessages();
        const auto imported=project.snapshot();
        check("splice_midi_returns_to_direct_mou_tuning",!main.spliceView&&main.drawNoteButton.isVisible()
            &&imported.tracks.size()==1&&trackAllowsUtauNoteDrawing(imported.tracks.front())
            &&imported.tracks.front().utauMode==UtauMode::mou&&main.selectedTrackId==imported.tracks.front().id
            &&imported.tracks.front().clips.size()==1&&imported.tracks.front().clips.front().notes.size()==5);
        // Exercise the native score/reference workflow explicitly. MIDI now
        // starts in Mou, so native pairing is no longer an import side effect.
        main.selectTrackEditor(main.diagnosticSelectedTrack(),MainComponent::editorTypeFirst);
        std::vector<juce::String> tuning;
        check("explicit_native_score_pair",project.layerImportedScore({},tuning,err)&&tuning.size()==1);
        if(tuning.size()!=1)return false;
        project.dispatchPendingMessages();main.diagnosticSelectTrack(tuning.front());open->onClick();
        const auto layered=project.snapshot();const auto* ref=project.scoreReferenceFor(layered,view->track);
        check("gui_midi_score_layer",ref&&layered.tracks.size()==2&&ref->scoreReferenceOnly&&!ref->compose&&ref->clips.front().notes.size()==5);
        check("empty_tuning_has_score_guides",view->editable&&view->blocks.empty()&&view->reference.guides.size()==5&&!view->alignPitch.isEnabled());
        if(ref&&view->reference.guides.size()==5)
        {
            const auto score=view->reference.guides;
            for(int i=0;i<5;++i)view->filesDropped({wav.getFullPathName()},juce::roundToInt(view->px(score[i].start))+3,view->row(0).getCentreY());
            check("drop_to_imported_onsets",view->blocks.size()==5&&std::abs(view->blocks[0].start-score.front().start)<1.e-7&&std::abs(view->blocks.back().start-score.back().start)<1.e-7);
            main.keyPressed(juce::KeyPress('A',juce::ModifierKeys::commandModifier,0));
            check("splice_select_all_and_connect_icon",view->selection.size()==5&&icon("connect")->isEnabled()&&view->alignPitch.isEnabled());
            const auto before=project.snapshot();const auto revision=project.revisionNumber();view->alignPitch.onClick();
            const auto after=project.snapshot();bool pitch=after.tracks.back().clips.size()==5&&revision+1==project.revisionNumber();
            for(size_t i=0;pitch&&i<5;++i){const auto& c=after.tracks.back().clips[i];pitch=c.notes.front().midiNote==score[i].midi&&c.startSeconds==before.tracks.back().clips[i].startSeconds&&c.durationSeconds==before.tracks.back().clips[i].durationSeconds&&c.notes.front().sourceMidiCenter==60;}
            check("one_click_pitch_only_up_down",pitch);
            const auto* original=project.scoreReferenceFor(after,view->track);
            check("reference_not_edited",original&&original->id==ref->id&&original->clips.front().notes.front().midiNote==65&&original->clips.front().notes.back().midiNote==57);
            const auto until=juce::Time::getMillisecondCounterHiRes()+2000.;while(!view->diagnosticWaveReady()&&juce::Time::getMillisecondCounterHiRes()<until)juce::Thread::sleep(10);
            if(auto out=dir.getChildFile("reference-main.png").createOutputStream())juce::PNGImageFormat().writeImageToStream(main.createComponentSnapshot(main.getLocalBounds()),*out);
            check("one_undo_all_pitches",project.undo());project.dispatchPendingMessages();
            check("undo_pitch_in_splice",view->blocks.size()==5&&std::all_of(view->blocks.begin(),view->blocks.end(),[](const auto& b){return b.midi==60;}));
            project.redo();project.dispatchPendingMessages();close->onClick();
            check("redo_pitch_in_tuning",project.snapshot().tracks.back().clips.back().notes.front().midiNote==57&&main.diagnosticPianoRoll().selectedNoteIds().size()==5);
            const auto saved=dir.getChildFile("aligned.hjpx");ProjectModel cold;
            check("pitch_and_pair_saved",project.save(saved,err)&&cold.load(saved,err)&&cold.snapshot().tracks.back().referenceTrackId==ref->id&&cold.snapshot().tracks.back().clips.front().notes.front().midiNote==65);
            open->onClick();main.diagnosticSelectTrack(ref->id);
            check("reference_tools_readonly",!view->editable&&!icon("separation")->isEnabled()&&!icon("separationType")->isEnabled()&&!icon("connect")->isEnabled()&&!view->alignPitch.isEnabled());
            main.diagnosticSelectTrack(layered.tracks.back().id);check("tools_return_on_tuning_track",view->editable&&icon("separation")->isEnabled()&&view->reference.guides.size()==5);
            view->snap.setSelectedId(SpliceReference::grid,juce::dontSendNotification);
            project.setGridDivision("1/8t");project.dispatchPendingMessages();
            check("live_grid_change",view->snap.getSelectedId()==SpliceReference::grid&&view->snap.getText().contains("1/8t")&&std::abs(view->snapped(.46)-.5)<1.e-6);
            close->onClick();
        }
        auto recorded=input;recorded.tracks.front().clips.front().sourceFile=wav;
        attachImportedScoreReferences(recorded);attachImportedScoreReferences(recorded);
        check("audio_import_one_light_reference",recorded.tracks.size()==2&&recorded.tracks.front().clips.front().sourceFile==wav&&recorded.tracks.back().scoreReferenceOnly&&recorded.tracks.back().clips.front().sourceFile==juce::File{}&&recorded.tracks.back().clips.front().notes.size()==5);
        auto& grid=recorded;grid.beatOriginSeconds=.137;grid.bpm=120;grid.tempoChanges={{2.,60.}};grid.gridDivision="1/8T";grid.numerator=3;grid.denominator=4;grid.noteEditDivision=8;
        SpliceReference geometry;geometry.reload(grid,grid.tracks.front());
        check("tempo_change_triplet_grid",std::abs(geometry.quantise(SpliceReference::grid,1.48,305)-(1.137+1./3.))<1.e-7);
        check("meter_relative_edge",std::abs(geometry.quantise(SpliceReference::editUnit,1.68,305,true,1.6)-1.69375)<1.e-7);
        grid.gridDivision="1/8.";geometry.reload(grid,grid.tracks.front());
        check("dotted_grid_nonzero_origin",std::abs(geometry.quantise(SpliceReference::grid,.51,305)-.512)<1.e-7);
        auto chord=grid.tracks.back().clips.front().notes.front();chord.id="chord";chord.midiNote+=4;grid.tracks.back().clips.front().notes.push_back(chord);geometry.reload(grid,grid.tracks.front());
        check("ambiguous_chord_not_guessed",!geometry.pitchAt(.5)&&!geometry.pitchAt(.85));
        auto mixed=after;auto& mixedLane=mixed.tracks.front();mixedLane.referenceTrackId="guide";
        auto& reference=mixed.tracks.emplace_back();reference.id="guide";reference.compose=false;reference.scoreReferenceOnly=true;
        auto& guide=reference.clips.emplace_back();guide.id="guides";guide.durationSeconds=4.;
        for(const auto& c:mixed.tracks.front().clips){auto& n=guide.notes.emplace_back();n.id="score-"+c.id;n.startSeconds=c.startSeconds;n.durationSeconds=.5;n.midiNote=73;}
        m.resetDocument(mixed);m.dispatchPendingMessages();editor.showTrack("lead",0);editor.selectAllSamples();
        editor.alignPitch.onClick();const auto result=m.snapshot();bool rawExcluded=false,normalMatched=false;
        for(const auto& c:result.tracks.front().clips){if(c.spliceLane==2)rawExcluded=c.notes.front().midiNote==60;else if(c.spliceLane==0)normalMatched=c.notes.front().midiNote==73;}
        check("raw_excluded_from_score_pitch",rawExcluded&&normalMatched);
        auto anchored=seed;auto& recording=anchored.tracks.front().clips.emplace_back();recording=after.tracks.front().clips.back();recording.startSeconds=.32;recording.spliceLane=0;
        auto& syllable=recording.notes.front();syllable.utauPreutteranceOverrideEnabled=true;syllable.utauPreutteranceSeconds=.08;syllable.pitchControlPoints={{0.,60.3f},{.12,59.6f}};
        anchored.tracks.front().referenceTrackId=reference.id;anchored.tracks.push_back(reference);
        auto& scoreNotes=anchored.tracks.back().clips.front().notes;scoreNotes.resize(1);scoreNotes.front().startSeconds=.5;scoreNotes.front().midiNote=65;
        m.resetDocument(anchored);m.dispatchPendingMessages();editor.showTrack("lead",0.);editor.snap.setSelectedId(SpliceReference::automatic,juce::dontSendNotification);
        const auto sample=editor.blocks.front();editor.choose(sample.note);check("unaligned_pitch_disabled",!editor.alignPitch.isEnabled());
        const auto centre=editor.bounds(sample).getCentre();const auto x=centre.x,y=centre.y;
        // 40 ms attack stayed rigid during the original .50 -> .63 s edge drag.
        // P is 40 ms into the expanded .46 -> .59 s body, not at 16% of .63.
        const auto physicalP=.04+.04*(.59/.46);
        std::cout<<"P clock actual="<<sample.p<<" expected="<<physicalP;
        for(const auto& p:recording.sourceTimeMap)std::cout<<" ["<<p.targetSeconds<<":"<<p.sourceSeconds<<"]";
        std::cout<<std::endl;
        check("p_uses_stretched_source_clock",std::abs(sample.p-physicalP)<1.e-7&&std::abs(physicalP-.08)>.01);
        const float nearLine=x+float((.5-sample.start-physicalP)*editor.pps)+3.f;
        editor.mouseDown(mouse(x,y,x,y));editor.mouseDrag(mouse(nearLine,y,x,y));editor.mouseUp(mouse(nearLine,y,x,y));m.dispatchPendingMessages();
        check("drag_p_not_wav_edge",editor.current()&&editor.alignPitch.isEnabled()&&std::abs(editor.current()->start-(.5-physicalP))<1.e-7&&std::abs(editor.current()->anchor()-.5)<1.e-7);
        editor.alignPitch.onClick();const auto pitchResult=m.snapshot();const auto& note=pitchResult.tracks.front().clips.front().notes.front();
        check("pitch_curve_keeps_relative_shape",note.midiNote==65&&std::abs(note.pitchControlPoints[0].targetMidi-65.3)<.0001&&std::abs(note.pitchControlPoints[1].targetMidi-64.6)<.0001);
        editor.snap.setSelectedId(SpliceReference::tenMs,juce::dontSendNotification);
    }
    m.resetDocument(seed);m.dispatchPendingMessages();drop(203,175);
    // Select a short interior slice while the separation tool remains active.
    // Checking only the number of notes misses audio left in the original clip.
    {
        const auto sourceHash=juce::SHA256(wav).toHexString();
        editor.selectTool(true);
        editor.separateAt(.35);editor.separateAt(.4163);
        const auto beforeDelete=m.contentFingerprint();
        const auto take=m.snapshot();
        const auto& notes=take.tracks.front().clips.front().notes;
        check("delete_66ms_split_fixture",notes.size()==3);
        if(notes.size()==3)
        {
            const auto x=editor.px(.38315);
            const auto click=mouse(x,175,x,175);
            editor.mouseDown(click);editor.mouseUp(click);
            check("delete_short_selected",editor.selectedId()==notes[1].id&&editor.remove.isEnabled()
                &&editor.current()&&!editor.current()->independent&&editor.splitting());
            check("delete_short_key",editor.keyPressed(juce::KeyPress(juce::KeyPress::deleteKey)));
            m.dispatchPendingMessages();
            const auto hasGap=[&](const ProjectData& data){
                const auto& clips=data.tracks.front().clips;
                return clips.size()==2&&clips[0].notes.size()==1&&clips[1].notes.size()==1
                    &&clips[0].notes[0].id==notes[0].id&&clips[1].notes[0].id==notes[2].id
                    &&std::abs(clips[0].startSeconds+clips[0].durationSeconds-.35)<1.e-7
                    &&std::abs(clips[1].startSeconds-.4163)<1.e-7
                    &&std::abs(clips[1].sourceOffsetSeconds-.2163)<1.e-7;
            };
            const auto edited=m.snapshot();
            check("delete_short_gap_no_ripple",hasGap(edited)&&editor.blocks.size()==2&&editor.selectedNotes().empty());
            engine.syncProject(edited);
            const auto deadline=juce::Time::getMillisecondCounterHiRes()+30000.;
            while(engine.renderProgress()&&juce::Time::getMillisecondCounterHiRes()<deadline)juce::Thread::sleep(10);
            const auto deleted=dir.getChildFile("deleted-slice.wav");
            check("delete_short_export",engine.exportWav(deleted,err,t.id,0,.7,options));
            std::unique_ptr<juce::AudioFormatReader> reader(fm.createReaderFor(deleted));
            juce::AudioBuffer<float> samples(2,33600);samples.clear();
            check("delete_short_silent_only_inside",reader&&reader->read(&samples,0,33600,0,true,true)
                &&samples.getMagnitude(14880,960)>.01f&&samples.getMagnitude(17280,2160)<1.e-5f
                &&samples.getMagnitude(21120,960)>.01f);
            ProjectModel reopened;const auto saved=dir.getChildFile("deleted-slice.hjpx");
            check("delete_short_reopen",m.save(saved,err)&&reopened.load(saved,err)&&hasGap(reopened.snapshot()));
            check("delete_short_original_untouched",juce::SHA256(wav).toHexString()==sourceHash);
            check("delete_short_one_undo",m.undo()&&m.contentFingerprint()==beforeDelete);
            m.dispatchPendingMessages();
            check("delete_short_redo",m.redo()&&hasGap(m.snapshot()));
        }
        editor.selectTool();m.resetDocument(seed);m.dispatchPendingMessages();drop(203,175);
    }
    engine.setPosition(.35);editor.keyPressed(juce::KeyPress('S'));engine.setPosition(.53);editor.keyPressed(juce::KeyPress('S'));
    auto shared=m.snapshot();const auto& src=shared.tracks.front().clips.front();
    check("two_soft_cuts_one_recording",shared.tracks.front().clips.size()==1&&src.notes.size()==3);
    if(src.notes.size()==3)
    {
        auto& notes=shared.tracks.front().clips.front().notes;
        notes[1].utauPreutteranceOverrideEnabled=true;notes[1].utauPreutteranceSeconds=.04;
        m.resetDocument(shared);m.dispatchPendingMessages();editor.choose(notes[1].id);
        check("mapped_preutterance",editor.current()&&editor.current()->marked&&std::abs(editor.current()->p-.04)<1.e-6);
        editor.inMs.setText("40",juce::sendNotificationSync);editor.outMs.setText("30",juce::sendNotificationSync);
        const auto withFades=m.snapshot();const auto& faded=withFades.tracks[0].clips[0].notes;
        check("per_note_fades_only_selected",faded[0].spliceFadeOut==0&&faded[1].spliceFadeIn==.04&&faded[1].spliceFadeOut==.03&&faded[2].spliceFadeIn==0);
        ProjectModel readBack;const auto saved=dir.getChildFile("note-fades.hjpx");
        check("fades_cold_read",m.save(saved,err)&&readBack.load(saved,err)&&readBack.snapshot().tracks.front().clips.front().notes[1].spliceFadeIn==.04);
        engine.syncProject(withFades);const auto fadeFile=dir.getChildFile("note-fades.wav");
        const auto finish=juce::Time::getMillisecondCounterHiRes()+30000.;while(engine.renderProgress()&&juce::Time::getMillisecondCounterHiRes()<finish)juce::Thread::sleep(10);
        check("fades_export",engine.exportWav(fadeFile,err,t.id,0,.7,options));
        std::unique_ptr<juce::AudioFormatReader> fr(fm.createReaderFor(fadeFile));juce::AudioBuffer<float> rendered(2,33600);rendered.clear();if(fr)fr->read(&rendered,0,33600,0,true,true);
        const auto rms=[&](double at){return rendered.getRMSLevel(0,int(at*48000),144);};
        std::cout<<"fade windows "<<rms(.34)<<" "<<rms(.35)<<" "<<rms(.43)<<" "<<rms(.527)<<" "<<rms(.54)<<std::endl;
        check("audible_fades_only_inside_note",fr&&rms(.34)>.01f&&rms(.43)>.01f&&rms(.54)>.01f&&rms(.35)<.2f*rms(.43)&&rms(.527)<.2f*rms(.43));
        editor.execute(12,0);check("reset_both_fades",editor.current()&&editor.current()->in==0&&editor.current()->out==0);
        editor.mouseDown(mouse(276,170,276,170));editor.mouseDrag(mouse(288,170,276,170));editor.mouseUp(mouse(288,170,276,170));m.dispatchPendingMessages();
        const auto shifted=m.snapshot();const auto& actual=shifted.tracks.front().clips.front().notes;
        check("soft_move_stretches_neighbours",actual.size()==3&&actual[0].durationSeconds>notes[0].durationSeconds&&actual[2].durationSeconds<notes[2].durationSeconds
            &&std::abs(actual[1].durationSeconds-notes[1].durationSeconds)<1.e-7&&std::abs(actual[0].startSeconds+actual[0].durationSeconds-actual[1].startSeconds)<1.e-7
            &&std::abs(actual[1].startSeconds+actual[1].durationSeconds-actual[2].startSeconds)<1.e-7);
        check("soft_move_undo",m.undo());m.dispatchPendingMessages();
        check("tuning_updates_splice",m.moveNativeNotes({notes[1].id},.02,0));m.dispatchPendingMessages();
        check("splice_reflects_model",editor.current()&&std::abs(editor.current()->start-.37)<1.e-6);
        editor.choose(notes[0].id);editor.choose(notes[1].id,true);editor.execute(4,.37);
        check("switch_soft_to_hard",actual[0].connectedToNext&&ProjectModel::nativeSeparationState(m.snapshot(),notes[0].id,notes[1].id)==true);
        editor.execute(4,.37);check("switch_back_to_soft",ProjectModel::nativeSeparationState(m.snapshot(),notes[0].id,notes[1].id)==false);
        editor.execute(3,.37);check("join_only_selected_pair",m.snapshot().tracks[0].clips[0].notes.size()==2);
    }
    m.resetDocument(seed);m.dispatchPendingMessages();drop(203,175);
    const auto other=dir.getChildFile("ta.wav");wav.copyFileTo(other);editor.filesDropped({other.getFullPathName()},356,175);m.dispatchPendingMessages();
    editor.mouseDown(mouse(260,170,260,170));editor.mouseUp(mouse(260,170,260,170));
    auto second=mouse(420,170,420,170);
    const auto shift=juce::MouseEvent(second.source,second.position,juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier|juce::ModifierKeys::shiftModifier),0,0,0,0,0,&editor,&editor,juce::Time::getCurrentTime(),second.position,juce::Time::getCurrentTime(),1,false);
    editor.mouseDown(shift);editor.mouseUp(shift);check("adjacent_multiselect",editor.ids().size()==2);
    if(const auto* note=editor.current())
    {
        const auto selectedBefore=editor.ids();
        const auto beforeMenu=m.revisionNumber();
        const auto original=editor.getPosition();
        const auto rect=editor.bounds(*note).toNearestInt();
        const auto desktop=juce::Desktop::getInstance().getDisplays().getPrimaryDisplay();
        const juce::Point<int> negative(-400,310);
        const auto options=editor.popupAt(negative);
        check("splice_popup_signed_screen_point",options.getTargetScreenArea().getPosition()==negative
            &&options.getTargetScreenArea().isEmpty()&&options.getTargetComponent()==editor.getTopLevelComponent());
        if(desktop!=nullptr)
        {
            const auto area=desktop->userArea;
            const auto checkPopup=[&](const char* name,juce::Point<int> local,juce::Point<int> screen)
            {
                editor.setTopLeftPosition(screen-local);
                const auto now=juce::Time::getCurrentTime();
                const juce::MouseEvent click(second.source,local.toFloat(),juce::ModifierKeys(juce::ModifierKeys::rightButtonModifier),
                    0,0,0,0,0,&editor,&editor,now,local.toFloat(),now,1,false);
                // Fractional desktop scaling can round a synthetic local point by one pixel.
                const auto actual=click.getScreenPosition();
                editor.mouseDown(click);
                auto* popup=juce::Component::getCurrentlyModalComponent();
                const auto box=popup?popup->getScreenBounds():juce::Rectangle<int>{};
                std::cout<<name<<" click "<<actual.toString()<<" menu "<<box.toString()<<std::endl;
                check(name,actual.getDistanceFrom(screen)<=1.5f&&!box.isEmpty()&&box.expanded(8).contains(actual)
                    &&area.expanded(2).contains(box));
                juce::PopupMenu::dismissAllActiveMenus();
                editor.mouseUp(click);
            };
            const auto point=rect.getCentre();
            checkPopup("splice_popup_upper",{point.x,rect.getY()+12},area.getRelativePoint(.35f,.23f));
            checkPopup("splice_popup_lower",{point.x,rect.getBottom()-12},area.getRelativePoint(.35f,.78f));
            checkPopup("splice_popup_bottom_right",point,area.getBottomRight()-juce::Point<int>(3,3));
            editor.setTopLeftPosition(original);
        }
        check("splice_popup_preserves_multiselect",editor.ids()==selectedBefore&&m.revisionNumber()==beforeMenu);
    }
    if(view&&editor.ids().size()==2){
        auto& p=main.project;const auto ids=editor.ids();p.resetDocument(m.snapshot());p.dispatchPendingMessages();main.diagnosticSelectTrack("lead");
        {
            // The same two samples when the measurement lands between a stretch
            // in the splice view and a resize in the tuning view.
            backend::AnalysisConfig config;config.preserveFullSourcePitch=true;
            for(const auto& late:{ids.front(),ids.back()})
            {
                ProjectModel q;q.resetDocument(m.snapshot());juce::String why;ClipData owner;NoteData n;
                const auto find=[&]{const auto now=q.snapshot();for(const auto& c:now.tracks[0].clips)for(const auto& x:c.notes)if(x.id==late){owner=c;n=x;}};
                find();const auto length=n.durationSeconds;
                const bool longer=q.editSpliceClip("lead",owner.id,owner.spliceLane,owner.startSeconds,length+.025,owner.gain,owner.fadeInSeconds,owner.fadeOutSeconds,q.revisionNumber(),why);
                for(const auto& file:{wav,other}){const auto r=backend::AnalysisService::analyse(file,config,why);(void)q.setNativeTrimSourceAnalysis(file,r.sourcePitchNotes.empty()?r.notes:r.sourcePitchNotes,juce::SHA256(file).toHexString(),q.documentIdentity());}
                find();const bool known=n.sourcePitchMeasured;const bool back=q.resizeNativeNoteEdge(late,-.025,false);const auto tried=n.durationSeconds;find();
                std::cout<<"late "<<(late==ids.front()?"first":"second")<<" longer="<<longer<<" measured="<<known<<" from="<<tried<<" back="<<back<<" length="<<n.durationSeconds-length<<" "<<why<<std::endl;
                check("resize_after_late_measurement",longer&&known&&back&&std::abs(n.durationSeconds-length)<1.e-6);
            }
        }
        // Dropped recordings are measured in the background and the result also
        // enters the undo states. Compare exact content after it has arrived.
        const auto measured=[&]{const auto now=p.snapshot();for(const auto& t:now.tracks)for(const auto& c:t.clips)if(splicePitchMissing(c)&&c.sourceFile.existsAsFile())return false;return true;};
        for(int i=0;i<2000&&!measured();++i){juce::Thread::sleep(10);p.dispatchPendingMessages();}
        p.dispatchPendingMessages();check("dropped_recordings_measured",measured());
        main.pianoRoll.setSelectedNoteIds({ids.back(),ids.front()});main.setSpliceView(true);
        check("multi_focus_tuning_to_splice",view->selectedNotes().size()==2&&view->selectedId()==ids.back());
        view->choose(ids.front(),true);const auto revision=p.revisionNumber();const auto before=p.contentFingerprint();
        check("multi_focus_splice_to_tuning",main.pianoRoll.selectedNoteIds().size()==2&&main.selectedNoteId==ids.front());
        view->gain.setValue(-9.,juce::sendNotificationSync);const auto adjusted=p.snapshot();
        check("multi_gain_one_undo",p.revisionNumber()==revision+1&&std::all_of(adjusted.tracks[0].clips.begin(),adjusted.tracks[0].clips.end(),
            [](const auto& c){return std::abs(c.notes.front().gain-std::pow(10.,-.45))<1.e-6;})&&p.undo()&&p.contentFingerprint()==before);
        p.dispatchPendingMessages();view->execute(5,.8);main.setSpliceView(false);
        (void)main.pianoRoll.createComponentSnapshot(main.pianoViewport.getViewArea());
        check("splice_connection_visible_in_tuning",main.pianoRoll.diagnosticVirtualMarkerCount()>0);
        main.setSpliceView(true);check("group_survives_mode_switch",view->current()&&view->current()->groupOn&&view->selectedNotes().size()==2);
        main.setSpliceView(false);check("connection_undo",p.undo());main.setSpliceView(true);
        check("tuning_undo_clears_splice_group",view->current()&&view->current()->group.isEmpty());
        view->choose(ids.front());const auto original=*view->current();view->adjust(.001);
        const auto moved=p.contentFingerprint();main.setSpliceView(false);
        const auto tuneNotes=main.pianoRoll.diagnosticNotes();
        check("splice_nudge_in_tuning",std::any_of(tuneNotes.begin(),tuneNotes.end(),[&](const auto& n){
            return n.id==ids.front()&&std::abs(n.start-original.start-.001)<1.e-7;}));
        check("undo_nudge_tuning",p.undo());main.setSpliceView(true);
        check("splice_nudge_restored",view->current()&&std::abs(view->current()->start-original.start)<1.e-7);
        check("redo_nudge_splice",p.redo()&&p.contentFingerprint()==moved);p.dispatchPendingMessages();
        const auto save=dir.getChildFile("two-way.hjpx");ProjectModel reloaded;
        check("two_way_cold_reopen",p.save(save,err)&&reloaded.load(save,err)&&reloaded.contentFingerprint()==moved);
        view->choose(ids.back());const auto previousLength=view->current()->length;
        view->adjustEdge(false,.025);main.setSpliceView(false);
        const auto resized=main.pianoRoll.diagnosticNotes();
        check("splice_length_in_tuning",std::any_of(resized.begin(),resized.end(),[&](const auto& n){
            return n.id==ids.back()&&std::abs(n.end-n.start-previousLength-.025)<1.e-7;}));
        check("tuning_resizes_back",p.resizeNativeNoteEdge(ids.back(),-.025,false));main.setSpliceView(true);
        check("tuning_length_in_splice",view->current()&&std::abs(view->current()->length-previousLength)<1.e-7);
        view->choose(ids.back());const auto cutTime=view->current()->start+.2;view->separateAt(cutTime);
        const auto tail=view->selectedId();main.setSpliceView(false);
        const auto splitNotes=main.pianoRoll.diagnosticNotes();
        check("splice_seam_in_tuning",tail.isNotEmpty()&&tail!=ids.back()&&std::any_of(splitNotes.begin(),splitNotes.end(),[&](const auto& n){
            return n.id==tail&&std::abs(n.start-cutTime)<1.e-7;}));
        check("tuning_softens_splice_seam",ProjectModel::nativeSeparationState(p.snapshot(),ids.back(),tail)==false
            &&p.setNativeSeparationHard(ids.back(),tail,true,err)&&p.setNativeSeparationHard(ids.back(),tail,false,err));main.setSpliceView(true);
        check("splice_reads_soft_seam",view->current()&&view->current()->softLeft);
        view->choose(ids.back(),true);view->execute(4,cutTime);main.setSpliceView(false);
        check("splice_hardens_tuning_seam",!p.snapshot().tracks[0].clips.back().notes.front().connectedToNext);
        main.setSpliceView(true);
        view->clearSelection();check("clear_mirrors_without_mode_switch",main.pianoRoll.selectedNoteIds().empty()&&main.selectedNoteId.isEmpty());
        view->choose(ids.back());view->choose(tail,true);
        const auto beforePaste=p.contentFingerprint();
        main.keyPressed(juce::KeyPress('C',juce::ModifierKeys::commandModifier,0));
        view->choose(tail);
        const auto clipboardSize=main.copiedNotes.size();
        const bool removed=main.keyPressed(juce::KeyPress(juce::KeyPress::deleteKey));
        p.dispatchPendingMessages();
        check("delete_tail_preserves_head_and_clipboard",removed&&view->selectedNotes().empty()
            &&main.pianoRoll.selectedNoteIds().empty()&&clipboardSize==2&&main.copiedNotes.size()==clipboardSize
            &&std::any_of(view->blocks.begin(),view->blocks.end(),[&](const auto& b){return b.note==ids.back()&&std::abs(b.start+b.length-cutTime)<1.e-7;})
            &&std::none_of(view->blocks.begin(),view->blocks.end(),[&](const auto& b){return b.note==tail;}));
        check("delete_tail_undo",p.undo()&&p.contentFingerprint()==beforePaste);p.dispatchPendingMessages();
        main.setSpliceView(false);
        main.pianoRoll.onPasteAudioNotes(p.snapshot().durationSeconds()+1.);
        const auto pasted=main.pianoRoll.selectedNoteIds();
        check("splice_to_tuning_pastes_audio_and_fresh_ids",pasted.size()==2&&p.contentFingerprint()!=beforePaste
            &&std::find(pasted.begin(),pasted.end(),tail)==pasted.end()&&ProjectModel::nativeSeparationState(p.snapshot(),pasted[0],pasted[1])==true);
        main.pianoRoll.onCopyAudioNotes();main.setSpliceView(true);
        const auto once=p.contentFingerprint();view->onPasteAudioNotes(p.snapshot().durationSeconds()+1.);
        const auto twice=p.contentFingerprint();
        check("tuning_to_splice_keeps_multiselection",twice!=once&&view->selectedNotes().size()==2&&main.pianoRoll.selectedNoteIds().size()==2);
        check("audio_paste_history_independent_of_view",p.undo()&&p.contentFingerprint()==once&&p.redo()&&p.contentFingerprint()==twice);
        p.dispatchPendingMessages();
        view->choose(tail);const auto oldHash=juce::SHA256(wav).toHexString();
        const bool cut=main.keyPressed(juce::KeyPress('X',juce::ModifierKeys::commandModifier,0));
        p.dispatchPendingMessages();bool gone=true,kept=false;
        const auto afterCut=p.snapshot();for(const auto& clip:afterCut.tracks[0].clips)for(const auto& note:clip.notes){
            gone&=note.id!=tail;kept|=note.id==ids.back();
        }
        check("splice_ctrl_x_only_removes_selected_audio",cut&&gone&&kept&&juce::SHA256(wav).toHexString()==oldHash);
        check("splice_cut_one_undo",p.undo()&&p.contentFingerprint()==twice);p.dispatchPendingMessages();
        main.setSpliceView(false);
        main.pianoRoll.onPasteAudioNotes(p.snapshot().durationSeconds()+1.);
        check("cut_clipboard_survives_undo_and_view_change",main.pianoRoll.selectedNoteIds().size()==1&&p.contentFingerprint()!=twice);
    }
    editor.execute(5,.8);check("context_virtual_link",m.snapshot().nativeVirtualGroups.size()==1&&m.snapshot().tracks[0].clips.size()==2);
    if(!m.snapshot().nativeVirtualGroups.empty()){editor.execute(7,.8);check("disable_group",!m.snapshot().nativeVirtualGroups.front().enabled);editor.execute(8,.8);check("dissolve_group",m.snapshot().nativeVirtualGroups.empty());}
    check("f6_separator",editor.keyPressed(juce::KeyPress(juce::KeyPress::F6Key))&&editor.mode==SpliceEditor::separate);
    check("f6_type",editor.keyPressed(juce::KeyPress(juce::KeyPress::F6Key))&&editor.mode==SpliceEditor::separationType);
    const auto realPath=juce::SystemStats::getEnvironmentVariable("HACHI_SPLICE_FIXTURE",{});
    if(realPath.isNotEmpty())
    {
        const juce::File input(realPath);check("legacy_load",m.load(input,err));m.dispatchPendingMessages();
        const auto real=m.snapshot();for(const auto& lane:real.tracks)if(trackShowsAllNativeRegions(lane)&&!lane.clips.empty())
        {
            editor.showTrack(lane.id,0);int expected=0,bridges=0,marks=0;for(const auto& c:lane.clips)expected+=int(c.notes.size());
            for(const auto& b:editor.blocks){bridges+=b.lane==1;marks+=b.marked;}
            check("legacy_blocks",int(editor.blocks.size())>=expected&&editor.lanes.size()==3&&bridges>0&&marks>0);
            std::cout<<"blocks="<<editor.blocks.size()<<" bridges="<<bridges<<" P="<<marks<<std::endl;
            editor.offset=23.75;editor.pps=460;editor.updateScroll();editor.setMode(SpliceEditor::pointer);
            check("real_score_paired",!editor.reference.guides.empty()&&editor.reference.pitchAt(25.0187)!=nullptr);
            const auto until=juce::Time::getMillisecondCounterHiRes()+3500.;while(!editor.diagnosticWaveReady()&&juce::Time::getMillisecondCounterHiRes()<until)juce::Thread::sleep(10);
            if(auto out=dir.getChildFile("legacy.png").createOutputStream())juce::PNGImageFormat().writeImageToStream(editor.createComponentSnapshot(editor.getLocalBounds()),*out);
            for(const auto& parent:lane.clips)for(const auto& part:expandedClipParts(parent))for(const auto& n:part.notes)
            {
                const auto start=part.startSeconds+n.startSeconds;
                if(start<23.7||start>25.8)continue;
                std::cout<<"placed "<<n.label<<" parentParts="<<parent.parts.size()<<" ownerNotes="<<part.notes.size()<<" aligned="<<n.nativeScoreMaterialAligned<<" start="<<start<<" len="<<n.durationSeconds<<" part="<<part.startSeconds<<"+"<<part.durationSeconds<<" src="<<part.sourceOffsetSeconds<<"+"<<part.sourceDurationSeconds<<" C="<<n.consonantSeconds<<" P="<<n.utauPreutteranceSeconds<<" base="<<n.nativeSourceStartSeconds<<".."<<n.nativeSourceEndSeconds;
                for(const auto& p:n.nativeSegments)std::cout<<" zone="<<int(p.role)<<":"<<p.sourceStartSeconds<<"-"<<p.sourceEndSeconds<<"/"<<p.stretchable;
                for(const auto& p:part.sourceTimeMap)std::cout<<" map="<<p.targetSeconds<<":"<<p.sourceSeconds;
                std::cout<<std::endl;
            }
            int tested=0;
            for(const auto name:{"ta","a_t","wa","br"})for(int edge:{0,-1,1})
            {
                const auto it=std::find_if(editor.blocks.begin(),editor.blocks.end(),[&](const auto& b){return b.label==name&&b.start>23.7&&b.start<25.85;});
                if(it==editor.blocks.end())continue;
                std::cout<<"body "<<name<<" "<<it->vowel.getStart()<<".."<<it->vowel.getEnd()<<" file="<<it->file.getFileName()<<" src="<<it->source<<"+"<<it->span<<std::endl;
                const auto original=*it;editor.choose(original.note);const auto rect=editor.bounds(original);
                const auto x=edge==0?rect.getCentreX():edge<0?rect.getX()+2:rect.getRight()-2,y=rect.getCentreY();
                const auto revision=m.revisionNumber();editor.mouseDown(mouse(x,y,x,y));const auto target=editor.selected;
                editor.mouseDrag(mouse(x+9,y,x,y));editor.mouseUp(mouse(x+9,y,x,y));m.dispatchPendingMessages();
                const auto changed=m.revisionNumber()!=revision;const auto* b=editor.current();
                ++tested;
                const auto tag=juce::String(name)+"_edge_"+juce::String(edge);
                check((tag+"_drag_commits").toRawUTF8(),changed&&b&&b->note==original.note&&m.revisionNumber()==revision+1
                    &&std::abs(b->start-original.start-(edge==1?0.:.02))<1.e-6&&std::abs(b->length-original.length-.02*edge)<1.e-6);
                if(b&&!original.continuous)
                {
                    const auto mapped=[](const auto& block,double t){return nativeSourceTimeAt(block.map,t/block.support());};
                    bool exact=std::abs(b->prefix-original.prefix)<1.e-7&&std::abs(b->source-original.source)<1.e-7&&std::abs(b->span-original.span)<1.e-7;
                    const auto from=original.prefix+original.vowel.getStart(),to=original.prefix+original.vowel.getEnd();
                    for(double t=0;t<original.support();t+=.0005)
                    {
                        const auto newTime=t<=from?t:t>=to?t+.02*edge:t+.02*edge*(t-from)/(to-from);
                        exact&=std::abs(mapped(original,t)-mapped(*b,newTime))<1.e-6;
                    }
                    check((tag+"_vowel_only_clock").toRawUTF8(),exact);
                }
                std::cout<<"gesture "<<name<<" edge="<<edge<<" hit="<<(target==original.note)<<" changed="<<changed<<" dx="<<(b?b->start-original.start:0)<<" dur="<<(b?b->length-original.length:0)<<" prefix="<<original.prefix<<" now="<<(b?b->prefix:0)<<" reason="<<editor.message<<std::endl;
                if(changed){m.undo();m.dispatchPendingMessages();}
            }
            check("all_fixture_gestures_exercised",tested==12);
            const auto ta=std::find_if(editor.blocks.begin(),editor.blocks.end(),[](const auto& b){return b.label=="ta"&&b.start>25&&b.start<25.2;});
            if(ta!=editor.blocks.end())
            {
                const auto sample=*ta;editor.choose(sample.note);const auto rect=editor.bounds(sample);
                editor.snap.setSelectedId(SpliceReference::automatic,juce::dontSendNotification);
                check("real_p_prefers_score_line",std::abs(editor.dragDelta(sample.anchor(),.01,false))<1.e-6&&editor.dragDelta(sample.anchor(),.01,true)==.01);
                editor.snap.setSelectedId(SpliceReference::tenMs,juce::dontSendNotification);
                const auto x=rect.getX()+float(sample.in*editor.pps)+1.f,y=rect.getY()+std::min(34.f,rect.getHeight()*.32f);
                editor.mouseDown(mouse(x,y,x,y));editor.mouseDrag(mouse(x+14,y,x,y));editor.mouseUp(mouse(x+14,y,x,y));m.dispatchPendingMessages();
                check("linked_sample_mouse_fade",editor.current()&&std::abs(editor.current()->in-sample.in-14./editor.pps)<1.e-6);
                editor.outMs.setText("22",juce::sendNotificationSync);
                check("linked_sample_numeric_fade",editor.current()&&std::abs(editor.current()->out-.022)<1.e-6);
                if(auto out=dir.getChildFile("fades.png").createOutputStream())juce::PNGImageFormat().writeImageToStream(editor.createComponentSnapshot(editor.getLocalBounds()),*out);
                main.diagnosticProject().resetDocument(m.snapshot());main.diagnosticProject().dispatchPendingMessages();main.diagnosticSelectTrack(lane.id);
                const auto rev=main.project.revisionNumber();
                if(!view->isVisible())open->onClick();view->pps=460;view->offset=23.75;view->choose(sample.note);view->snap.setSelectedId(SpliceReference::automatic,juce::dontSendNotification);view->updateScroll();
                int noP=0,ordinary=0;for(const auto& block:view->blocks){if(block.transition&&!block.hasP()&&block.anchor()==block.start)++noP;if(block.hasP()&&block.prefix>0.)++ordinary;}
                check("transition_has_no_p_but_syllables_do",noP==bridges&&noP>0&&ordinary>0);
                main.updatePlaybackFollow(51.,true);check("splice_follow_off",view->offset==23.75);
                main.followButton.onClick();main.updatePlaybackFollow(51.,false);check("follow_does_not_seek_when_stopped",view->offset==23.75);
                view->action=SpliceEditor::move;main.updatePlaybackFollow(51.,true);check("follow_suspends_during_drag",view->offset==23.75);view->action=SpliceEditor::none;
                const auto preparationDeadline=juce::Time::getMillisecondCounterHiRes()+30000.;
                while(main.audio.preparationPending()&&juce::Time::getMillisecondCounterHiRes()<preparationDeadline)juce::Thread::sleep(10);
                check("follow_current_document_ready",!main.audio.preparationPending());
                main.audio.setPosition(51.);main.audio.play();main.timerCallback();
                std::cout<<"playback t="<<main.audio.position()<<" playing="<<main.audio.isPlaying()<<" left="<<view->offset<<" timeline="<<main.timelineViewport.getViewPositionX()<<" pausedByGesture="<<view->followingBlocked()<<std::endl;
                main.audio.stop();
                check("splice_follow_on",view->offset>49.&&view->px(51.)>view->head&&view->px(51.)<view->getWidth()&&main.timelineViewport.getViewPositionX()>0);
                view->looping=true;view->loopStart=24.;view->loopEnd=25.;main.updatePlaybackFollow(24.95,true);const auto left=view->offset;main.updatePlaybackFollow(24.01,true);
                check("short_loop_stays_visible",left==view->offset&&view->px(24.)>=view->head&&view->px(25.)<view->getWidth());view->looping=false;
                view->offset=23.75;view->updateScroll();main.audio.setPosition(24.18);main.timerCallback();
                const auto readyBy=juce::Time::getMillisecondCounterHiRes()+4000.;while(!view->diagnosticWaveReady()&&juce::Time::getMillisecondCounterHiRes()<readyBy)juce::Thread::sleep(10);
                check("legacy_shared_toolbar_and_guides",view->alignPitch.isEnabled()&&view->reference.guides.size()>300&&!icon("trim")->isEnabled()&&icon("separation")->isEnabled());
                if(auto out=dir.getChildFile("legacy-main.png").createOutputStream())juce::PNGImageFormat().writeImageToStream(main.createComponentSnapshot(main.getLocalBounds()),*out);
                close->onClick();main.pianoRoll.setPixelsPerSecond(315.f);main.pianoRoll.setRowHeight(29.f);main.pianoRoll.clearNoteSelection();main.pianoRoll.diagnosticRefresh();
                main.audio.play();main.audio.setPosition(74.);main.timerCallback();main.audio.stop();const auto followed=main.pianoViewport.getViewPositionX();
                check("tuning_follows_after_switch",followed>0&&main.pianoRoll.pixelForSeconds(74.)>followed+58&&main.pianoRoll.pixelForSeconds(74.)<followed+main.pianoViewport.getViewWidth());
                main.menuItemSelected(617,3);main.updatePlaybackFollow(5.,true);
                check("follow_menu_off_persists",!main.followButton.getToggleState()&&main.pianoViewport.getViewPositionX()==followed&&!MainComponent::viewOptionsFrom(*main.preferences).followPlayback);
                main.followButton.onClick();check("follow_on_persists",MainComponent::viewOptionsFrom(*main.preferences).followPlayback);
                main.audio.setPosition(24.18);main.timerCallback();
                main.pianoViewport.setViewPosition(main.pianoRoll.pixelForSeconds(23.75)-58,juce::roundToInt(main.pianoRoll.diagnosticYForMidi(61))-main.pianoViewport.getViewHeight()/2);
                main.timelineViewport.setViewPosition(main.timeline.pixelForSeconds(23.75),0);
                for(int retry=0;retry<1500&&!main.timeline.diagnosticWaveformsReady();++retry){main.timeline.diagnosticDeliverWaveforms();juce::Thread::sleep(10);}
                const auto arrangement=[&]{return main.timeline.createComponentSnapshot(main.timelineViewport.getViewArea().withHeight(main.timeline.getRulerHeight()+2*main.timeline.getRowHeight()),true,1.f,juce::SoftwareImageType{});};
                const auto top=arrangement();if(auto stream=dir.getChildFile("wave-and-score.png").createOutputStream())juce::PNGImageFormat().writeImageToStream(top,*stream);
                main.menuItemSelected(613,3);const auto overlap=arrangement();main.menuItemSelected(613,3);
                int changedTop=0;for(int y=0;y<top.getHeight();++y)for(int x=0;x<top.getWidth();++x)changedTop+=top.getPixelAt(x,y)!=overlap.getPixelAt(x,y);
                check("arrangement_immune_to_overlap_toggle",changedTop==0);
                const auto saveTuning=[&](const char* name){if(auto out=dir.getChildFile(name).createOutputStream())juce::PNGImageFormat().writeImageToStream(main.createComponentSnapshot(main.getLocalBounds()),*out);};
                const auto visible=main.pianoViewport.getViewArea();
                for(int retries=0;retries<1500;++retries){main.pianoRoll.diagnosticDeliverThumbnails();if(!main.pianoRoll.diagnosticPendingNativeWaveforms(visible))break;juce::Thread::sleep(10);}
                check("source_waveforms_loaded",!main.pianoRoll.diagnosticPendingNativeWaveforms(visible));
                saveTuning("tuning-clean.png");check("quiet_without_selection",main.pianoRoll.showsSourceWave()&&main.pianoRoll.diagnosticVirtualMarkerCount()==0);
                using Tool=PianoRollComponent::Tool;
                auto& time=main.toolBanks[4];auto& sub=main.toolPalette;
                const auto event=[&](juce::Component& c,juce::Point<int> p){return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(),p.toFloat(),juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier),1,0,0,0,0,&c,&c,juce::Time::getCurrentTime(),p.toFloat(),juce::Time::getCurrentTime(),1,false);};
                auto arrow=event(time,{time.getWidth()-4,time.getHeight()-4});time.mouseDown(arrow);time.mouseUp(arrow);
                sub.pointer({sub.box.getX()+10,sub.box.getY()+80},false);saveTuning("tools-time.png");check("time_menu_at_button",sub.isVisible()&&sub.owner==&time&&sub.box.getX()==time.getX()&&sub.box.getY()==time.getBottom());
                if(auto stream=dir.getChildFile("time-bank.png").createOutputStream())juce::PNGImageFormat().writeImageToStream(main.createComponentSnapshot({0,time.getY()-4,462,174},true,2.f),*stream);
                sub.mouseDown(event(sub,{sub.box.getX()+10,sub.box.getY()+48}));
                check("handle_from_palette",main.pianoRoll.currentTool()==Tool::timeHandle&&time.current==1&&time.getToggleState()&&!sub.isVisible());
                main.pianoRoll.keyPressed(juce::KeyPress(juce::KeyPress::F5Key));
                check("F5_follows_attack",main.pianoRoll.currentTool()==Tool::attackTiming&&time.current==2);
                main.toolBanks[1].invoke(1);check("modulation_from_bank",main.diagnosticTool()==Tool::modulation&&main.toolBanks[1].current==1);
                main.toolBanks[2].invoke(0);check("formant_from_bank",main.diagnosticTool()==Tool::formant);
                main.toolBanks[3].invoke(0);check("amplitude_from_bank",main.diagnosticTool()==Tool::amplitude);
                saveTuning("vocal-envelope.png");
                const auto oldOffset=editor.offset,oldZoom=editor.pps;
                editor.offset=.18;editor.pps=930;editor.updateScroll();
                const auto bridge=std::find_if(editor.blocks.begin(),editor.blocks.end(),[](auto& b){return b.transition&&b.in>.006&&b.out>0;});
                if(bridge!=editor.blocks.end())editor.choose(bridge->note);
                for(int n=0;n<300&&!editor.diagnosticWaveReady();++n)juce::Thread::sleep(5);
                if(auto stream=dir.getChildFile("vocal-splice.png").createOutputStream())juce::PNGImageFormat().writeImageToStream(editor.createComponentSnapshot(editor.getLocalBounds()),*stream);
                if(bridge!=editor.blocks.end()){
                    const auto old=*bridge;editor.inMs.setText("5",juce::sendNotificationSync);
                    check("splice_existing_field_edit",editor.current()&&std::abs(editor.current()->in-.005)<1.e-7&&editor.current()->out==old.out);
                    m.undo();m.dispatchPendingMessages();
                    check("splice_existing_field_undo",editor.current()&&editor.current()->in==old.in&&editor.current()->out==old.out);
                }
                editor.choose(sample.note);
                editor.offset=oldOffset;editor.pps=oldZoom;editor.updateScroll();
                main.toolBanks[3].invoke(2);check("breath_parameter_from_bank",main.expressionSlot==2&&main.toolBanks[3].getToggleState());
                main.toolBanks[0].invoke(0);time.mouseDown(event(time,{8,8}));time.mouseUp(event(time,{8,8}));
                check("short_click_recalls_attack",main.diagnosticTool()==Tool::attackTiming&&time.getToggleState());
                main.toolBanks[5].open();saveTuning("tools-separation.png");sub.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey));
                check("escape_dismisses_without_switch",!sub.isVisible()&&main.diagnosticTool()==Tool::attackTiming);
                main.toolBanks[0].invoke(0);check("toolbar_display_only",main.project.revisionNumber()==rev&&main.diagnosticTool()==Tool::note);
                auto& pitchGroup=main.toolBanks[1];pitchGroup.mouseDown(event(pitchGroup,{8,8}));
                const auto drag=event(pitchGroup,{12,pitchGroup.getHeight()+80});pitchGroup.mouseDrag(drag);pitchGroup.mouseUp(drag);
                check("press_drag_release_drift",!sub.isVisible()&&main.diagnosticTool()==Tool::drift&&pitchGroup.current==2);
                main.toolBanks[0].invoke(0);for(int i=0;i<3;++i){main.pianoRoll.keyPressed(juce::KeyPress(juce::KeyPress::F2Key));check("F2_pitch_cycle",pitchGroup.getToggleState()&&pitchGroup.current==i);}
                main.toolBanks[0].invoke(0);main.toolBanks[3].open();sub.pointer({sub.box.getX()+9,sub.box.getY()+15},false);saveTuning("tools-volume.png");sub.dismiss();
                if(auto stream=dir.getChildFile("toolbar.png").createOutputStream())juce::PNGImageFormat().writeImageToStream(main.createComponentSnapshot({0,time.getY()-4,540,174},true,2.f),*stream);
                const auto rollShot=[&]{return main.pianoRoll.createComponentSnapshot(visible,true,1.f,juce::SoftwareImageType{});};
                const auto beforeFrames=rollShot();main.menuItemSelected(614,3);const auto withFrames=rollShot();saveTuning("frames-on.png");
                check("frames_do_not_reveal_links",main.pianoRoll.usesCleanNotes()&&main.pianoRoll.showsIntendedNotes()&&!main.pianoRoll.diagnosticVirtualMarkerCount());
                main.menuItemSelected(614,3);const auto afterFrames=rollShot();saveTuning("frames-off.png");
                int changedPixels=0,residual=0;
                for(int y=0;y<beforeFrames.getHeight();++y)for(int x=0;x<beforeFrames.getWidth();++x){
                    changedPixels+=beforeFrames.getPixelAt(x,y)!=withFrames.getPixelAt(x,y);
                    residual+=beforeFrames.getPixelAt(x,y)!=afterFrames.getPixelAt(x,y);}
                std::cout<<"frame_pixels="<<changedPixels<<" residual="<<residual<<std::endl;
                check("frame_toggle_restores_pixels",changedPixels>0&&!main.pianoRoll.showsIntendedNotes()&&residual==0);
                for(int command:{601,602,604,606,607,613,615}){
                    main.menuItemSelected(command,3);const auto activeShot=rollShot();
                    const bool quiet=main.pianoRoll.usesCleanNotes()&&!main.pianoRoll.showsIntendedNotes()&&!main.pianoRoll.diagnosticVirtualMarkerCount();
                    main.menuItemSelected(command,3);const auto restored=rollShot();int changed=0,leftover=0;
                    for(int y=0;y<restored.getHeight();++y)for(int x=0;x<restored.getWidth();++x){
                        const auto p=beforeFrames.getPixelAt(x,y);changed+=activeShot.getPixelAt(x,y)!=p;leftover+=restored.getPixelAt(x,y)!=p;}
                    std::cout<<"layer="<<command<<" pixels="<<changed<<" residual="<<leftover<<std::endl;
                    check(("independent_layer_"+juce::String(command)).toRawUTF8(),quiet&&leftover==0);
                }
                main.menuItemSelected(43,3);saveTuning("tuning-hidden.png");main.menuItemSelected(43,3);
                check("waves_independent",main.pianoRoll.usesCleanNotes()&&main.pianoRoll.showsSourceWave()&&!main.pianoRoll.showsOriginalPitchLine()&&!main.pianoRoll.showsIntendedNotes());
                main.pianoRoll.setSelectedNoteIds({sample.note});saveTuning("tuning-link.png");check("links_keep_compact_click_targets",main.pianoRoll.diagnosticVirtualMarkerCount()>0&&main.pianoRoll.diagnosticVirtualMarkerBounds(0).getHeight()<=8.f);
                if(!main.pianoRoll.diagnosticVirtualMarkerCount())return false;
                const auto marker=main.pianoRoll.diagnosticVirtualMarkerBounds(0).getCentre();
                const auto click=juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(),marker,juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier),1,0,0,0,0,&main.pianoRoll,&main.pianoRoll,juce::Time::getCurrentTime(),marker,juce::Time::getCurrentTime(),1,false);
                main.pianoRoll.mouseDown(click);main.pianoRoll.mouseUp(click);check("compact_link_selects_group",main.pianoRoll.selectedNoteIds().size()>=2);
                main.pianoRoll.setSelectedNoteIds({sample.note});saveTuning("tuning-selection.png");main.pianoRoll.clearNoteSelection();
                main.menuItemSelected(616,3);saveTuning("tuning-detail.png");check("detail_toggle_restores_layers",!main.pianoRoll.usesCleanNotes()&&main.pianoRoll.showsOriginalPitchLine());
                main.menuItemSelected(616,3);check("view_switches_do_not_edit_song",main.project.revisionNumber()==rev&&main.pianoRoll.usesCleanNotes());
                main.diagnosticProject().resetDocument(seed);main.diagnosticProject().dispatchPendingMessages();
                editor.adjustEdge(false,.01);check("marked_edge_nudge",editor.current()&&std::abs(editor.current()->length-sample.length-.01)<1.e-6);
                editor.execute(17,0);check("seek_to_P",std::abs(engine.position()-sample.start-sample.p)<.00005);
                engine.setPosition(sample.start+sample.p+.01);editor.execute(16,0);check("aligned_to_P",editor.current()&&std::abs(editor.current()->start-sample.start-.01)<.00005);
                const auto saved=dir.getChildFile("edited-copy.hjpx");ProjectModel loaded;
                check("real_edits_save_reload",m.save(saved,err)&&loaded.load(saved,err));
                const auto data=loaded.snapshot();bool retained=false;
                for(const auto& tr:data.tracks)for(const auto& c:tr.clips)for(const auto& n:c.notes)if(n.id==sample.note)
                    retained=std::abs(c.startSeconds+n.startSeconds-sample.start-.01)<.00005&&std::abs(n.durationSeconds-sample.length-.01)<1.e-6&&std::abs(n.spliceFadeIn-sample.in-14./editor.pps)<1.e-6&&std::abs(n.spliceFadeOut-.022)<1.e-6;
                check("real_saved_clock_fades_groups",retained&&data.nativeVirtualGroups.size()==real.nativeVirtualGroups.size());
                engine.syncProject(data);const auto deadline=juce::Time::getMillisecondCounterHiRes()+75000.;
                while(engine.renderProgress()&&juce::Time::getMillisecondCounterHiRes()<deadline)juce::Thread::sleep(20);
                const auto excerpt=dir.getChildFile("edited-phrase.wav");
                check("real_edited_render",engine.exportWav(excerpt,err,lane.id,24.5,26.,options));
                std::unique_ptr<juce::AudioFormatReader> reader(fm.createReaderFor(excerpt));juce::AudioBuffer<float> segment(2,72000);segment.clear();
                if(reader)reader->read(&segment,0,72000,0,true,true);
                check("real_edited_phrase_audible",reader&&segment.getRMSLevel(0,26000,10800)>.0001f&&std::isfinite(segment.getMagnitude(0,72000)));
                editor.execute(12,0);
            }
            Palette::applyTheme("light",Palette::accent,Palette::accentLight,Palette::noteFill);editor.lookAndFeelChanged();
            const auto light=editor.createComponentSnapshot(editor.getLocalBounds());
            check("theme_tracks_palette",light.getPixelAt(738,25)==Palette::panel&&Palette::isLight());
            if(auto out=dir.getChildFile("light.png").createOutputStream())juce::PNGImageFormat().writeImageToStream(light,*out);
            break;
        }
    }
    engine.releaseResources();return ok;
}
}
