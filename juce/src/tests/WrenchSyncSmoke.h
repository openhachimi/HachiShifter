#pragma once
#include "../MainComponent.h"
#include "../OttoMaterialIO.h"
#include "../SpliceEditor.h"
#include <iostream>
namespace hachi
{
// One recording registered as a whole "a", cut into x and y in the project:
// the wrench, tuning and splice views must show and edit the same notes.
inline bool MainComponent::diagnosticWrenchSync(const juce::File& output,const juce::File& song)
{
    if(output.exists()||output.createDirectory().failed())return false;
    stopTimer();audio.stop();bool ok=true;juce::String error;
    const auto check=[&](const char* name,bool pass){ok&=pass;std::cout<<name<<'='<<pass<<std::endl;};
    const auto pump=[&]{project.dispatchPendingMessages();};
    const auto source=output.getChildFile("a.wav"),manifest=output.getChildFile("otto.ini");
    {
        juce::AudioBuffer<float> pcm(1,48000);for(int i=0;i<48000;++i)pcm.setSample(0,i,.1f*std::sin(float(juce::MathConstants<double>::twoPi*220*i/48000.)));
        juce::WavAudioFormat format;auto stream=source.createOutputStream();
        std::unique_ptr<juce::AudioFormatWriter> writer(format.createWriterFor(stream.release(),48000,1,24,{},0));writer->writeFromAudioSampleBuffer(pcm,0,48000);
    }
    SampleRegionSetting whole;whole.materialAudioId="audio-a";whole.materialRegionId="row-a";whole.name="a";
    whole.regionStartSeconds=whole.alignmentSeconds=.1;whole.regionEndSeconds=.9;whole.role=NativeSegmentRole::vowel;
    const auto load=[&](bool library)
    {
        if(pianoRoll.registrationViewActive())finishRegistrationExit();
        if(spliceView)setSpliceView(false);
        manifest.deleteFile();OttoMaterialIO::Document document;document.audio={{"audio-a","a.wav",{whole}}};
        if(library&&!OttoMaterialIO::saveDocument(manifest,document,error))return false;
        ProjectData data;TrackData track;track.id="lane";track.pitchAlgorithm=PitchAlgorithm::mld5;
        ClipData clip;clip.id="clip";clip.sourceFile=source;clip.startSeconds=1.;clip.durationSeconds=clip.sourceDurationSeconds=1.;
        NoteData n;n.id="note-a";n.label="a";n.startSeconds=.12;n.durationSeconds=.76;n.midiNote=n.sourceMidiCenter=57;n.sourcePitchMeasured=true;
        for(double t=0;t<=.76;t+=.005){PitchPoint p;p.timeSeconds=t;p.voiced=true;n.contour.push_back(p);}
        clip.notes={n};track.clips={clip};data.tracks={track};project.resetDocument(data);pump();
        selectedTrackId="lane";selectedClipId="clip";pianoRoll.setFocusedTrack("lane");pianoRoll.setFocusedClip("clip");pianoRoll.diagnosticRefresh();
        pianoRoll.setSelectedNoteIds({"note-a"});selectedNoteId="note-a";return true;
    };
    const auto notes=[&]{auto list=project.snapshot().tracks[0].clips[0].notes;std::stable_sort(list.begin(),list.end(),[](const auto& a,const auto& b){return a.startSeconds<b.startSeconds;});return list;};
    const auto rows=[&]{const auto s=pianoRoll.registrationSession();return s?s->rows():std::vector<SampleRegionSetting>{};};
    const auto matches=[&]{ // every project note is one wrench block and back
        const auto a=notes();const auto b=rows();if(a.size()!=b.size())return false;
        for(size_t i=0;i<a.size();++i)if(std::abs(a[i].startSeconds-b[i].regionStartSeconds)>1.e-5||std::abs(a[i].startSeconds+a[i].durationSeconds-b[i].regionEndSeconds)>1.e-5||a[i].label!=b[i].name)return false;
        return true;};
    const auto selectedNotes=[&]{const auto s=pianoRoll.registrationSelection();std::vector<juce::String> ids;
        for(const auto& r:s)if(const auto n=registrationBinding.notes.find(r);n!=registrationBinding.notes.end())ids.push_back(n->second);return ids;};
    const auto mouse=[&](juce::Point<float> at,int mods,bool dragged,juce::Point<float> from){const auto now=juce::Time::getCurrentTime();
        return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(),at,juce::ModifierKeys(mods),0,0,0,0,0,&pianoRoll,&pianoRoll,now,from,now,1,dragged);};
    const auto click=[&](juce::Point<float> at){pianoRoll.mouseDown(mouse(at,juce::ModifierKeys::leftButtonModifier,false,at));pianoRoll.mouseUp(mouse(at,0,false,at));};
    const auto key=[&](int code,int mods=0){pianoRoll.keyPressed(juce::KeyPress(code,juce::ModifierKeys(mods),0));};
    setSize(1400,860);resized();

