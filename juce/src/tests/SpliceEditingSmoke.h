#pragma once
#include "../MainComponent.h"
#include "../SpliceEditor.h"
#include <iostream>
namespace hachi
{
// Splice lanes for linked clips, moving several notes together, and folding a
// split consonant back into its syllable in every view.
inline bool MainComponent::diagnosticSpliceEditing(const juce::File& output,const juce::File& song)
{
    if(output.exists()||output.createDirectory().failed())return false;
    stopTimer();audio.stop();bool ok=true;juce::String error;
    const auto check=[&](const char* name,bool pass){ok&=pass;std::cout<<name<<'='<<pass<<std::endl;};
    const auto pump=[&]{project.dispatchPendingMessages();};
    const auto wav=output.getChildFile("take.wav");
    {
        juce::AudioBuffer<float> pcm(1,96000);for(int i=0;i<96000;++i)pcm.setSample(0,i,.1f*std::sin(float(juce::MathConstants<double>::twoPi*262*i/48000.)));
        juce::WavAudioFormat format;auto stream=wav.createOutputStream();std::unique_ptr<juce::AudioFormatWriter> writer(format.createWriterFor(stream.release(),48000,1,24,{},0));writer->writeFromAudioSampleBuffer(pcm,0,96000);
    }
    const auto note=[](const char* id,double at,double length,float midi,bool unpitched=false){NoteData n;n.id=n.label=id;n.startSeconds=at;n.durationSeconds=length;n.midiNote=midi;n.sourceMidiCenter=60;n.sourcePitchMeasured=true;n.nativeUnpitched=unpitched;
        for(double t=0;t<length;t+=.005){PitchPoint p;p.timeSeconds=t;p.voiced=!unpitched;n.contour.push_back(p);}PitchPoint e;e.timeSeconds=length;e.voiced=!unpitched;n.contour.push_back(e);return n;};
    const auto clip=[&](const char* id,double at,double offset,double length,std::vector<NoteData> notes){ClipData c;c.id=id;c.sourceFile=wav;c.startSeconds=at;c.durationSeconds=c.sourceDurationSeconds=length;c.sourceOffsetSeconds=offset;c.audioDurationSeconds=length;
        c.sourceTimeMap={{0,0},{length,length}};c.spliceImported=true;c.notes=std::move(notes);
        auto facts=std::make_shared<std::vector<NativeSourcePitchPoint>>();for(double t=0;t<=2.;t+=.005)facts->push_back({t,60,60,true});c.nativeSourcePitch=facts;c.nativeSourcePitchComplete=true;return c;};
    const auto load=[&](std::vector<ClipData> clips,bool material=false){if(pianoRoll.registrationViewActive())finishRegistrationExit();if(spliceView)setSpliceView(false);ProjectData data;TrackData lane;lane.id="lane";lane.referenceOnly=material;lane.pitchAlgorithm=PitchAlgorithm::mld5;lane.allowNativeAudioOverlap=true;lane.clips=std::move(clips);data.tracks={lane};
        project.resetDocument(data);pump();selectedTrackId="lane";selectedClipId=data.tracks[0].clips[0].id;pianoRoll.setFocusedTrack("lane");pianoRoll.setFocusedClip(selectedClipId);pianoRoll.diagnosticRefresh();};
    const auto clipOf=[&](const juce::String& id){const auto now=project.snapshot();for(const auto& t:now.tracks)for(const auto& c:t.clips)for(const auto& n:c.notes)if(n.id==id)return c;return ClipData{};};
    const auto noteOf=[&](const juce::String& id){for(const auto c=clipOf(id);const auto& n:c.notes)if(n.id==id)return n;return NoteData{};};
    const auto at=[&](const juce::String& id){return clipOf(id).startSeconds+noteOf(id).startSeconds;};
    const auto onset=[&](const juce::String& id){const auto c=clipOf(id);return c.startSeconds+nativeNotePreutteranceTarget(noteOf(id),c);};
    const auto splice=[&]{if(!spliceView)spliceViewButton.onClick();pump();return spliceView&&spliceEditor!=nullptr;};
    const auto mouse=[&](juce::Component& c,juce::Point<float> p,juce::Point<float> from,int mods,bool dragged){const auto now=juce::Time::getCurrentTime();return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(),p,juce::ModifierKeys(mods),0,0,0,0,0,&c,&c,now,from,now,1,dragged);};
    const auto drag=[&](juce::Point<float> from,juce::Point<float> to,int extra=0){auto& c=*spliceEditor;const int left=juce::ModifierKeys::leftButtonModifier|extra;c.mouseDown(mouse(c,from,from,left,false));c.mouseDrag(mouse(c,to,from,left,true));c.mouseUp(mouse(c,to,from,extra,true));pump();};
    setSize(1400,860);resized();

