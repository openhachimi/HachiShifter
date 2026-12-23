#pragma once
#include "../AdvancedEnvelopePanel.h"
#include "../NativeAudioTrim.h"
#include "../NativeAudioOverlap.h"
namespace hachi
{
inline bool MainComponent::diagnosticNativeEnvelope(const juce::File& folder)
{
    folder.createDirectory();stopTimer();bool ok=true;juce::Array<juce::var> checks;
    const auto check=[&](const char* name,bool passed){ok&=passed;auto* o=new juce::DynamicObject();o->setProperty("name",name);o->setProperty("passed",passed);checks.add(juce::var(o));std::cout<<name<<'='<<passed<<std::endl;};
    const auto near=[](double a,double b){return std::abs(a-b)<2.e-4;};
    juce::AudioBuffer<float> source(1,48000);for(int i=0;i<48000;++i)source.setSample(0,i,.2f*(float)std::sin(juce::MathConstants<double>::twoPi*220*i/48000));
    const auto file=folder.getChildFile("source.wav");{auto out=file.createOutputStream();if(out){out->setPosition(0);out->truncate();}juce::WavAudioFormat wav;std::unique_ptr<juce::AudioFormatWriter> writer(wav.createWriterFor(out.release(),48000,1,24,{},0));check("native_envelope_source_written",writer&&writer->writeFromAudioSampleBuffer(source,0,48000));}
    ClipData clip;clip.id="native-clip";clip.startSeconds=0;clip.durationSeconds=clip.sourceDurationSeconds=1;clip.sourceFile=file;
    NoteData note;note.id="native-note";note.label="audio";note.durationSeconds=1;note.sourceMidiCenter=note.midiNote=57;note.sourcePitchMeasured=true;note.utauAutoPitchTransition=false;
    for(int i=0;i<=200;++i)note.contour.push_back({i*.005,0,0,true});bindNativeNoteSource(note,clip);clip.notes={note};
    TrackData track;track.id="native-track";track.pitchAlgorithm=PitchAlgorithm::nsfHifigan;track.nativeNsfAudio=true;track.compose=true;track.normalizeVolume=false;track.clips={clip};
    ProjectData data;data.tracks={track};ProjectModel model;model.resetDocument(data);
    auto settings=backend::NativeEnvelopeSettings{};check("native_envelope_default_unity",settings.mode==0&&near(backend::nativeEnvelopeGain(settings,0,1),1)&&near(backend::nativeEnvelopeGain(settings,1,1),1));
    const auto originalRequest=AudioEngine::diagnosticNativeRequest(clip,track);
    check("native_default_request_unity",std::all_of(originalRequest.noteGain.begin(),originalRequest.noteGain.end(),[](float g){return g==1;}));
    check("native_default_source_preserved",backend::canPreserveNativeSource(originalRequest,48000,48000,48000));
    settings.mode=2;settings.shape.startGain=.2;settings.shape.endGain=.3;settings.shape.knots={{.3,1,true},{.7,.4,false}};settings.shape.knots[0].bezier={.1,.6,.7,.95};
    const auto before=model.contentFingerprint();check("native_envelope_apply",model.setNotesNativeEnvelope({note.id},settings));
    check("native_envelope_undo",model.undo()&&model.contentFingerprint()==before);model.redo();
    auto edited=model.snapshot();const auto& editedClip=edited.tracks[0].clips[0];
    const auto request=AudioEngine::diagnosticNativeRequest(editedClip,edited.tracks[0]);
    check("native_gain_request_uses_envelope",near(request.noteGain[80],backend::nativeEnvelopeGain(settings,.4,1)));
    check("native_envelope_does_not_force_vocoder",backend::canPreserveNativeSource(request,48000,48000,48000));
    check("native_envelope_cache_changes",AudioEngine::utauNoteRenderHash(note)!=AudioEngine::utauNoteRenderHash(editedClip.notes[0]));
    juce::String error;check("native_envelope_project_saved",model.save(folder.getChildFile("native-envelope.hjpx"),error));ProjectModel loaded;
    check("native_envelope_project_reopens",loaded.load(folder.getChildFile("native-envelope.hjpx"),error)&&loaded.snapshot().tracks[0].clips[0].notes[0].nativeEnvelope==settings);
    auto invalid=settings;invalid.shape.knots[0].gain=3;const auto validBefore=model.contentFingerprint();check("native_invalid_parameters_rejected",!model.setNotesNativeEnvelope({note.id},invalid)&&model.contentFingerprint()==validBefore);
    const auto splitId=model.splitNote(note.id,.43);const auto split=model.snapshot().tracks[0].clips[0];bool sliced=splitId.isNotEmpty()&&split.notes.size()==2;
    for(const auto& n:split.notes)for(int i=0;i<=40;++i){const auto t=n.durationSeconds*i/40.;sliced&=n.nativeEnvelope.valid()&&near(backend::nativeEnvelopeGain(n.nativeEnvelope,t,n.durationSeconds),backend::nativeEnvelopeGain(settings,n.startSeconds+t,1));}
    check("native_split_keeps_cubic_shape",sliced);model.resetDocument(edited);
    check("native_trim_applies",model.trimNativeNoteEdge(note.id,.271,true));const auto trimmed=model.snapshot().tracks[0].clips[0];const auto tn=trimmed.notes[0];bool trimMatches=tn.nativeEnvelope.valid();
    for(int i=0;i<=40;++i){const auto t=tn.durationSeconds*i/40.;trimMatches&=near(backend::nativeEnvelopeGain(tn.nativeEnvelope,t,tn.durationSeconds),backend::nativeEnvelopeGain(settings,.271+t,1));}
    check("native_trim_keeps_cubic_shape",trimMatches);
    const auto cropped=cropNativeAudioHead(editedClip,.271);bool overlapMatches=cropped&&cropped->notes.size()==1;
    if(overlapMatches)for(int i=0;i<=40;++i){const auto& n=cropped->notes[0];const auto t=n.durationSeconds*i/40.;overlapMatches&=n.nativeEnvelope.valid()&&near(backend::nativeEnvelopeGain(n.nativeEnvelope,t,n.durationSeconds),backend::nativeEnvelopeGain(settings,.271+t,1));}
    check("native_overlap_crop_keeps_cubic_shape",overlapMatches);
    auto stretched=editedClip;stretched.durationSeconds=2;stretched.notes[0].durationSeconds=2;
    check("native_envelope_follows_stretch",near(backend::nativeEnvelopeGain(stretched.notes[0].nativeEnvelope,.8,2),backend::nativeEnvelopeGain(settings,.4,1)));
    project.resetDocument(edited);project.dispatchPendingMessages();diagnosticSelectTrack(track.id);pianoRoll.setFocusedClip(clip.id);pianoRoll.setSelectedNoteIds({note.id});pianoRoll.diagnosticRefresh();refreshProjectControls();setSize(1600,1000);
    check("native_envelope_action_reachable",advancedEnvelopeButton.isVisible()&&moreActionsButton.isVisible()&&std::find(overflowComponents.begin(),overflowComponents.end(),&advancedEnvelopeButton)!=overflowComponents.end());
    const auto picture=pianoRoll.diagnosticTailFadePicture(note.id);
    check("native_editor_preview_matches_audio",near(backend::envelopeGainFromDb(PianoRollComponent::diagnosticAmplitudeDbAt(picture,.4)),backend::nativeEnvelopeGain(settings,.4,1)));
    showAdvancedEnvelopeMenu();auto* window=dynamic_cast<juce::DialogWindow*>(juce::ModalComponentManager::getInstance()->getModalComponent(0));
    auto* panel=window?dynamic_cast<AdvancedEnvelopePanel*>(window->getContentComponent()):nullptr;check("native_editor_dialog_opens",panel!=nullptr);
    if(panel)
    {
        const auto prior=project.contentFingerprint();panel->diagnosticSegment(1,true);panel->diagnosticCurveControl(1,40);
        check("native_editor_is_draft",project.contentFingerprint()==prior);panel->setSize(740,660);check("native_editor_controls_fit",panel->diagnosticControlsFit());
        {auto out=folder.getChildFile("native-envelope-panel.png").createOutputStream();juce::PNGImageFormat png;check("native_editor_snapshot",out&&png.writeImageToStream(panel->createComponentSnapshot(panel->getLocalBounds(),true,1.5f),*out));}
        panel->diagnosticApply();check("native_editor_apply_changes_only_native_settings",near(project.snapshot().tracks[0].clips[0].notes[0].nativeEnvelope.shape.knots[0].bezier.control1Progress,.4)&&project.snapshot().tracks[0].clips[0].notes[0].utauTailFadeMode==0);
        window->exitModalState(0);
    }
    project.resetDocument(data);project.dispatchPendingMessages();diagnosticSelectTrack(track.id);pianoRoll.diagnosticRefresh();pianoRoll.setFocusedClip(clip.id);pianoRoll.setSelectedNoteIds({note.id});refreshProjectControls();
    closeEnvelopeLanes();const auto unchanged=project.contentFingerprint();advancedEnvelopeButton.onClick();
    auto* detailedWindow=dynamic_cast<juce::DialogWindow*>(juce::ModalComponentManager::getInstance()->getModalComponent(0));
    check("native_advanced_button_opens_precise_shape_editor",detailedWindow
        &&dynamic_cast<AdvancedEnvelopePanel*>(detailedWindow->getContentComponent())!=nullptr
        &&advancedEnvelopeButton.getComponentID()=="native-envelope-editor"&&advancedEnvelopeButton.getButtonText().isNotEmpty());
    if(detailedWindow)detailedWindow->exitModalState(0);
    if(pianoRoll.onOpenNativeEnvelope)pianoRoll.onOpenNativeEnvelope();refreshProjectControls();
    check("native_loudness_context_opens_lane",openEnvelopeLane()==EnvelopeLane::amplitude&&!advancedEnvelopeButton.getToggleState());
    {auto out=folder.getChildFile("native-loudness-button.png").createOutputStream();if(out){out->setPosition(0);out->truncate();juce::PNGImageFormat().writeImageToStream(toolBanks[3].createComponentSnapshot(toolBanks[3].getLocalBounds(),true,3.f),*out);}}
    check("opening_loudness_does_not_edit_audio",project.contentFingerprint()==unchanged);
    setEnvelopeLane(EnvelopeLane::none);check("native_loudness_context_closes_lane",openEnvelopeLane()==EnvelopeLane::none);
    auto laneData=data;auto second=clip;second.id="second-clip";second.startSeconds=1.5;second.notes[0].id="second-note";second.durationSeconds=second.sourceDurationSeconds=second.notes[0].durationSeconds=.5;
    bindNativeNoteSource(second.notes[0],second);laneData.tracks[0].clips.push_back(second);
    ProjectModel laneModel;laneModel.resetDocument(laneData);I18n laneStrings;PianoRollComponent roll(laneModel,laneStrings);
    roll.setFocusedTrack(track.id);roll.setFocusedClip(clip.id);roll.setSize(1200,600);roll.setPixelsPerSecond(400);roll.setTool(PianoRollComponent::Tool::amplitude);roll.diagnosticRefresh();
    const auto refresh=[&]{laneModel.dispatchPendingMessages();roll.diagnosticRefresh();};
    const auto event=[&](juce::Point<float> at,juce::Point<float> down,bool right=false){return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(),at,juce::ModifierKeys(right?juce::ModifierKeys::rightButtonModifier:juce::ModifierKeys::leftButtonModifier),0,0,0,0,0,&roll,&roll,juce::Time::getCurrentTime(),down,juce::Time::getCurrentTime(),1,at!=down);};
    const auto y=roll.diagnosticAmplitudeLaneY(0);const juce::Point<float> middle(58+400*.5f,y);
    roll.mouseDoubleClick(event(middle,middle));refresh();
    check("native_lane_double_click_adds_point",laneModel.snapshot().tracks[0].clips[0].notes[0].amplitudeEnvelope.size()==3);
    const auto half=roll.diagnosticAmplitudeLaneY(-6.0206f);const juce::Point<float> lowered(middle.x,half);
    roll.mouseDown(event(middle,middle));roll.mouseDrag(event(lowered,middle));roll.mouseUp(event(lowered,middle));refresh();
    const auto shaped=laneModel.snapshot().tracks[0].clips[0].notes[0];
    check("native_lane_drag_changes_loudness",shaped.amplitudeEnvelope.size()==3&&near(backend::envelopeGainFromDb(shaped.amplitudeEnvelope[1].gainDb),.5));
    check("native_lane_edits_base_not_advanced",shaped.nativeEnvelope.mode==0&&near(AudioEngine::diagnosticNativeRequest(laneModel.snapshot().tracks[0].clips[0],track).noteGain[100],.5));
    const auto laneEdited=laneModel.snapshot();const auto laneFingerprint=laneModel.contentFingerprint();check("native_lane_undo_redo",laneModel.undo()&&laneModel.redo()&&laneModel.contentFingerprint()==laneFingerprint);refresh();
    roll.mouseDown(event(lowered,lowered,true));refresh();check("native_lane_right_click_deletes_point",laneModel.snapshot().tracks[0].clips[0].notes[0].amplitudeEnvelope.size()==2);
    const juce::Point<float> secondMiddle(58+400*1.75f,y);roll.mouseDoubleClick(event(secondMiddle,secondMiddle));refresh();
    check("native_lane_edits_other_visible_region",laneModel.snapshot().tracks[0].clips[1].notes[0].amplitudeEnvelope.size()==3);
    roll.setSelectedNoteIds({note.id,"second-note"});roll.mouseDoubleClick(event(middle,middle));refresh();
    check("native_lane_multiselect_maps_duration",laneModel.snapshot().tracks[0].clips[0].notes[0].amplitudeEnvelope.size()==3&&laneModel.snapshot().tracks[0].clips[1].notes[0].amplitudeEnvelope.size()==3&&near(laneModel.snapshot().tracks[0].clips[1].notes[0].amplitudeEnvelope[1].timeSeconds,.25));
    laneModel.resetDocument(laneEdited);refresh();
    {auto out=folder.getChildFile("native-loudness-lane.png").createOutputStream();if(out){out->setPosition(0);out->truncate();}juce::PNGImageFormat png;check("native_loudness_lane_snapshot",out&&png.writeImageToStream(roll.createComponentSnapshot(roll.getLocalBounds()),*out));}
    auto rising=settings;rising.mode=1;rising.shape.mixed=false;rising.shape.startGain=0;rising.shape.endGain=1;
    AdvancedEnvelopePanel nativePreset({{note.id,"audio",{0,1},{{0,0,true},{1,0,true}}, {}}},1,1,rising.shape,false,folder.getChildFile("native-presets-"+juce::Uuid().toString()+".json"),true);
    check("native_linear_fade_in_allowed",nativePreset.values().valid()&&near(backend::tailFadeGain(1,.5,0,1,nativePreset.values()),.5));
    check("native_envelope_preset_saved",nativePreset.diagnosticSavePreset("Native fade in"));nativePreset.setValues(0,backend::NativeEnvelopeSettings{}.shape);nativePreset.diagnosticPreset(100);
    check("native_envelope_preset_recalled",nativePreset.mode()==1&&nativePreset.values()==rising.shape);
    auto utau=data;utau.tracks[0].pitchAlgorithm=PitchAlgorithm::utau;model.resetDocument(utau);check("utau_not_changed_by_native_action",!model.setNotesNativeEnvelope({note.id},settings));
    AudioEngine engine(false);engine.prepareToPlay(256,48000);WavExportOptions options;options.sampleRate=48000;options.channels=2;options.bitDepth=32;
    const auto render=[&](const ProjectData& d,const char* name){engine.syncProject(d);for(int i=0;i<1500&&engine.renderProgress();++i)juce::Thread::sleep(10);return engine.hasCurrentRenderedAudio()&&engine.exportWav(folder.getChildFile(name),error,track.id,0,1,options);};
    check("native_envelope_wav_exports",render(data,"original.wav")&&render(edited,"edited.wav"));
    juce::AudioFormatManager formats;formats.registerBasicFormats();std::unique_ptr<juce::AudioFormatReader> a(formats.createReaderFor(folder.getChildFile("original.wav"))),b(formats.createReaderFor(folder.getChildFile("edited.wav")));
    bool levels=a&&b;double energy=0,diff=0;if(levels){juce::AudioBuffer<float> x(2,48000),y(2,48000);a->read(&x,0,48000,0,true,true);b->read(&y,0,48000,0,true,true);
        for(int i=480;i<47520;++i){const auto expected=x.getSample(0,i)*backend::nativeEnvelopeGain(settings,i/48000.,1);const auto e=expected-y.getSample(0,i);diff+=e*e;energy+=expected*expected;}levels=energy>1&&diff/energy<2.e-4;}
    check("native_export_gain_matches_bezier",levels);engine.releaseResources();
    {
        auto normal=data;normal.tracks.front().normalizeVolume=true;
        engine.prepareToPlay(256,48000);
        const auto okFile=render(normal,"normalized.wav");
        const auto scale=nativeLevelGain(clip,false);
        std::unique_ptr<juce::AudioFormatReader> read(formats.createReaderFor(folder.getChildFile("normalized.wav")));
        juce::AudioBuffer<float> dry(2,48000),wet(2,48000);dry.clear();wet.clear();
        if(a&&read){a->read(&dry,0,48000,0,true,true);read->read(&wet,0,48000,0,true,true);}
        bool exact=okFile&&a&&read&&scale>.5&&scale<.9&&wet.getMagnitude(0,48000)>.01;
        for(int i=480;i<47520;++i)exact&=std::abs(wet.getSample(0,i)-dry.getSample(0,i)*scale)<.00002;
        check("native_N_once_in_pcm_not_in_decoder",exact&&!AudioEngine::diagnosticNativeRequest(clip,normal.tracks[0]).normalizeVolume);
        const auto shown=vocal::picture(clip,note,{{-30,0,true},{30,0,true}},nativeNoteVisualSpan(note,clip),nullptr,0,scale);
        check("native_N_picture_crop_and_gain",near(shown.points.front().timeSeconds,0)&&near(shown.points.back().timeSeconds,1)&&near(backend::envelopeGainFromDb(shown.points[0].gainDb),scale));
        auto vc=clip;vc.id="bridge";vc.startSeconds=.96;vc.durationSeconds=.1;vc.notes[0].durationSeconds=.1;vc.notes[0].id="v";vc.notes[0].pronunciationKind=PronunciationKind::transition;
        auto right=clip;right.id="right";right.startSeconds=1.03;right.notes[0].id="right-n";
        auto trio=track;trio.clips={clip,vc,right};auto ramps=vocal::automatic(trio,{});
        auto l=clip;vocal::applyAutomatic(l,ramps);vocal::applyAutomatic(vc,ramps);vocal::applyAutomatic(right,ramps);
        bool pair=ramps.size()==3&&near(vc.fadeInSeconds,.04)&&near(vc.fadeOutSeconds,.03);
        for(int k=0;k<=100;++k){const auto u=k*.01;pair&=near(vocal::clipEdges(l,.96+.04*u)+vocal::clipEdges(vc,.04*u),1)&&near(vocal::clipEdges(vc,.07+.03*u)+vocal::clipEdges(right,.03*u),1);}
        check("unlinked_vc_two_complementary_windows",pair&&vocal::automatic(trio,{"v"}).empty());
        engine.releaseResources();
    }
    engine.prepareToPlay(256,48000);check("native_loudness_lane_wav_exports",render(laneEdited,"loudness.wav"));
    std::unique_ptr<juce::AudioFormatReader> loudness(formats.createReaderFor(folder.getChildFile("loudness.wav")));bool laneLevels=a&&loudness;energy=diff=0;
    if(laneLevels){juce::AudioBuffer<float> x(2,48000),yBuffer(2,48000);a->read(&x,0,48000,0,true,true);loudness->read(&yBuffer,0,48000,0,true,true);
        // These two owners share the recording's envelope: the next unity
        // endpoint is the second note's end (2.0 s), not the 1.0 s cut.
        for(int i=480;i<47520;++i){const auto t=i/48000.;const auto expected=x.getSample(0,i)*(t<.5?1-t:.5+(t-.5)/3.);const auto e=expected-yBuffer.getSample(0,i);diff+=e*e;energy+=expected*expected;}laneLevels=energy>1&&diff/energy<2.e-4;}
    check("native_loudness_lane_export_matches_points",laneLevels);engine.releaseResources();
    auto soloLane=laneEdited;soloLane.tracks.front().clips.resize(1);engine.prepareToPlay(256,48000);
    auto& local=soloLane.tracks[0].clips[0].notes[0];
    check("shared_cut_stores_audible_endpoint",local.amplitudeEnvelope.size()==3&&near(backend::envelopeGainFromDb(local.amplitudeEnvelope.back().gainDb),2./3.));
    // A detached slice keeps its measured boundary until explicitly edited.
    local.nativeLocalEnvelope=true;local.amplitudeEnvelope={{0,0,true},{.5f,-6.0206f,true},{1,0,true}};
    bool solo=render(soloLane,"isolated.wav");std::unique_ptr<juce::AudioFormatReader> isolated(formats.createReaderFor(folder.getChildFile("isolated.wav")));
    if(solo&&isolated&&a){juce::AudioBuffer<float> x(2,48000),y(2,48000);a->read(&x,0,48000,0,true,true);isolated->read(&y,0,48000,0,true,true);energy=diff=0;
        for(int i=480;i<47520;++i){const auto t=i/48000.;const auto expected=x.getSample(0,i)*(t<.5?1-t:t);const auto e=expected-y.getSample(0,i);diff+=e*e;energy+=expected*expected;}solo=energy>1&&diff/energy<2.e-4;}else solo=false;
    check("isolated_envelope_returns_to_unity",solo);engine.releaseResources();
    // A valid all-zero native render must not be discarded in favour of the dry
    // recording. Round-trip a non-unity gain through two actual WAV exports.
    {
        ProjectModel mute;
        mute.resetDocument(data);
        mute.setNoteGain(note.id, .42f);
        check("native_body_mute_commits", mute.toggleNativeNoteAmplitudeMute(note.id));
        engine.prepareToPlay(256,48000);
        engine.syncProject(mute.snapshot());
        for (int i=0;i<1500&&engine.renderProgress();++i) juce::Thread::sleep(10);
        const auto mutedFile = folder.getChildFile("note-muted.wav");
        const bool exported = engine.exportWav(mutedFile,error,track.id,0,1,options);
        std::unique_ptr<juce::AudioFormatReader> silent(formats.createReaderFor(mutedFile));
        juce::AudioBuffer<float> pcm(2,48000);
        check("native_body_mute_exports_zero_not_dry_pcm", exported && silent
            && silent->lengthInSamples==48000 && silent->read(&pcm,0,48000,0,true,true)
            && pcm.getMagnitude(0,48000)==0.f);
        check("native_body_mute_restores", mute.toggleNativeNoteAmplitudeMute(note.id)
            && render(mute.snapshot(),"note-restored.wav"));
        std::unique_ptr<juce::AudioFormatReader> restored(formats.createReaderFor(folder.getChildFile("note-restored.wav")));
        bool restoredMatches = a && restored && a->read(&pcm,0,48000,0,true,true);
        if (restoredMatches)
        {
            juce::AudioBuffer<float> out(2,48000);
            restoredMatches = restored->read(&out,0,48000,0,true,true) && pcm.getMagnitude(0,48000)>.1f;
            for (int i=480; i<47520 && restoredMatches; ++i)
                restoredMatches = near(out.getSample(0,i),.42f*pcm.getSample(0,i));
        }
        check("native_body_mute_restore_reaches_pcm", restoredMatches);
        engine.releaseResources();
    }
    auto* report=new juce::DynamicObject();report->setProperty("passed",ok);report->setProperty("checks",checks);folder.getChildFile("report.json").replaceWithText(juce::JSON::toString(juce::var(report),false));return ok;
}
}