    check("fixture",load(true));
    const auto made=project.splitNativeNotesAt({"note-a"},1.5);pump();
    check("tuning_split_a",made.size()==1);if(!ok)return false;
    project.setNoteLabels({{"note-a","x"},{made[0],"y"}});pump();
    const auto y=made[0];const auto libraryBefore=manifest.loadFileAsString();
    pianoRoll.diagnosticRefresh();pianoRoll.setSelectedNoteIds({"note-a"});selectedNoteId="note-a";
    wrenchButton.onClick();
    check("wrench_opens",pianoRoll.registrationViewActive());if(!ok)return false;
    check("wrench_shows_x_and_y",matches()&&rows().size()==2&&rows()[0].name=="x"&&rows()[1].name=="y");
    const auto parents=pianoRoll.registrationParents();
    check("wrench_shows_whole_a_above",parents.size()==1&&parents[0].name=="a"&&std::abs(parents[0].startSeconds-.1)<1.e-9&&std::abs(parents[0].endSeconds-.9)<1.e-9);
    if(const auto x=pianoRoll.diagnosticRegistrationBlob(rows()[0].materialRegionId),pieceY=pianoRoll.diagnosticRegistrationBlob(rows()[1].materialRegionId);x&&pieceY)
    {
        const auto before=x->getY();project.transposeNotes({y},2);pump();const auto raised=pianoRoll.diagnosticRegistrationBlob(rows()[1].materialRegionId);
        check("blocks_follow_tuning_pitch",std::abs(before-pieceY->getY())<.01f&&raised&&raised->getY()<pieceY->getY());project.undo();pump();
    }
    check("x_is_selected",selectedNotes()==std::vector<juce::String>{"note-a"});
    if(auto image=createComponentSnapshot(getLocalBounds()).convertedToFormat(juce::Image::RGB);image.isValid())
        if(auto stream=output.getChildFile("wrench.png").createOutputStream())juce::PNGImageFormat().writeImageToStream(image,*stream);

    // Clicking y selects the y note everywhere.
    const auto blobY=pianoRoll.diagnosticRegistrationBlob(rows()[1].materialRegionId);
    check("y_block_drawn",blobY.has_value());if(blobY)click(blobY->getCentre());
    check("click_y_selects_project_y",selectedNoteId==y&&pianoRoll.selectedNoteIds()==std::vector<juce::String>{y});
    if(!parents.empty()){click(pianoRoll.registrationParentBounds(parents[0]).getCentre());check("click_whole_selects_pieces",selectedNotes().size()==2);}