    // ---- 1. lanes ----
    const auto linked=[&]{auto a=note("a",0,.4,62),b=note("b",.4,.4,64);a.connectedToNext=b.connectedToPrevious=true;a.originallySoftNextNoteId="b";b.originallySoftPreviousNoteId="a";
        auto c=clip("pair",1.,0.,.8,{a,b});c.spliceLane=1;c.spliceLaneAssigned=true;return c;};
    load({linked(),clip("single",3.,1.,.5,{note("s",0,.5,60)})});check("open",splice());
    if(!ok)return false;
    const auto original=project.contentFingerprint();
    const auto undo=[&]{project.undo();pump();return project.contentFingerprint()==original;};
    check("linked_clip_leaves_transition_lane",project.moveSpliceNotes("lane",{"a"},0.,0,project.revisionNumber(),error)&&clipOf("a").spliceLane==0&&noteOf("a").connectedToNext&&at("a")==1.);pump();check("lane_undo",undo());
    check("raw_lane_refuses_linked",!project.moveSpliceNotes("lane",{"a"},0.,2,project.revisionNumber(),error)&&error=="splice.rawLinked"&&project.contentFingerprint()==original);
    check("single_to_raw_and_back",project.moveSpliceNotes("lane",{"s"},0.,2,project.revisionNumber(),error)&&noteOf("s").nativeUnpitched&&project.moveSpliceNotes("lane",{"s"},0.,1,project.revisionNumber(),error)&&!noteOf("s").nativeUnpitched&&clipOf("s").spliceLane==1);project.undo();project.undo();pump();
    // A transition note without a stored lane is shown on lane 2 although its number is 0.
    {auto t=clip("auto",2.,0.,.5,{note("t",0,.5,60)});t.spliceImported=false;t.notes[0].pronunciationKind=PronunciationKind::transition;load({t});splice();
        check("automatic_lane_can_be_overridden",project.moveSpliceNotes("lane",{"t"},0.,0,project.revisionNumber(),error)&&clipOf("t").spliceLaneAssigned&&clipOf("t").spliceLane==0);pump();}
    load({linked(),clip("single",3.,1.,.5,{note("s",0,.5,60)})});splice();
    if(const auto r=spliceEditor->diagnosticBlock("a");r)
    {
        const auto normal=spliceEditor->diagnosticLane(0).getCentreY();
        drag(r->getCentre(),{r->getCentreX()+9.f,float(normal)});
        check("drag_linked_to_other_lane",clipOf("a").spliceLane==0&&std::abs(at("a")-1.)<1.e-9&&std::abs(at("b")-1.4)<1.e-9);undo();
    }
    else check("block_found",false);

