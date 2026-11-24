#pragma once
#include "../NativeCrossfade.h"
namespace hachi
{
inline bool runNativeCrossfadeHandleSmoke(const juce::File& folder)
{
    folder.createDirectory();bool ok=true;int checks=0;
    const auto check=[&](const char* name,bool pass){ok&=pass;++checks;std::cout<<name<<'='<<pass<<std::endl;};
    const auto near=[](double a,double b){return std::abs(a-b)<1.e-5;};
    juce::WavAudioFormat wav;
    const auto fixture=[&](const char* name,float level){auto file=folder.getChildFile(name);auto out=file.createOutputStream();if(!out)return juce::File{};
        out->setPosition(0);out->truncate();std::unique_ptr<juce::AudioFormatWriter> writer(wav.createWriterFor(out.release(),48000,1,24,{},0));
        juce::AudioBuffer<float> pcm(1,96000);for(int i=0;i<96000;++i)pcm.setSample(0,i,level);
        if(!writer||!writer->writeFromAudioSampleBuffer(pcm,0,96000))return juce::File{};return file;};
    const auto aFile=fixture("source-a.wav",.12f),bFile=fixture("source-b.wav",.24f);
    check("fixtures",aFile.existsAsFile()&&bFile.existsAsFile());
    const auto make=[&](const char* id,double start,const juce::File& source){ClipData c;c.id=id;c.startSeconds=start;c.durationSeconds=c.sourceDurationSeconds=2;c.sourceFile=source;
        NoteData n;n.id=juce::String(id)+"-note";n.durationSeconds=2;n.midiNote=n.sourceMidiCenter=57;n.sourcePitchMeasured=true;n.utauAutoPitchTransition=false;
        for(int i=0;i<=400;++i)n.contour.push_back({i*.005,0,0,true});bindNativeNoteSource(n,c);c.notes={n};return c;};
    TrackData track;track.id="native";track.pitchAlgorithm=PitchAlgorithm::world;track.allowNativeAudioOverlap=true;
    track.clips={make("A",1,aFile),make("B",2,bFile)};
    ProjectData data;data.tracks={track};ProjectModel model;model.resetDocument(data);
    auto plan=nativeCrossfadesFor(track);
    check("automatic_full_overlap",plan.size()==1&&near(plan[0].start,2)&&near(plan[0].end,3));if(plan.empty())return false;
    check("equal_power_default",near(std::pow(nativeCrossfadeGain(plan,"A",2.5),2)+std::pow(nativeCrossfadeGain(plan,"B",2.5),2),1));
    check("outside_overlap_unity",near(nativeCrossfadeGain(plan,"A",1.5),1)&&near(nativeCrossfadeGain(plan,"B",3.5),1));
    auto nested=track;nested.clips[1].startSeconds=1.2;nested.clips[1].audioDurationSeconds=.2;
    check("nested_layer_not_a_handoff",nativeCrossfadesFor(nested).empty());
    auto touching=track;touching.clips[1].startSeconds=3;check("touching_not_faded",nativeCrossfadesFor(touching).empty());
    auto muted=track;muted.clips[1].muted=true;check("muted_neighbor_does_not_attenuate",nativeCrossfadesFor(muted).empty());
    auto authored=track;authored.clips[1].notes[0].amplitudeEnvelope={{0,-60,true},{1,0,true},{2,0,true}};
    check("legacy_authored_fade_not_doubled",nativeCrossfadesFor(authored).empty());
    for(auto algorithm:{PitchAlgorithm::utau}){auto foreign=track;foreign.pitchAlgorithm=algorithm;check("utau_unchanged",nativeCrossfadesFor(foreign).empty());}
    auto ds=track;ds.trackType=TrackType::diffSinger;check("ds_unchanged",nativeCrossfadesFor(ds).empty());
    auto pads=track;pads.clips[0].audioDurationSeconds=.5;check("empty_region_padding_not_faded",nativeCrossfadesFor(pads).empty());
    I18n strings;PianoRollComponent roll(model,strings);roll.setFocusedTrack("native");roll.setFocusedClip("A");roll.setPixelsPerSecond(250);roll.setRowHeight(24);roll.setSize(1300,roll.getHeight());roll.setShowNativeWaveforms(true);
    const auto refresh=[&]{model.dispatchPendingMessages();roll.diagnosticRefresh();};
    const auto picture=[&](const char* name){const auto y=static_cast<int>(roll.diagnosticYForMidi(57));auto image=roll.createComponentSnapshot({0,y-100,1250,240});
        if(auto out=folder.getChildFile(name).createOutputStream()){out->setPosition(0);out->truncate();juce::PNGImageFormat().writeImageToStream(image,*out);}return roll.diagnosticNativeCrossfadeHandle();};
    refresh();auto box=picture("default.png");check("one_upper_right_handle",!box.isEmpty()&&roll.diagnosticNativeCrossfadeHandle(1).isEmpty());
    const auto mouse=[&](juce::Point<float> p,juce::Point<float> down){return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(),p,
        juce::ModifierKeys::leftButtonModifier,0,0,0,0,0,&roll,&roll,juce::Time::getCurrentTime(),down,juce::Time::getCurrentTime(),1,p!=down);};
    const auto initial=model.contentFingerprint();const auto down=box.getCentre(),up=down.translated(0,-25);const auto revision=model.revisionNumber();
    roll.mouseDown(mouse(down,down));roll.mouseDrag(mouse(up,down));picture("drag-preview.png");check("drag_preview_does_not_write",model.revisionNumber()==revision);
    roll.mouseUp(mouse(up,down));refresh();
    auto current=nativeCrossfadesFor(model.snapshot().tracks[0]);check("real_drag_adjusts_linked_pair",!current.empty()&&current[0].setting.inPower<.5&&current[0].setting.inPower==current[0].setting.outPower);
    check("one_undo_restores_pair",model.undo()&&model.contentFingerprint()==initial);check("redo_restores_pair",model.redo());refresh();
    box=picture("edited.png");const auto beforeCancel=model.contentFingerprint();const auto anchor=box.getCentre();
    roll.mouseDown(mouse(anchor,anchor));roll.mouseDrag(mouse(anchor.translated(0,40),anchor));roll.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey));roll.mouseUp(mouse(anchor.translated(0,40),anchor));
    check("escape_cancels",model.contentFingerprint()==beforeCancel);
    auto setting=plan[0].setting;setting.inPower=setting.outPower=1;
    check("stale_commit_rejected",!model.setNativeCrossfade("native",setting,model.revisionNumber()+1));
    check("linear_commit",model.setNativeCrossfade("native",setting,model.revisionNumber()));refresh();picture("linear.png");
    current=nativeCrossfadesFor(model.snapshot().tracks[0]);check("linear_display_evaluator",near(nativeCrossfadeGain(current,"A",2.25),.75)&&near(nativeCrossfadeGain(current,"B",2.25),.25));
    juce::String error;ProjectModel reopened;
    check("save_reopen",model.save(folder.getChildFile("crossfade.hjpx"),error)&&reopened.load(folder.getChildFile("crossfade.hjpx"),error)
        &&reopened.snapshot().tracks[0].nativeCrossfades==model.snapshot().tracks[0].nativeCrossfades);
    const auto linearData=model.snapshot();setting.linked=false;setting.inPower=.25;setting.outPower=2;
    model.setNativeCrossfade("native",setting,model.revisionNumber());refresh();picture("independent.png");check("independent_has_two_handles",!roll.diagnosticNativeCrossfadeHandle(1).isEmpty());
    // Full mixer/export validation, not merely checking request metadata.
    AudioEngine engine;engine.prepareToPlay(256,48000);WavExportOptions options;options.sampleRate=48000;options.channels=2;options.bitDepth=32;
    juce::AudioFormatManager formats;formats.registerBasicFormats();
    const auto render=[&](const ProjectData& d,const char* name){engine.syncProject(d);for(int i=0;i<1200&&engine.renderProgress();++i)juce::Thread::sleep(10);
        juce::AudioBuffer<float> pcm;if(!engine.hasCurrentRenderedAudio()||!engine.exportWav(folder.getChildFile(name),error,"native",1,4,options))return pcm;
        std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(folder.getChildFile(name)));if(reader){pcm.setSize(2,static_cast<int>(reader->lengthInSamples));reader->read(&pcm,0,pcm.getNumSamples(),0,true,true);}return pcm;};
    auto onlyA=data;onlyA.tracks[0].clips.resize(1);auto onlyB=data;onlyB.tracks[0].clips.erase(onlyB.tracks[0].clips.begin());
    const auto a=render(onlyA,"a.wav"),b=render(onlyB,"b.wav"),linear=render(linearData,"linear.wav"),power=render(data,"equal-power.wav");
    check("all_audio_exports",a.getNumSamples()>60000&&b.getNumSamples()>20000&&linear.getNumSamples()>90000&&power.getNumSamples()>90000);
    if(a.getNumSamples()>60000&&b.getNumSamples()>20000&&linear.getNumSamples()>90000&&power.getNumSamples()>90000)
    {
        // The requested export start is 1 second for every file; B retains
        // its leading silence. Compare identical absolute sample positions.
        float linearError=0,powerError=0;
        for(int i=48010;i<95990;++i){const auto u=(i-48000)/48000.;const auto av=a.getSample(0,i),bv=b.getSample(0,i);
            linearError=std::max(linearError,std::abs(linear.getSample(0,i)-float(av*(1-u)+bv*u)));
            powerError=std::max(powerError,std::abs(power.getSample(0,i)-float(av*std::sqrt(1-u)+bv*std::sqrt(u))));}
        check("linear_pcm_matches_drawn_curves",linearError<1.e-5f);check("default_pcm_matches_drawn_curves",powerError<1.e-5f);
        std::cout<<"linear_error="<<linearError<<";power_error="<<powerError<<std::endl;
        for(int mode=0;mode<4;++mode)
        {
            auto variant=linearData;auto& s=variant.tracks[0].nativeCrossfades[0];
            if(mode==0){s.linked=false;s.inPower=.25;s.outPower=2;}
            if(mode==1)s.cosine=true;
            if(mode==2)s.enabled=false;
            if(mode==3)variant.tracks[0].smoothOverlaps=true;
            const auto mixed=render(variant,(juce::String("mode-")+juce::String(mode)+".wav").toRawUTF8());
            float difference=0;bool valid=mixed.getNumSamples()>95990;
            if(valid)for(int i=48010;i<95990;++i)
            {
                const auto u=(i-48000)/48000.;double incoming=u,outgoing=1-u;
                if(mode==0){incoming=std::pow(u,.25);outgoing=std::pow(1-u,2);}
                if(mode==1){incoming=.5-.5*std::cos(juce::MathConstants<double>::pi*u);outgoing=1-incoming;}
                if(mode==2)incoming=outgoing=1;
                difference=std::max(difference,std::abs(mixed.getSample(0,i)-float(a.getSample(0,i)*outgoing+b.getSample(0,i)*incoming)));
            }
            check(mode==0?"independent_pcm":mode==1?"cosine_pcm":mode==2?"disabled_pcm":"legacy_smoothing_not_doubled",valid&&difference<1.e-5f);
        }
        // Return to linear after the other modes: cached audio must not keep
        // the previous mixer curve. Live transport uses the export evaluator.
        engine.syncProject(linearData);engine.setPosition(2.4);engine.play();
        juce::AudioBuffer<float> live(2,256);engine.getNextAudioBlock({&live,0,256});engine.stop();
        float liveError=0;for(int i=0;i<256;++i)liveError=std::max(liveError,std::abs(live.getSample(0,i)-linear.getSample(0,67200+i)));
        check("mode_switch_live_playback_matches_export",liveError<1.e-5f);
    }
    model.resetDocument(data);juce::String groupError;
    check("virtual_group_enable",model.setNativeVirtualConnection({"A-note","B-note"},true,groupError));refresh();
    auto virtualTrack=model.snapshot().tracks[0];
    check("group_not_faded_again_by_mixer",nativeCrossfadesFor(virtualTrack).empty());
    auto groupPlans=nativeCrossfadesForEditing(virtualTrack);
    check("virtual_handover_available",groupPlans.size()==1&&groupPlans[0].virtualGroup);
    box=picture("virtual-default.png");check("virtual_handle_visible",!box.isEmpty());
    NativeVirtualConnectionPlan virtualPlan;
    check("virtual_default_plan",planNativeVirtualConnection(virtualTrack,{"A-note","B-note"},virtualPlan,groupError,NativeVirtualResolveMode::retainedConnection));
    check("virtual_default_preserved",near(nativeVirtualMemberContribution(virtualPlan,0,2.25),.84375)&&near(nativeVirtualMemberContribution(virtualPlan,1,2.25),.15625));
    if(!box.isEmpty()){
        const auto p=box.getCentre(),drag=p.translated(0,-25);const auto fingerprint=model.contentFingerprint();
        roll.mouseDown(mouse(p,p));roll.mouseDrag(mouse(drag,p));roll.mouseUp(mouse(drag,p));refresh();
        check("virtual_real_handle_commit",model.contentFingerprint()!=fingerprint&&!model.snapshot().tracks[0].nativeCrossfades.empty());
        check("virtual_handle_undo",model.undo()&&model.contentFingerprint()==fingerprint);refresh();
    }
    if(!groupPlans.empty()){
        auto setting=groupPlans[0].setting;setting.smoothstep=false;setting.cosine=false;setting.inPower=setting.outPower=1.;
        check("virtual_linear_commit",model.setNativeCrossfade("native",setting,model.revisionNumber()));refresh();picture("virtual-linear.png");
        virtualTrack=model.snapshot().tracks[0];planNativeVirtualConnection(virtualTrack,{"A-note","B-note"},virtualPlan,groupError,NativeVirtualResolveMode::retainedConnection);
        check("virtual_linear_display_equals_audio",near(nativeVirtualMemberContribution(virtualPlan,1,2.25),nativeCrossfadeCurve(.25,1,false)));
        setting.inPower=setting.outPower=.5;model.setNativeCrossfade("native",setting,model.revisionNumber());
        virtualTrack=model.snapshot().tracks[0];planNativeVirtualConnection(virtualTrack,{"A-note","B-note"},virtualPlan,groupError,NativeVirtualResolveMode::retainedConnection);
        check("virtual_equal_power_not_normalized_away",near(nativeVirtualMemberContribution(virtualPlan,0,2.5),std::sqrt(.5))&&near(nativeVirtualMemberContribution(virtualPlan,1,2.5),std::sqrt(.5)));
        setting.enabled=false;model.setNativeCrossfade("native",setting,model.revisionNumber());
        virtualTrack=model.snapshot().tracks[0];planNativeVirtualConnection(virtualTrack,{"A-note","B-note"},virtualPlan,groupError,NativeVirtualResolveMode::retainedConnection);
        check("virtual_disable_unity_weights",near(nativeVirtualMemberContribution(virtualPlan,0,2.5),1)&&near(nativeVirtualMemberContribution(virtualPlan,1,2.5),1));
    }
    engine.releaseResources();std::cout<<"native_crossfade_handle_ok="<<ok<<";checks="<<checks<<std::endl;return ok;
}
}