    // Rename and boundary drag reach the project at once.
    auto session=pianoRoll.registrationSession();
    pianoRoll.setRegistrationSelection({rows()[1].materialRegionId});key(juce::KeyPress::F2Key);
    if(auto* editor=dynamic_cast<juce::TextEditor*>(pianoRoll.findChildWithID("registration.inline")))editor->setText("yo",false);
    pianoRoll.finishRegistrationInput(true);
    check("rename_is_live",notes()[1].label=="yo"&&matches());
    key('Z',juce::ModifierKeys::commandModifier);
    check("wrench_undo_is_project_undo",notes()[1].label=="y"&&matches());
    key('Y',juce::ModifierKeys::commandModifier);check("wrench_redo",notes()[1].label=="yo"&&matches());
    if(const auto x=pianoRoll.diagnosticRegistrationBlob(rows()[0].materialRegionId))
    {
        const juce::Point<float> from(x->getRight()-.5f,x->getCentreY());const auto shift=float(pianoRoll.pixelForSeconds(10.)-pianoRoll.pixelForSeconds(0.))/10.f*.05f;
        pianoRoll.mouseDown(mouse(from,juce::ModifierKeys::leftButtonModifier,false,from));
        pianoRoll.mouseDrag(mouse(from.translated(shift,0),juce::ModifierKeys::leftButtonModifier,true,from));
        pianoRoll.mouseUp(mouse(from.translated(shift,0),0,true,from));
    }
    {
        const auto n=notes();const auto cut=n[1].startSeconds;std::cout<<"boundary "<<cut<<" status="<<statusLabel.getText()<<std::endl;
        check("boundary_drag_is_live",n.size()==2&&cut>.52&&std::abs(n[0].startSeconds+n[0].durationSeconds-cut)<1.e-6&&std::abs(n[1].startSeconds+n[1].durationSeconds-.88)<1.e-6&&matches());
        check("boundary_keeps_soft_link",n[0].connectedToNext&&n[1].connectedToPrevious);
        check("boundary_keeps_contour",!n[0].contour.empty()&&!n[1].contour.empty()&&std::abs(n[0].contour.back().timeSeconds-n[0].durationSeconds)<.006&&std::abs(n[1].contour.back().timeSeconds-n[1].durationSeconds)<.006);
    }
    // Cut and join from the wrench use the tuning commands.
    session=pianoRoll.registrationSession();
    const bool cut=session->split({.7},error);pianoRoll.registrationEdited(cut,error);
    check("wrench_split_is_live",cut&&notes().size()==3&&matches());
    const auto three=notes();
    check("wrench_split_can_be_rejoined_in_tuning",three.size()==3&&three[1].originallySoftNextNoteId==three[2].id);
    if(three.size()==3){const auto r=rows();const bool merged=session->merge({r[1].materialRegionId,r[2].materialRegionId},error);pianoRoll.registrationEdited(merged,error);
        check("wrench_merge_is_live",merged&&notes().size()==2&&matches());}
    // Changes made elsewhere arrive in the open wrench.
    project.setNoteLabels({{"note-a","xi"}});pump();check("project_change_arrives",rows()[0].name=="xi"&&matches());
    const auto more=project.splitNativeNotesAt({"note-a"},1.3);pump();check("project_split_arrives",more.size()==1&&rows().size()==3&&matches());
    focusNote(y);check("timeline_focus_selects_in_wrench",selectedNotes()==std::vector<juce::String>{y});
    check("library_a_untouched",manifest.loadFileAsString()==libraryBefore);

    // Splice view: same notes, and the selection carries both ways.
    spliceViewButton.onClick();
    check("wrench_to_splice_without_prompt",spliceView&&!pianoRoll.registrationViewActive()&&!registrationExitPrompt);
    check("splice_keeps_selection",spliceEditor&&spliceEditor->selectedNotes()==std::vector<juce::String>{y});
    if(spliceEditor){spliceEditor->selectFromTuning({"note-a"});pianoRoll.setSelectedNoteIds({"note-a"},false);selectedNoteId="note-a";}
    wrenchButton.onClick();check("splice_to_wrench_selection",pianoRoll.registrationViewActive()&&!spliceView&&matches()&&selectedNotes()==std::vector<juce::String>{"note-a"});