    // ---- 2. moving several ----
    {
        const auto a=spliceEditor->diagnosticBlock("a"),b=spliceEditor->diagnosticBlock("b"),s=spliceEditor->diagnosticBlock("s");
        check("blocks_visible",a&&b&&s);if(!a||!b||!s)return false;
        // Marquee over everything, then drag one of the selected blocks.
        drag({a->getX()-30.f,float(spliceEditor->diagnosticLane(0).getY()+2)},{s->getRight()+30.f,float(spliceEditor->diagnosticLane(2).getBottom()-2)});
        check("marquee_selects_all",spliceEditor->selectedNotes().size()==3);
        const auto step=spliceEditor->diagnosticPixelsPerSecond()*.25f;
        drag(a->getCentre(),a->getCentre().translated(float(step),0.f),juce::ModifierKeys::altModifier);
        std::cout<<"moved a="<<at("a")<<" b="<<at("b")<<" s="<<at("s")<<std::endl;
        check("group_moves_together",std::abs(at("a")-1.25)<.01&&std::abs(at("b")-at("a")-.4)<1.e-6&&std::abs(at("s")-at("a")-2.)<1.e-6&&noteOf("a").durationSeconds==.4&&noteOf("b").durationSeconds==.4);
        check("group_stays_selected",spliceEditor->selectedNotes().size()==3);check("group_one_undo",undo());
        spliceEditor->selectFromTuning({"a","b","s"});spliceEditor->keyPressed(juce::KeyPress(juce::KeyPress::rightKey));pump();check("arrow_moves_group",std::abs(at("a")-1.001)<1.e-6&&std::abs(at("s")-3.001)<1.e-6);undo();
        // Clicking one of several selected notes without dragging picks just that one.
        const auto now=spliceEditor->diagnosticBlock("s")->getCentre();spliceEditor->selectFromTuning({"a","s"});auto& c=*spliceEditor;c.mouseDown(mouse(c,now,now,juce::ModifierKeys::leftButtonModifier,false));c.mouseUp(mouse(c,now,now,0,false));
        check("click_reduces_selection",spliceEditor->selectedNotes()==std::vector<juce::String>{"s"});
        c.mouseDown(mouse(c,a->getCentre(),a->getCentre(),juce::ModifierKeys::leftButtonModifier|juce::ModifierKeys::shiftModifier,false));c.mouseUp(mouse(c,a->getCentre(),a->getCentre(),0,false));
        check("modifier_click_extends",spliceEditor->selectedNotes().size()==2);
        check("tab_stays_in_editor",spliceEditor->keyPressed(juce::KeyPress(juce::KeyPress::tabKey))&&pianoRoll.keyPressed(juce::KeyPress(juce::KeyPress::tabKey)));
        check("tuning_moves_group",project.moveNativeNotes({"a","b","s"},.2,1.f,&error)&&std::abs(at("a")-1.2)<1.e-6&&std::abs(at("b")-1.6)<1.e-6&&std::abs(at("s")-3.2)<1.e-6&&noteOf("s").midiNote==61.f);pump();undo();
    }

