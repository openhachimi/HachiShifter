#pragma once
#include "../NativeTimeHandles.h"
#include "../backend/WcsNeural.h"
namespace hachi
{
inline bool runTimeHandlesSmoke(const juce::File& dir,const juce::String& fixture,bool mld5Only=false)
{
    dir.createDirectory();bool ok=true;juce::String error;
    const auto check=[&](juce::String name,bool passed){std::cout<<name<<"="<<passed<<" "<<error<<std::endl;ok&=passed;error.clear();};
    const auto near=[](double a,double b){return std::abs(a-b)<1.e-6;};
    const auto source=dir.getChildFile("onset.wav");auto stream=source.createOutputStream();if(!stream)return false;
    juce::WavAudioFormat fmt;std::unique_ptr<juce::AudioFormatWriter> writer(fmt.createWriterFor(stream.release(),48000,1,24,{},0));
    juce::AudioBuffer<float> audio(1,24000);for(int i=0;i<24000;++i){
        double phase=juce::MathConstants<double>::twoPi*220*i/48000.;
        audio.setSample(0,i,float((.015+.18*std::clamp((i-4320.)/144.,0.,1.))*(std::sin(phase)+.25*std::sin(2*phase))));}
    if(!writer||!writer->writeFromAudioSampleBuffer(audio,0,24000))return false;writer.reset();
    NoteData n;n.id="n";n.label="zhui";n.consonantSeconds=.09;n.durationSeconds=.5;n.utauConsonantVelocity=100;
    n.midiNote=60;n.sourceMidiCenter=57;n.sourcePitchMeasured=true;n.nativeIndependentPitch=true;
    n.contour={{0,0,0,true},{.09,0,0,true},{.5,0,0,true}};n.pitchControlPoints={{0,60},{.09,60},{.5,60}};
    ClipData c;c.id="clip";c.sourceFile=source;c.sourceDurationSeconds=c.durationSeconds=.5;c.sourceTimeMap={{0,0},{.09,.09},{.2,.215},{.31,.31},{.5,.5}};c.notes={n};
    TrackData t;t.id="track";t.trackType=TrackType::hachi;t.compose=true;t.clips={c};t.pitchAlgorithm=PitchAlgorithm::world;t.normalizeVolume=false;
    if(mld5Only)t.pitchAlgorithm=PitchAlgorithm::mld5;
    ProjectData original;original.tracks={t};ProjectModel model;model.resetDocument(original);
    using Tool=PianoRollComponent::Tool;I18n lang;lang.setLanguage(I18n::Language::zhCN);PianoRollComponent roll(model,lang);
    roll.setFocusedTrack(t.id);roll.setFocusedClip(c.id);roll.setRowHeight(44);roll.setPixelsPerSecond(1600);roll.setSize(1100,5600);roll.diagnosticRefresh();
    roll.onEditRejected=[&](auto message){error=message;std::cout<<"rejected: "<<message<<std::endl;};
    const auto f5=[&](Tool expected){return roll.keyPressed(juce::KeyPress(juce::KeyPress::F5Key))&&roll.currentTool()==expected;};
    check("F5_cycle",f5(Tool::timing)&&f5(Tool::timeHandle));
    const auto rect=roll.diagnosticHitBounds(0);if(rect.isEmpty())return false;
    using Point=juce::Point<float>;const auto pos=[&](double seconds){return Point{rect.getX()+float(seconds*1600.),rect.getCentreY()};};
    const auto event=[&](Point at,Point down,int count=1,int mods=juce::ModifierKeys::leftButtonModifier){return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(),at,juce::ModifierKeys(mods),0,0,0,0,0,&roll,&roll,juce::Time::getCurrentTime(),down,juce::Time::getCurrentTime(),count,at!=down);};
    const auto refresh=[&]{model.dispatchPendingMessages();roll.diagnosticRefresh();};
    const auto twice=[&](double x){auto p=pos(x);roll.mouseDown(event(p,p));roll.mouseUp(event(p,p));roll.mouseDown(event(p,p,2));roll.mouseDoubleClick(event(p,p,2));roll.mouseUp(event(p,p,2));refresh();};
    const auto snap=[&](juce::String name){juce::Image image(juce::Image::RGB,925,212,true,juce::SoftwareImageType{});
        {juce::Graphics g(image);g.fillAll(Palette::background);g.setOrigin(0,100-int(rect.getCentreY()));roll.paint(g);}
        if(auto s=dir.getChildFile(name+".png").createOutputStream())juce::PNGImageFormat().writeImageToStream(image,*s);};
    const auto drag=[&](Point a,Point b,bool cancel,juce::String label){roll.mouseDown(event(a,a));roll.mouseDrag(event(b,a));snap(label);
        if(cancel)roll.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey));roll.mouseUp(event(b,a));refresh();};
    const auto clip=[&]{return model.snapshot().tracks[0].clips[0];};
    const auto pins=[](const ClipData& item){std::vector<double> v;for(auto p:item.sourceTimeMap)if(p.userHandle)v.push_back(p.targetSeconds);return v;};
    const auto single=pos(.21),destination=pos(.175);const auto initial=model.revisionNumber();
    roll.mouseDown(event(single,single));check("click_preview_no_write",model.revisionNumber()==initial);
    roll.mouseUp(event(single,single));refresh();
    check("single_click_pins_once",model.revisionNumber()==initial+1&&pins(clip()).size()==1&&near(pins(clip()).front(),.21));
    const auto originalSource=nativeSourceTimeAt(nativeClipClock(c),.21);
    drag(single,destination,false,"single-pin");
    check("drag_retains_source_coordinate",near(nativeSourceTimeAt(nativeClipClock(clip()),.175),originalSource)&&model.revisionNumber()==initial+2);
    const auto popup=event(destination,destination,1,juce::ModifierKeys::rightButtonModifier);
    roll.mouseDown(popup);roll.mouseUp(popup);refresh();
    check("popup_unpin_retains_warp",pins(clip()).empty()&&near(nativeSourceTimeAt(nativeClipClock(clip()),.175),originalSource));
    model.resetDocument(original);refresh();drag(single,destination,true,"new-cancel");
    check("cancel_new_handle_no_undo",!model.canUndo()&&pins(clip()).empty());
    drag(single,destination,false,"new-drag");
    check("create_and_drag_one_undo",pins(clip()).size()==1&&near(nativeSourceTimeAt(nativeClipClock(clip()),.175),originalSource)&&model.undo()&&!model.canUndo());refresh();
    roll.mouseDown(event(single,single));roll.mouseDrag(event(destination,single));model.resetDocument(original);roll.mouseUp(event(destination,single));refresh();
    check("stale_document_mouse_up_ignored",!model.canUndo()&&pins(clip()).empty());
    {
        const auto key=model.contentFingerprint();const auto revision=model.revisionNumber();
        const auto unchanged=[&]{return model.revisionNumber()==revision&&model.contentFingerprint()==key&&!model.canUndo();};
        roll.mouseDown(event(single,single));roll.mouseDrag(event(destination,single));roll.setTool(Tool::points);
        roll.mouseUp(event(destination,single));check("switch_cancels_time_pin",unchanged()&&pins(clip()).empty());
        for(auto target:{Tool::points,Tool::draw,Tool::amplitude,Tool::formant,Tool::timeHandle}){
            roll.setTool(Tool::note);roll.setSelectedNoteIds({"n"});roll.diagnosticBeginMoveDrag("n",.05);
            roll.setTool(target);roll.mouseUp(event(destination,single));
            check("switch_cancels_native_move_keeps_selection",unchanged()&&roll.selectedNoteIds()==std::vector<juce::String>{"n"}&&!roll.blocksPlaybackFollow());
        }
        roll.setTool(Tool::note);roll.diagnosticBeginResizeDrag("n",0,.4);roll.setTool(Tool::line);roll.diagnosticReleaseDrag();
        check("switch_cancels_resize",unchanged());
        roll.setTool(Tool::note);roll.diagnosticBeginMoveDrag("n",.04);
        const bool handled=roll.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey));roll.mouseUp(event(destination,single));
        check("escape_cancels_move",handled&&unchanged()&&!roll.blocksPlaybackFollow());
        roll.diagnosticBeginMoveDrag("n",.04);roll.setSourceEditMode(true);roll.mouseUp(event(destination,single));roll.setSourceEditMode(false);
        check("source_mode_cancels_move",unchanged());
        roll.diagnosticBeginMoveDrag("n",.04);roll.setFocusedTrack("other");roll.mouseUp(event(destination,single));roll.setFocusedTrack(t.id);
        check("focus_change_cancels_move",unchanged());
        auto drawing=original;auto& lane=drawing.tracks.front();lane.trackType=TrackType::utau;lane.pitchAlgorithm=PitchAlgorithm::utau;
        auto& part=lane.clips.front();part.sourceFile=juce::File{};part.sourceTimeMap.clear();part.durationSeconds=2.;
        model.resetDocument(drawing);refresh();roll.setFocusedClip(c.id);roll.setTool(Tool::draw);roll.setDrawAction(PianoRollComponent::DrawAction::notes);
        const auto begin=pos(.9),end=pos(1.25);const auto baseline=model.contentFingerprint();
        const auto startDrawing=[&]{roll.mouseDown(event(begin,begin));roll.mouseDrag(event(end,begin));return roll.diagnosticDrawingNote();};
        const auto started=startDrawing();roll.setTool(Tool::points);roll.mouseUp(event(end,begin));
        check("switch_drops_pending_new_note",started&&!roll.diagnosticDrawingNote()&&!model.canUndo()&&model.contentFingerprint()==baseline);
        roll.setTool(Tool::draw);const auto second=startDrawing();roll.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey));roll.mouseUp(event(end,begin));
        check("escape_drops_pending_new_note",second&&!roll.diagnosticDrawingNote()&&!model.canUndo()&&model.contentFingerprint()==baseline);
        const auto third=startDrawing();roll.setTool(Tool::draw);roll.mouseUp(event(end,begin));
        check("same_tool_preserves_next_valid_edit",third&&clip().notes.size()==2&&model.undo()&&!model.canUndo()&&model.contentFingerprint()==baseline);
        model.resetDocument(original);refresh();
        roll.setFocusedClip(c.id);roll.setTool(Tool::timeHandle);refresh();
    }
    twice(.31);twice(.09);check("two_double_click_pins",pins(clip()).size()==2&&near(nativeSourceTimeAt(nativeClipClock(clip()),.2),.215));
    const auto base=model.contentFingerprint();drag(pos(.09),pos(.055),true,"cancel");check("escape_no_edit",model.contentFingerprint()==base);
    drag(pos(.09),pos(.055),false,"handles");const auto edited=model.snapshot();const auto moved=clip();auto clock=nativeClipClock(moved);
    check("local_clock",near(nativeSourceTimeAt(clock,.055),.09)&&near(nativeSourceTimeAt(clock,.1825),.215)&&near(nativeSourceTimeAt(clock,.41),.41));
    check("note_and_pitch_stay",near(moved.notes[0].pitchControlPoints[1].timeSeconds,.09)&&near(moved.durationSeconds,.5)&&near(moved.sourceOffsetSeconds,0));
    check("handle_to_velocity",moved.notes[0].utauConsonantVelocity==171&&near(moved.notes[0].attackSpeed,.09/.055)&&near(moved.notes[0].consonantSeconds,.055));
    check("single_undo_redo",model.undo()&&model.contentFingerprint()==base&&model.redo());refresh();
    const auto path=dir.getChildFile("handles.hjpx");ProjectModel cold;check("cold_read",model.save(path,error)&&cold.load(path,error)&&pins(cold.snapshot().tracks[0].clips[0]).size()==2);
    twice(.055);check("remove_restores_prior_map",pins(clip()).size()==1&&near(nativeSourceTimeAt(nativeClipClock(clip()),.2),.215)&&clip().notes[0].utauConsonantVelocity==100);
    model.undo();refresh();check("attack_shortcut",f5(Tool::attackTiming));
    const auto beforeAttack=model.revisionNumber();const auto down=pos(.24),up=down.translated(0,-20);
    roll.mouseDown(event(down,down));roll.mouseDrag(event(up,down));roll.setSelectedNoteIds({});roll.mouseUp(event(up,down));
    check("attack_changed_selection_no_write",beforeAttack==model.revisionNumber());
    roll.setSelectedNoteIds({"n"});
    drag(pos(.24),pos(.24).translated(0,-20),false,"attack");auto attacked=clip();auto handles=pins(attacked);
    check("attack_drag_moves_handles",attacked.notes[0].utauConsonantVelocity==200&&handles.size()==2&&near(handles.front(),.045)&&handles.back()<.31);
    twice(.24);check("attack_double_click_100",clip().notes[0].utauConsonantVelocity==100&&near(clip().notes[0].consonantSeconds,.09));
    check("slider_moves_handles",model.setNotesUtauConsonantVelocity({"n"},150,&error)&&pins(clip()).size()==2&&near(pins(clip())[0],.09/std::sqrt(2.)));
    model.resetDocument(edited);const auto revision=model.revisionNumber();
    check("no_crossing",!model.editTimeHandle("n",.055,.35,false,revision,error)&&revision==model.revisionNumber());
    check("duplicate_pin_rejected",!model.editTimeHandles({{"n",.055},{"n",.055}},.01,false,revision,error)&&revision==model.revisionNumber());
    const auto prior=model.contentFingerprint();
    check("failed_group_rolls_back_all",!model.editTimeHandles({{"n",.31},{"missing",.02}},.01,false,revision,error)
        &&revision==model.revisionNumber()&&model.contentFingerprint()==prior&&!model.canUndo());
    check("multi_move",model.editTimeHandles({{"n",.055},{"n",.31}},.012,false,revision,error)&&near(pins(clip()).at(1),.322)&&model.undo());
    check("stale_rejected",!model.editTimeHandle("n",.055,.065,false,revision,error));
    check("unpin_preserves_time",model.editTimeHandle("n",.055,.055,true,model.revisionNumber(),error)&&near(nativeSourceTimeAt(nativeClipClock(clip()),.055),.09));
    auto vowel=original;vowel.tracks[0].clips[0].notes[0].consonantSeconds=0;model.resetDocument(vowel);
    check("vowel_attack_without_fake_C",model.setNotesUtauConsonantVelocity({"n"},200,&error)&&near(nativeSourceTimeAt(nativeClipClock(clip()),.03),.06)&&clip().notes[0].consonantSeconds==0);
    check("vowel_handle_back_to_attack",model.editTimeHandle("n",.03,.06,false,model.revisionNumber(),error)&&clip().notes[0].utauConsonantVelocity==100&&clip().notes[0].consonantSeconds==0);
    auto linked=original;auto& parent=linked.tracks[0].clips[0];auto child=c;child.id="child";child.notes.clear();child.startSeconds=.13;
    parent.parts={child};parent.nativeAudioLinked=true;parent.notes[0].clipPartId=child.id;parent.notes[0].startSeconds=.13;parent.durationSeconds=.63;parent.sourceTimeMap.clear();parent.sourceFile=juce::File{};
    model.resetDocument(linked);check("linked_owner",model.editTimeHandle("n",.09,.055,false,model.revisionNumber(),error)&&pins(clip().parts[0]).size()==1&&clip().sourceTimeMap.empty());
    auto& note=parent.notes[0];note.nativeScoreMaterialAligned=true;note.startSeconds=.22;note.durationSeconds=.41;note.consonantSeconds=0.;
    note.nativeSourceStartSeconds=note.materialSourceStartSeconds=0;note.nativeSourceEndSeconds=note.materialSourceEndSeconds=.5;
    NativeSegment a;a.role=NativeSegmentRole::consonant;a.sourceEndSeconds=.09;a.alignmentSeconds=.09;
    NativeSegment v;v.role=NativeSegmentRole::vowel;v.sourceStartSeconds=.09;v.sourceEndSeconds=.5;v.alignmentSeconds=.09;v.stretchable=true;note.nativeSegments={a,v};
    model.resetDocument(linked);check("pre_P_pin",model.editTimeHandle("n",-.05,-.035,false,model.revisionNumber(),error)&&!model.editTimeHandle("n",-.035,.01,false,model.revisionNumber(),error));
    check("P_held_after_attack",model.setNotesUtauConsonantVelocity({"n"},200,&error)&&near(clip().parts.front().startSeconds,.175)&&near(clip().notes[0].startSeconds,.22)&&near(pins(clip().parts[0]).at(0),.0275));
    MainComponent main;main.setSize(1920,960);main.diagnosticProject().replace(original);main.diagnosticProject().dispatchPendingMessages();main.diagnosticSelectTrack(t.id);main.diagnosticRefreshControls();
    main.diagnosticPressTool(Tool::timeHandle);check("toolbar_handles",main.diagnosticTool()==Tool::timeHandle);
    main.diagnosticPressTool(Tool::attackTiming);check("toolbar_attack",main.diagnosticTool()==Tool::attackTiming);
    main.diagnosticSelectNotes({"n"});auto& host=main.diagnosticProject();
    auto* value=dynamic_cast<juce::TextEditor*>(main.findChildWithID("note.attackValue"));
    auto* slider=dynamic_cast<juce::Slider*>(main.findChildWithID("note.attackSlider"));
    const auto sync=[&]{host.dispatchPendingMessages();main.diagnosticRefreshControls();};
    check("host_handle",host.editTimeHandle("n",.09,.055,false,host.revisionNumber(),error));sync();
    check("editor_and_slider_171",value&&slider&&value->getText()=="171"&&slider->getValue()==171);
    if(value&&slider){
        slider->onDragStart();slider->setValue(150,juce::sendNotificationSync);slider->onDragEnd();sync();
        auto hostPins=pins(host.snapshot().tracks.front().clips.front());
        check("actual_slider_moves_pin",hostPins.size()==1&&near(hostPins[0],.09/std::sqrt(2.))&&value->getText()=="150");
        value->setText("100",false);value->onTextChange();value->onReturnKey();sync();
        hostPins=pins(host.snapshot().tracks.front().clips.front());check("actual_editor_moves_pin",hostPins.size()==1&&near(hostPins[0],.09)&&slider->getValue()==100);
    }
    if(auto s=dir.getChildFile("toolbar.png").createOutputStream())juce::PNGImageFormat().writeImageToStream(main.createComponentSnapshot(main.getLocalBounds()),*s);
    std::vector<PitchAlgorithm> modes{PitchAlgorithm::mld5,PitchAlgorithm::mld3,PitchAlgorithm::mld3Smooth,PitchAlgorithm::world,PitchAlgorithm::nsfHifigan};
    for(auto& choice:nativeWcsChoices)modes.push_back(choice.algorithm);
    if(mld5Only)modes={PitchAlgorithm::mld5};
    for(auto mode:modes){auto data=edited;auto& tr=data.tracks.front();tr.pitchAlgorithm=mode;auto key=pitchAlgorithmName(mode);
        const auto r=AudioEngine::diagnosticNativeRequest(tr.clips.front(),tr);
        check(key+"_time_request",std::any_of(r.timeMap.begin(),r.timeMap.end(),[&](auto p){return near(p.targetSeconds,.055)&&near(p.sourceSeconds,.09);}));
        if((mode==PitchAlgorithm::nsfHifigan||mode==PitchAlgorithm::wcsHF||mode==PitchAlgorithm::wcsHN)&&!backend::wcs_neural::available({},mode==PitchAlgorithm::wcsHN))continue;
        AudioEngine engine(false);engine.prepareToPlay(256,48000);engine.syncProject(data);
        for(int i=0;i<6000&&engine.renderProgress();++i)juce::Thread::sleep(10);
        auto file=dir.getChildFile(key+".wav");error=engine.activeRenderWarnings();bool valid=error.isEmpty()&&!engine.renderProgress()&&engine.exportWav(file,error,t.id,0,.5);
        juce::AudioFormatManager formats;formats.registerBasicFormats();std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
        juce::AudioBuffer<float> result(1,24000);result.clear();valid=valid&&reader&&reader->read(&result,0,24000,0,true,false);
        const float head=result.getRMSLevel(0,1000,750),early=result.getRMSLevel(0,3240,800),body=result.getRMSLevel(0,8000,1800);
        std::cout<<key<<" backend="<<engine.activeRenderBackends()<<" onset="<<head<<","<<early<<","<<body<<std::endl;
        check(key+"_onset_advanced",valid&&body>.001f&&early>head*1.6&&early>body*.28f);
    }
    if(fixture.isNotEmpty()){
        ProjectModel song;if(!song.load(juce::File(fixture),error))return false;auto data=song.snapshot();bool verified=false;
        for(auto& tr:data.tracks)if(!verified&&trackShowsAllNativeRegions(tr)&&!tr.referenceOnly)for(auto& item:tr.clips)if(!verified)for(auto& q:item.notes){
            auto area=timeHandleRegion(item,q);if(!area.owner||area.end<.14||q.nativeTransition)continue;
            if(!song.editTimeHandle(q.id,.09,.055,false,song.revisionNumber(),error))continue;
            const auto after=song.snapshot();for(auto& x:after.tracks)if(x.id==tr.id)for(auto& y:x.clips)if(y.id==item.id)for(auto& z:y.notes)if(z.id==q.id){
                auto next=timeHandleRegion(y,z);verified=next.owner&&near(z.startSeconds,q.startSeconds)&&near(z.durationSeconds,q.durationSeconds)&&near(nativeSourceTimeAt(nativeClipClock(*area.owner),area.origin+.09),nativeSourceTimeAt(nativeClipClock(*next.owner),next.origin+.055));}
            break;}
        check("real_project_source_clock",verified&&song.undo());
    }
    return ok;
}
}