    // Saving to the library keeps the whole a and adds the pieces.
    const auto pieces=notes().size();const bool saved=saveRegistration(error);if(!saved)std::cout<<"save: "<<error<<std::endl;
    std::vector<SampleRegionSetting> stored;
    check("explicit_library_save",saved&&OttoMaterialIO::loadAudio(manifest,source,stored,error,nullptr,"audio-a")&&stored.size()==pieces+1
        &&std::any_of(stored.begin(),stored.end(),[](const auto& r){return r.materialRegionId=="row-a"&&r.name=="a"&&std::abs(r.regionEndSeconds-.9)<1.e-6;}));
    check("saved_view_still_pieces_plus_a",rows().size()==pieces&&pianoRoll.registrationParents().size()==1);
    if(pianoRoll.registrationViewActive())wrenchButton.onClick();
    selectedNoteId="note-a";pianoRoll.setSelectedNoteIds({"note-a"});wrenchButton.onClick();
    check("registered_reopen_pieces_plus_a",pianoRoll.registrationViewActive()&&rows().size()==pieces&&pianoRoll.registrationParents().size()==1);

    // The same recording without any library row.
    check("plain_fixture",load(false));
    const auto plain=project.splitNativeNotesAt({"note-a"},1.5);pump();pianoRoll.diagnosticRefresh();
    pianoRoll.setSelectedNoteIds(plain);selectedNoteId=plain.empty()?juce::String{}:plain[0];wrenchButton.onClick();
    check("plain_recording_pieces_and_whole",matches()&&rows().size()==2&&pianoRoll.registrationParents().size()==1&&selectedNotes()==plain);
    key(juce::KeyPress::deleteKey);
    {
        // Registration rows are in the original WAV. After a physical cut
        // the retained note's local zero is the first surviving sample.
        const auto snapshot=project.snapshot();
        const auto& clips=snapshot.tracks.front().clips;
        const auto live=rows();
        const auto near=[](double a,double b){return std::abs(a-b)<1.e-6;};
        bool exact=clips.size()==1&&clips.front().notes.size()==1&&live.size()==1;
        if(exact)
        {
            const auto& c=clips.front();
            const auto& n=c.notes.front();
            exact=n.id=="note-a"&&n.label==live[0].name&&near(c.startSeconds+n.startSeconds,1.12)
                &&near(n.durationSeconds,.38)&&near(c.startSeconds+c.audioStartSeconds,1.12)
                &&near(c.audioLength(),.38)&&near(c.sourceOffsetSeconds,.12)&&near(c.sourceDurationSeconds,.38)
                &&near(live[0].regionStartSeconds,n.nativeSourceStartSeconds)&&near(live[0].regionEndSeconds,n.nativeSourceEndSeconds)
                &&near(live[0].regionStartSeconds,.12)&&near(live[0].regionEndSeconds,.5);
        }
        check("delete_is_live",exact);
    }
    key('Z',juce::ModifierKeys::commandModifier);check("delete_undone",notes().size()==2&&matches());
    // An uncut note may still edit from the library row; the first edit applies.
    check("uncut_fixture",load(true));wrenchButton.onClick();session=pianoRoll.registrationSession();
    check("uncut_shows_a",session&&rows().size()==1&&rows()[0].name=="a");
    if(session){const bool first=session->split({.5},error);pianoRoll.registrationEdited(first,error);
        check("first_wrench_cut_reaches_project",first&&notes().size()==2&&matches()&&pianoRoll.registrationParents().size()==1);}
    if(pianoRoll.registrationViewActive())finishRegistrationExit();