    // ---- 3. consonant fragments ----
    const auto syllable=[&]{auto v=note("v",.3,.5,67);v.consonantSeconds=.06;v.utauPreutteranceOverrideEnabled=true;v.utauPreutteranceSeconds=.06;v.nativeSourceStartSeconds=.3;v.nativeSourceEndSeconds=.8;v.pitchControlPoints={{0,67},{.2,67.6f},{.5,67}};return v;};
    const auto joinedWell=[&](const char* where){
        const auto n=noteOf("v");const bool good=std::abs(at("v")-1.1)<1.e-6&&std::abs(n.durationSeconds-.7)<1.e-6&&n.midiNote==67.f&&std::abs(onset("v")-1.36)<1.e-4&&std::abs(n.consonantSeconds-.26)<1.e-4
            &&std::abs(evaluatePitchCurve(n.pitchControlPoints,.4)-67.6f)<.01f&&noteOf("u").id.isEmpty();
        std::cout<<where<<" start="<<at("v")<<" length="<<n.durationSeconds<<" onset="<<onset("v")<<" consonant="<<n.consonantSeconds<<std::endl;return good;};
    const auto broken=[&]{auto u=note("u",.1,.2,63,true);u.label={};return clip("word",1.,0.,.8,{u,syllable()});};
    load({broken()});
    const auto start=project.contentFingerprint();const auto back=[&]{project.undo();pump();return project.contentFingerprint()==start;};
    check("onset_before",std::abs(onset("v")-1.36)<1.e-6);
    check("fragment_recognised",project.canJoinNativeNotes("u","v")&&project.nativeFragmentJoinable("u","v"));
    check("tuning_seam_joins_fragment",project.removeNativeSeparations("u","v",{})==std::vector<juce::String>{"v"}&&joinedWell("tuning"));pump();check("fragment_undo",back());
    pianoRoll.setSelectedNoteIds({"u"});const auto items=pianoRoll.diagnosticNoteMenuIds("u");check("menu_offers_join",std::find(items.begin(),items.end(),47004)!=items.end());
    pianoRoll.setSelectedNoteIds({"v"});selectedNoteId="v";wrenchButton.onClick();
    const auto session=pianoRoll.registrationSession();check("wrench_shows_unpitched_piece",session&&session->rows().size()==2&&session->rows()[0].nativeUnpitched&&!session->rows()[1].nativeUnpitched);
    if(auto image=createComponentSnapshot(getLocalBounds()).convertedToFormat(juce::Image::RGB);image.isValid())if(auto stream=output.getChildFile("wrench.png").createOutputStream())juce::PNGImageFormat().writeImageToStream(image,*stream);
    if(session&&session->rows().size()==2){const bool merged=session->merge({session->rows()[0].materialRegionId,session->rows()[1].materialRegionId},error);pianoRoll.registrationEdited(merged,error);
        check("wrench_joins_fragment",merged&&joinedWell("wrench")&&pianoRoll.registrationSession()->rows().size()==1);
        project.undo();pump();check("wrench_follows_undo",pianoRoll.registrationSession()&&pianoRoll.registrationSession()->rows().size()==2);}
    if(pianoRoll.registrationViewActive())finishRegistrationExit();
    // The same consonant as its own clip, moved away from the syllable.
    {auto u=note("u",0,.2,63);for(auto& p:u.contour)p.voiced=false;auto v=syllable();v.startSeconds=0;load({clip("left",.4,.1,.2,{u}),clip("right",1.3,.3,.5,{v})});
        check("separate_clips_recognised",project.nativeFragmentJoinable("u","v"));check("separate_clips_join",project.joinNativeNotes("u","v")=="v"&&joinedWell("separate")&&project.snapshot().tracks[0].clips.size()==1);pump();}
    // Between two syllables the consonant goes to the one after it.
    {auto p=note("p",0,.1,62),u=note("u",.1,.2,63,true);load({clip("three",1.,0.,.8,{p,u,syllable()})});pianoRoll.setSelectedNoteIds({"u"});pianoRoll.diagnosticJoinFragment("u");pump();
        check("menu_joins_following_syllable",joinedWell("menu")&&noteOf("p").durationSeconds==.1);}
    // Two ordinary syllables still join as before: the first one stays.
    load({linked()});check("ordinary_join_unchanged",!project.nativeFragmentJoinable("a","b")&&project.removeNativeSeparations("a","b",{})==std::vector<juce::String>{"a"});pump();