    // ---- pieces in separate clips: what a cut in the splice view makes ----
    const auto pieces2=[&](const juce::String& lane){ // project notes of the shown pieces, in source order
        struct P{juce::String id,label;double from,to,start,end;};std::vector<P> out;
        for(const auto& t:project.snapshot().tracks)if(t.id==lane)for(const auto& c:t.clips)if(std::find(registrationClipIds.begin(),registrationClipIds.end(),c.id)!=registrationClipIds.end())
        {const auto clock=nativeClipClock(c);for(const auto& n:c.notes)out.push_back({n.id,n.label,c.sourceOffsetSeconds+nativeSourceTimeAt(clock,n.startSeconds),
            c.sourceOffsetSeconds+nativeSourceTimeAt(clock,n.startSeconds+n.durationSeconds),c.startSeconds+n.startSeconds,c.startSeconds+n.startSeconds+n.durationSeconds});}
        std::stable_sort(out.begin(),out.end(),[](const auto& a,const auto& b){return a.from<b.from;});return out;};
    const auto same2=[&](const juce::String& lane){const auto a=pieces2(lane);const auto b=rows();if(a.size()!=b.size())return false;
        for(size_t i=0;i<a.size();++i)if(std::abs(a[i].from-b[i].regionStartSeconds)>1.e-4||std::abs(a[i].to-b[i].regionEndSeconds)>1.e-4||a[i].label!=b[i].name)return false;return true;};
    // Select in the splice view only, exactly as a click there does.
    const auto fromSplice=[&](const juce::String& id){
        if(!spliceView)spliceViewButton.onClick();if(!spliceEditor||!spliceView)return false;
        spliceEditor->selectFromTuning({id});spliceEditor->onSelection(selectedTrackId,{id});
        wrenchButton.onClick();return pianoRoll.registrationViewActive()&&!spliceView;};
    whole.regionStartSeconds=whole.alignmentSeconds=0.;whole.regionEndSeconds=.52; // an earlier save, practically only x
    check("splice_fixture",load(true));
    {
        auto data=project.snapshot();auto& c=data.tracks[0].clips[0];c.spliceImported=true;c.audioDurationSeconds=1.;auto& n=c.notes[0];n.startSeconds=0;n.durationSeconds=1.;n.midiNote=n.sourceMidiCenter=60;
        n.contour.clear();for(double t=0;t<=1.;t+=.005){PitchPoint p;p.timeSeconds=t;p.voiced=true;n.contour.push_back(p);}
        project.resetDocument(data);pump();selectedNoteId="note-a";pianoRoll.setSelectedNoteIds({"note-a"},false);
    }
    const bool spliced=project.splitSpliceClip("lane","clip",1.5,error);pump();if(!spliced)std::cout<<"cut: "<<error<<std::endl;
    const auto afterCut=project.snapshot();juce::String right;for(const auto& c:afterCut.tracks[0].clips)for(const auto& n:c.notes)if(n.id!="note-a")right=n.id;
    check("splice_cut_makes_two_clips",spliced&&afterCut.tracks[0].clips.size()==2&&right.isNotEmpty());
    if(!project.editSpliceNote("lane",right,1.9,.5,1.,0.,0.,project.revisionNumber(),error))std::cout<<"move: "<<error<<std::endl;pump();
    check("splice_select_y_opens_wrench",fromSplice(right));
    check("separate_clips_both_shown",rows().size()==2&&same2("lane"));
    check("separate_clips_y_selected",selectedNotes()==std::vector<juce::String>{right});
    {const auto bars=pianoRoll.registrationParents();std::cout<<"bars "<<bars.size()<<std::endl;
        check("separate_clips_whole_above",bars.size()==1&&bars[0].startSeconds<.001&&std::abs(bars[0].endSeconds-1.)<.001);}
    spliceViewButton.onClick();check("splice_select_x_opens_wrench",fromSplice("note-a")&&selectedNotes()==std::vector<juce::String>{"note-a"}&&rows().size()==2);
    if(rows().size()==2)
    {
        click(pianoRoll.diagnosticRegistrationBlob(rows()[1].materialRegionId)->getCentre());check("separate_click_y",selectedNoteId==right);
        const auto before=project.contentFingerprint();const auto undoAll=[&]{key('Z',juce::ModifierKeys::commandModifier);return project.contentFingerprint()==before&&same2("lane")&&rows().size()==2;};
        auto live=pianoRoll.registrationSession();
        check("separate_rename",live->nameSelection({rows()[1].materialRegionId},"yo",error));pianoRoll.registrationEdited(true,{});check("separate_rename_live",pieces2("lane")[1].label=="yo"&&same2("lane"));check("separate_rename_undo",undoAll());
        const auto old=pieces2("lane");bool did=live->moveBoundary(rows()[0].materialRegionId,.55,error);pianoRoll.registrationEdited(did,error);auto now=pieces2("lane");
        check("separate_boundary",did&&same2("lane")&&now.size()==2&&std::abs(now[0].to-.55)<1.e-3&&std::abs(now[1].from-.55)<1.e-3&&std::abs(now[0].start-old[0].start)<1.e-6&&std::abs(now[1].end-old[1].end)<1.e-6);
        std::cout<<"boundary status "<<statusLabel.getText()<<std::endl;check("separate_boundary_undo",undoAll());
        did=live->merge({rows()[0].materialRegionId,rows()[1].materialRegionId},error);pianoRoll.registrationEdited(did,error);now=pieces2("lane");
        check("separate_merge",did&&now.size()==1&&now[0].from<.001&&std::abs(now[0].to-1.)<.002&&same2("lane"));std::cout<<"merge status "<<statusLabel.getText()<<std::endl;check("separate_merge_undo",undoAll());
        did=live->split({.75},error);pianoRoll.registrationEdited(did,error);check("separate_split",did&&rows().size()==3&&same2("lane")&&pianoRoll.registrationParents().size()==1);check("separate_split_undo",undoAll());
        pianoRoll.setRegistrationSelection({rows()[0].materialRegionId});key(juce::KeyPress::deleteKey);check("separate_delete_x",pieces2("lane").size()==1&&pieces2("lane")[0].id==right&&same2("lane"));check("separate_delete_undo",undoAll());
        // Edited in the splice view while the wrench is open elsewhere.
        project.editSpliceNote("lane",right,2.4,.5,1.,0.,0.,project.revisionNumber(),error);pump();check("separate_move_arrives",rows().size()==2&&same2("lane"));
        const bool kept=saveRegistration(error);if(!kept)std::cout<<"save: "<<error<<std::endl;check("separate_library_save",kept&&rows().size()==2);
    }
    if(pianoRoll.registrationViewActive())finishRegistrationExit();

    // ---- deleting in the splice view ----
    {
        const auto count=[&]{int n=0;bool hollow=false;const auto data=project.snapshot();for(const auto& c:data.tracks[0].clips){n+=int(c.notes.size());hollow|=c.notes.empty();}return hollow?-1:n;};
        const auto splice=[&]{if(!spliceView)spliceViewButton.onClick();pump();return spliceView&&spliceEditor!=nullptr;};
        const auto press=[&](int code){keyPressed(juce::KeyPress(code));pump();};
        const auto undo=[&]{project.undo();pump();};
        // Two notes sharing one clip: neither is an independent sample.
        check("delete_fixture",load(false));const auto cut2=project.splitNativeNotesAt({"note-a"},1.5);pump();check("delete_open",splice()&&cut2.size()==1);
        const auto full=project.contentFingerprint();
        spliceEditor->selectFromTuning({cut2[0]});press(juce::KeyPress::deleteKey);
        check("delete_shared_clip_note",count()==1&&project.snapshot().tracks[0].clips[0].notes[0].id=="note-a"&&spliceEditor->selectedNotes().empty());
        undo();check("delete_shared_undo",project.contentFingerprint()==full&&count()==2);
        spliceEditor->selectFromTuning({"note-a"});press(juce::KeyPress::backspaceKey);check("backspace_deletes",count()==1);undo();
        spliceEditor->selectFromTuning({"note-a",cut2[0]});press(juce::KeyPress::deleteKey);check("delete_many_leaves_no_silent_clip",count()==0);undo();
        check("delete_many_one_undo",project.contentFingerprint()==full&&count()==2);
        spliceEditor->selectFromTuning({"note-a"});if(auto* b=dynamic_cast<juce::Button*>(spliceEditor->findChildWithID("splice.delete"))){check("delete_button_enabled",b->isEnabled());b->onClick();pump();check("delete_button_works",count()==1);undo();}
        else check("delete_button_found",false);
        press(juce::KeyPress::escapeKey);spliceEditor->clearSelection();press(juce::KeyPress::deleteKey);check("nothing_selected_nothing_deleted",project.contentFingerprint()==full);
        // Separate clips, one of them raw audio.
        auto data=project.snapshot();auto extra=data.tracks[0].clips[0];extra.id="solo";extra.startSeconds=4.;extra.notes.resize(1);extra.notes[0].id="solo-note";extra.notes[0].startSeconds=0;extra.notes[0].durationSeconds=1.;
        extra.notes[0].connectedToNext=extra.notes[0].connectedToPrevious=false;extra.notes[0].originallySoftNextNoteId.clear();extra.notes[0].originallySoftPreviousNoteId.clear();
        auto noise=extra;noise.id="raw";noise.startSeconds=6.;noise.notes[0].id="raw-note";noise.notes[0].nativeUnpitched=true;noise.spliceLane=2;
        data.tracks[0].clips.push_back(extra);data.tracks[0].clips.push_back(noise);project.resetDocument(data);pump();if(spliceView)setSpliceView(false);selectedTrackId="lane";splice();
        const auto four=project.contentFingerprint();check("delete_mixed_fixture",count()==4);
        spliceEditor->selectFromTuning({"raw-note"});press(juce::KeyPress::deleteKey);check("delete_raw",count()==3&&project.snapshot().tracks[0].clips.size()==2);undo();
        spliceEditor->selectFromTuning({"solo-note",cut2[0]});press(juce::KeyPress::deleteKey);check("delete_across_clips",count()==2);undo();check("delete_across_undo",project.contentFingerprint()==four);
        setSpliceView(false);
    }