    // The local material lane is editable, the score reference and raw
    // recording are not a pool of stray consonants.
    load({broken()},true);
    check("material_join_neighbour", project.nativeFragmentNeighbour("u")=="v");
    check("material_fragment_keeps_onset",project.removeNativeSeparations("u","v",{})==std::vector<juce::String>{"v"}&&joinedWell("material"));
    pump();
    load({linked(),clip("single",3.,1.,.5,{note("s",0,.5,60)})},true);
    check("material_open_splice",splice());
    const auto materialStart=project.contentFingerprint();
    const auto rev=project.revisionNumber();
    check("material_group_and_lane",project.moveSpliceNotes("lane",{"a","b","s"},.125,0,rev,error)
        &&clipOf("a").spliceLane==0&&std::abs(at("a")-1.125)<1.e-6&&std::abs(at("s")-3.125)<1.e-6);
    check("reject_stale_lane_edit",!project.moveSpliceNotes("lane",{"a"},0.,1,rev,error));
    project.undo();pump();check("material_group_single_undo",project.contentFingerprint()==materialStart);
    project.setTrackPitchAlgorithm("lane",PitchAlgorithm::speech);pump();
    check("speech_group_keeps_pitch",project.moveSpliceNotes("lane",{"a","b","s"},.1,{},project.revisionNumber(),error)
        &&std::abs(at("a")-1.1)<1.e-6&&noteOf("a").midiNote==62&&noteOf("b").midiNote==64);
    auto raw=clip("raw",1.1,.1,.2,{note("u",0.,.2,60,true)});raw.spliceLane=2;raw.spliceLaneAssigned=true;
    auto v=syllable();v.startSeconds=0;
    load({raw,clip("plain",1.3,.3,.5,{v})});
    check("raw_not_a_fragment",project.nativeFragmentNeighbour("u").isEmpty()&&!project.nativeFragmentJoinable("u","v"));
    load({broken()});auto ref=project.snapshot();ref.tracks[0].scoreReferenceOnly=true;
    project.resetDocument(ref);pump();
    check("score_reference_remains_locked",project.nativeFragmentNeighbour("u").isEmpty()
        &&!project.moveSpliceNotes("lane",{"u"},.2,0,project.revisionNumber(),error));
    load({broken()});auto guarded=project.snapshot();
    NativeLogicalTransition logical;logical.evidence.frontNoteId="u";logical.evidence.backNoteId="v";
    guarded.logicalTransitions.push_back(logical);project.resetDocument(guarded);pump();
    check("protected_fragment_not_offered",!project.nativeFragmentJoinable("u","v"));
    load({linked(),clip("first",3.,1.,.5,{note("s",0,.5,60)}),clip("second",3.,1.,.5,{note("t",0,.5,60)})});
    const auto snapshot=project.contentFingerprint();
    check("third_overlap_rejected",!project.moveSpliceNotes("lane",{"a","b"},2.,{},project.revisionNumber(),error)
        && project.contentFingerprint()==snapshot);

    // Joining two pieces must not touch, or store, the pitch of other notes.
    {
        auto one=note("a",0,.4,62),two=note("b",.4,.4,64),before=note("p",0,.6,55),after=note("n",0,.6,71);
        one.connectedToNext=two.connectedToPrevious=true;one.originallySoftNextNoteId="b";two.originallySoftPreviousNoteId="a";
        before.pitchControlPoints={{0,55},{.3,55.5f},{.6,55}};one.pitchControlPoints={{0,62},{.2,62.4f},{.4,62}};
        load({clip("before",.4,1.,.6,{before}),clip("pair",1.,0.,.8,{one,two}),clip("after",1.8,1.,.6,{after})});
        const auto line=[&]{std::map<juce::String,std::vector<float>> out;const auto now=project.snapshot();const auto lines=sharedPitchLines(now.tracks[0]);
            for(const auto& [at0,length,name]:{std::tuple{.4,.6,"p"},{1.,.8,"pair"},{1.8,.6,"n"}})for(double t=.003;t<length;t+=.01)
            {juce::String owner;for(const auto& c:now.tracks[0].clips)for(const auto& n:c.notes){const auto s0=c.startSeconds+n.startSeconds;if(at0+t>=s0&&at0+t<s0+n.durationSeconds)owner=n.id;}
                const auto* m=lines.memberFor(owner);out[name].push_back(m&&m->line?m->line->midiAt(at0+t):-1.f);}return out;};
        const auto old=line();check("join_beside_others",project.removeNativeSeparations("a","b",{})==std::vector<juce::String>{"a"});pump();
        const auto joined=noteOf("a");const auto fresh=line();double worst=0.;for(const auto& [k,v]:old)for(size_t i=0;i<v.size();++i)worst=std::max(worst,double(std::abs(v[i]-fresh.at(k)[i])));
        std::cout<<"joined points="<<joined.pitchControlPoints.size()<<" from="<<joined.pitchControlPoints.front().timeSeconds<<" to="<<joined.pitchControlPoints.back().timeSeconds<<" worst="<<worst<<std::endl;
        check("joined_note_keeps_its_own_span",joined.pitchControlPoints.front().timeSeconds>-1.e-6&&joined.pitchControlPoints.back().timeSeconds<.8+1.e-6);
        check("join_keeps_every_pitch",worst<.02);
        // A project saved by the older build: the whole track inside one note.
        auto data=project.snapshot();std::vector<PitchCurveEditPoint> polluted;
        for(double t=-.6;t<1.4;t+=.01){const auto at0=1.+t;polluted.push_back({t,at0<1.?55.f:at0<1.8?evaluatePitchCurve(joined.pitchControlPoints,t):71.f,PitchCurveShape::linear});}
        for(auto& c:data.tracks[0].clips)for(auto& n:c.notes)if(n.id=="a")n.pitchControlPoints=polluted;
        ProjectModel saved,opened;const auto file=output.getChildFile("polluted.hjpx");saved.resetDocument(data);
        const auto points=[&]{const auto now=opened.snapshot();for(const auto& c:now.tracks[0].clips)for(const auto& n:c.notes)if(n.id=="a")return n.pitchControlPoints;return std::vector<PitchCurveEditPoint>{};};
        check("old_project_repaired",saved.save(file,error)&&opened.load(file,error)&&!points().empty()&&points().front().timeSeconds>-1.e-6&&points().back().timeSeconds<.8+1.e-6
            &&std::abs(evaluatePitchCurve(points(),.2)-evaluatePitchCurve(joined.pitchControlPoints,.2))<.05f);
        for(auto& c:data.tracks[0].clips)for(auto& n:c.notes)if(n.id=="a")n.pitchSupportAuthored=true;
        saved.resetDocument(data);check("authored_overhang_kept",saved.save(file,error)&&opened.load(file,error)&&points().size()==polluted.size());
        one.sourceF0=std::make_shared<const NativeF0Curve>(NativeF0Curve{NativeF0Mode::manual,false,{{0.,58},{1.,60}}});
        two.sourceF0=std::make_shared<const NativeF0Curve>(NativeF0Curve{NativeF0Mode::manual,false,{{0.,65},{1.,67}}});
        load({clip("pair",1.,0.,.8,{one,two})});
        const auto ids=project.removeNativeSeparations("a","b",{});pump();
        const auto corrected=noteOf("a");
        check("join_keeps_two_corrected_sources",ids.size()==1&&corrected.sourceF0
            &&std::abs(corrected.sourceF0->at(.25)-59)<.001&&std::abs(corrected.sourceF0->at(.75)-66)<.001);

    }