    if(song.existsAsFile()) // a copy of a real song: every cut sample must open as its pieces
    {
        ProjectModel probe;check("song_loads",probe.load(song,error)&&project.load(song,error));pump();
        int cuts=0;const auto original=project.contentFingerprint();
        for(const auto& t:probe.snapshot().tracks)for(const auto& c:t.clips)for(const auto& n:c.notes)
            if((n.originallySoftNextNoteId.isNotEmpty()||n.originallySoftPreviousNoteId.isNotEmpty())&&rawRegistrationClip(t,c)&&c.sourceFile.existsAsFile())
            {
                if(++cuts>8)break;
                if(selectedTrackId!=t.id){if(spliceView)setSpliceView(false);diagnosticSelectTrack(t.id);pump();}
                const bool opened=fromSplice(n.id);
                std::cout<<"song "<<n.label<<" "<<n.id<<" rows="<<rows().size()<<" bars="<<pianoRoll.registrationParents().size()<<" clips="<<registrationClipIds.size()<<std::endl;
                check("song_piece",opened&&rows().size()>=2&&same2(t.id)&&selectedNotes()==std::vector<juce::String>{n.id}&&pianoRoll.registrationParents().size()>=1);
                if(auto image=createComponentSnapshot(getLocalBounds()).convertedToFormat(juce::Image::RGB);image.isValid())
                    if(auto stream=output.getChildFile("song-"+juce::String(cuts)+".png").createOutputStream())juce::PNGImageFormat().writeImageToStream(image,*stream);
                if(pianoRoll.registrationViewActive())spliceViewButton.onClick();
            }
        check("song_has_cuts",cuts>0);check("song_unchanged",project.contentFingerprint()==original);
    }
    return ok;
}
}