    if(song.existsAsFile())
    {
        check("song_loads",project.load(song,error));pump();const auto data=project.snapshot();int lanes=0,joins=0;
        for(const auto& t:data.tracks)
        {
            std::vector<juce::String> all;std::map<juce::String,double> before;
            for(const auto& c:t.clips)if(c.spliceImported)for(const auto& n:c.notes){all.push_back(n.id);before[n.id]=c.startSeconds+n.startSeconds;}
            for(const auto& c:t.clips)if(c.spliceLane==1&&!c.notes.empty())
            {++lanes;const auto fp=project.contentFingerprint();check("song_leaves_transition_lane",project.moveSpliceNotes(t.id,{c.notes[0].id},0.,0,project.revisionNumber(),error)&&clipOf(c.notes[0].id).spliceLane==0);project.undo();check("song_lane_undo",project.contentFingerprint()==fp);}
            for(const auto& c:t.clips)if(!t.accompaniment)for(const auto& u:c.notes)if(u.nativeUnpitched)for(const auto& v:c.notes)if(!v.nativeUnpitched&&std::abs(u.startSeconds+u.durationSeconds-v.startSeconds)<1.e-6)
            {
                ++joins;const auto fp=project.contentFingerprint();const auto o=onset(v.id);const auto from=c.startSeconds+u.startSeconds,to=at(v.id)+v.durationSeconds;
                const auto kept=project.joinNativeNotes(u.id,v.id);const auto n=noteOf(v.id);
                std::cout<<"song join "<<c.sourceFile.getFileName()<<" kept="<<(kept==v.id)<<" start "<<from<<"->"<<at(v.id)<<" onset "<<o<<"->"<<onset(v.id)<<" midi "<<v.midiNote<<"->"<<n.midiNote<<" consonant "<<v.consonantSeconds<<"->"<<n.consonantSeconds<<std::endl;
                check("song_fragment_join",kept==v.id&&std::abs(at(v.id)-from)<1.e-6&&std::abs(at(v.id)+n.durationSeconds-to)<1.e-6&&std::abs(onset(v.id)-o)<1.e-4&&n.midiNote==v.midiNote);project.undo();check("song_join_undo",project.contentFingerprint()==fp);
            }
            if(all.size()>3)
            {
                const auto fp=project.contentFingerprint();const bool moved=project.moveSpliceNotes(t.id,all,.5,{},project.revisionNumber(),error);if(!moved)std::cout<<"group: "<<error<<std::endl;
                bool exact=moved;for(const auto& id:all)exact&=std::abs(at(id)-before[id]-.5)<1.e-6;check("song_group_moves",exact);project.undo();check("song_group_undo",project.contentFingerprint()==fp);
                // Part of the notes, including one end of a virtual connection.
                std::vector<juce::String> some(all.begin(),all.begin()+3);const bool part=project.moveNativeNotes(some,.05,0.f,&error);
                std::cout<<"partial "<<part<<' '<<error;for(const auto& id:some)std::cout<<' '<<at(id)-before[id];std::cout<<std::endl;if(part)project.undo();check("song_partial_undo",project.contentFingerprint()==fp);
            }
        }
        // Every dropped sample must answer to the tuning view's length handles.
        {
            const auto now=project.snapshot();int asked=0,refused=0;
            for(const auto& t:now.tracks)for(const auto& c:t.clips)if(c.spliceImported)for(const auto& n:c.notes)for(const bool left:{false,true})for(const double step:{-.01,.01})
            {
                const auto fp=project.contentFingerprint();++asked;const bool done=project.resizeNativeNoteEdge(n.id,step,left);
                if(!done){++refused;std::cout<<"refused "<<c.sourceFile.getFileNameWithoutExtension()<<" notes="<<c.notes.size()<<(left?" left ":" right ")<<step<<" measured="<<n.sourcePitchMeasured<<" linked="<<n.connectedToNext<<n.connectedToPrevious<<std::endl;}
                else project.undo();
                if(project.contentFingerprint()!=fp)check("song_resize_undo",false);
            }
            std::cout<<"song resize asked="<<asked<<" refused="<<refused<<std::endl;
        }
        std::cout<<"song cases lanes="<<lanes<<" joins="<<joins<<std::endl; // depends on the song
        {
            const auto now=project.snapshot();
            for(const auto& t:now.tracks)
            {
                const auto lines=sharedPitchLines(t);int wild=0,crossing=0;juce::String focus;
                for(const auto& c:t.clips)for(const auto& n:c.notes)
                {
                    if(n.pitchControlPoints.size()>60&&c.spliceImported)focus=n.id;
                    if(!n.pitchSupportAuthored&&n.pitchControlPoints.size()>33&&(n.pitchControlPoints.front().timeSeconds<-.5||n.pitchControlPoints.back().timeSeconds>n.durationSeconds+.5))++crossing;
                    const auto* m=lines.memberFor(n.id);if(!m||!m->line||n.nativeUnpitched||!c.spliceImported)continue;
                    float last=0;for(double x=.002;x<n.durationSeconds;x+=.002){const auto v=m->line->midiAt(c.startSeconds+n.startSeconds+x);if(x>.003&&std::abs(v-last)>3.f)++wild;last=v;}
                }
                if(focus.isEmpty())continue;
                std::cout<<"song pitch wild="<<wild<<" crossing="<<crossing<<std::endl;check("song_no_foreign_pitch",crossing==0);
                if(spliceView)setSpliceView(false);diagnosticSelectTrack(t.id);pump();focusNote(focus);pianoRoll.setSelectedNoteIds({focus});pianoRoll.setPixelsPerSecond(260);pianoRoll.diagnosticRefresh();
                pianoViewport.setViewPosition(std::max(0,pianoRoll.pixelForSeconds(at(focus))-300),pianoViewport.getViewPositionY());pump();
                if(auto image=createComponentSnapshot(getLocalBounds()).convertedToFormat(juce::Image::RGB);image.isValid())if(auto stream=output.getChildFile("song-pitch.png").createOutputStream())juce::PNGImageFormat().writeImageToStream(image,*stream);
            }
        }
    }
    return ok;
}
}
