#pragma once
#include "../ProjectFileIO.h"
#include "../ProjectRecovery.h"
namespace hachi
{
inline bool MainComponent::diagnosticPanelSplit(bool restore)
{
    stopTimer();setSize(1500,1000);resized();
    const auto space=[&]{return timelineViewport.getHeight()+pianoViewport.getHeight();};
    const auto matches=[&]{return std::abs(timelineViewport.getHeight()-.43*space())<=1.;};
    const auto revision=project.revisionNumber();
    if(restore){
        if(!tracksCollapsed||!panelSplitManual)return false;
        setTracksCollapsed(false);if(!matches())return false;
        setSize(1250,860);return matches()&&project.revisionNumber()==revision;
    }
    if(tracksCollapsed||panelSplitManual||space()<=0)return false;
    const auto initial=double(timelineViewport.getHeight())/space();
    if(initial<.199||initial>.501)return false;
    const auto down=panelSplitter.getLocalBounds().getCentre().toFloat();
    const auto event=[&](juce::Point<float> p){const auto now=juce::Time::getCurrentTime();
        return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(),p,juce::ModifierKeys::leftButtonModifier,
            1,0,0,0,0,&panelSplitter,&panelSplitter,now,down,now,1,p!=down);};
    const int target=juce::roundToInt(.43*space());
    mouseDown(event(down));mouseDrag(event(down.translated(0.f,float(target-timelineViewport.getHeight()))));mouseUp(event(down));
    if(timelineViewport.getHeight()!=target)return false;
    setSize(900,560);setSize(1500,1000);if(!matches())return false;
    setTracksCollapsed(true);
    return preferences->saveIfNeeded()&&project.revisionNumber()==revision;
}

inline bool MainComponent::diagnosticTrackViews(const juce::File& folder)
{
    if(folder.exists()||folder.createDirectory().failed())return false;
    stopTimer();setSize(1340,820);bool ok=true;
    const auto check=[&](const char* label,bool pass){ok&=pass;std::cout<<label<<'='<<pass<<std::endl;};
    ProjectData song;
    {
        using namespace windowLayout;
        const juce::BorderSize<int> frame(32,8,8,8);
        const Bounds wanted(120,90,1280,760),compact(14,55,760,460);
        const auto laptop=clientArea({0,0,1366,728},frame,1.f);
        check("taskbar_and_frame_inside",laptop.contains(fit(wanted,laptop,true))&&laptop.getHeight()==672);
        const auto large=clientArea({0,0,1920,1040},frame,1.f);
        check("restored_position_unchanged",fit(wanted,large,false)==wanted);
        const auto left=clientArea({-1280,-80,1280,680},frame,1.25f);
        check("negative_monitor_constrained",left.contains(fit(wanted,left,false))&&fit(wanted,left,false).getRight()<0);
        const auto small=clientArea({0,0,819,486},frame,1.25f);
        check("compact_layout_not_forced_to_900",small.contains(fit(compact,small,false))&&fit(compact,small,false).getWidth()==760);
        const Bounds panel(0,0,980,810);const auto scale=dialogScale(panel,small,1.25f);
        check("dialog_action_row_fits",scale>0&&scale<1&&panel.getHeight()*scale<=small.getHeight()+.01f&&panel.getWidth()*scale<=small.getWidth()+.01f);
        check("unscaled_when_room_available",dialogScale(panel,large,1.f)==1.f&&fit(wanted,{},true)==wanted);
        for(const auto& content:{Bounds(0,0,880,800),Bounds(0,0,850,500),Bounds(0,0,680,500),Bounds(0,0,740,660)}){
            bool full=true;
            for(const auto& work:{small,left,large})for(float requested:{.75f,1.f,1.25f,1.5f}){
                const auto factor=dialogScale(content,work.reduced(1),requested);
                for(const auto anchor:{work.getCentre(),work.getTopLeft(),work.getBottomRight()}){
                    const auto placed=dialogBounds(content,work,factor,anchor);
                    full&=placed.getWidth()==content.getWidth()&&placed.getHeight()==content.getHeight()
                        &&placed.getX()*factor>=work.getX()-.001f&&placed.getY()*factor>=work.getY()-.001f
                        &&placed.getRight()*factor<=work.getRight()+.001f&&placed.getBottom()*factor<=work.getBottom()+.001f;
                }
            }
            check(("complete_dialog_"+juce::String(content.getWidth())+"x"+juce::String(content.getHeight())).toRawUTF8(),full);
        }
        check("invalid_scale_fallback",dialogScale(panel,large,0.f)==1.f&&clientArea(large,frame,0.f)==clientArea(large,frame,1.f));
        check("empty_screen_keeps_content",dialogBounds(panel,{},1.f,{})==panel);
    }
    for(auto id:{"a","b"}){
        TrackData t;t.id=t.name=id;t.trackType=TrackType::hachi;t.pitchAlgorithm=PitchAlgorithm::mld5;
        ClipData c;c.id=t.id+"-clip";c.durationSeconds=c.sourceDurationSeconds=40;
        NoteData n;n.id=t.id+"-note";n.startSeconds=3;n.durationSeconds=.5;n.midiNote=60;
        c.notes={n};t.clips={c};song.tracks.push_back(t);
    }
    project.resetDocument(song);project.dispatchPendingMessages();pianoRoll.refreshFromModel();
    diagnosticSelectTrack("a");markCurrentSaved();const auto revision=project.revisionNumber(),doc=project.documentIdentity();
    const auto fingerprint=project.contentFingerprint();
    {
        laneTabs.addTab(EditorLane::amplitude);
        auto* tab=dynamic_cast<juce::Button*>(laneTabs.findChildWithID("loudness-tab"));
        auto* close=dynamic_cast<juce::Button*>(laneTabs.findChildWithID("loudness-tab-close"));
        auto* flag=dynamic_cast<juce::Button*>(laneTabs.findChildWithID("flag-tab"));
        if(!tab||!close||!flag)return false;
        check("lane_visible_and_supported",laneTabs.isVisible()&&tab->isVisible()&&tab->isEnabled()&&!flag->isEnabled());
        tab->onClick();check("lane_opens_existing_amplitude_tool",openEnvelopeLane()==EnvelopeLane::amplitude&&tab->getToggleState()&&pianoRoll.currentTool()==PianoRollComponent::Tool::amplitude);
        for(auto size:{juce::Point<int>{819,486},juce::Point<int>{1340,820}}){
            setSize(size.x,size.y);resized();const auto strip=laneTabs.getBounds().translated(pianoViewport.getX(),pianoViewport.getY());
            check("lane_keeps_zoom_and_scrollbar_clear",laneTabs.isVisible()&&!strip.intersects(zoomOutHButton.getBounds())
                &&laneTabs.getBottom()<=pianoViewport.getHorizontalScrollBar().getY()&&strip.getHeight()==ParameterLaneTabs::stripHeight);
        }
        tab->onClick();check("lane_toggle_retains_tab",openEnvelopeLane()==EnvelopeLane::none&&tab->isVisible());
        setEnvelopeLane(EnvelopeLane::amplitude);close->onClick();
        check("close_active_lane_updates_preference",openEnvelopeLane()==EnvelopeLane::none&&!tab->isVisible()&&!preferences->getBoolValue("ui.loudnessLaneTab",true));
        setEnvelopeLane(EnvelopeLane::amplitude);pianoRoll.setTool(PianoRollComponent::Tool::points);
        check("tool_change_closes_lane_without_edit",!tab->getToggleState()&&tab->isVisible()&&!project.canUndo()&&project.revisionNumber()==revision);
        close->onClick();pianoRoll.setTool(PianoRollComponent::Tool::note);
        auto wcs=song.tracks.front();wcs.pitchAlgorithm=PitchAlgorithm::wcsK2;
        refreshTrackEditingInterface(&wcs);laneTabs.addTab(EditorLane::flagCurve);
        check("wcs_flag_tab_available",flag->isVisible()&&flag->isEnabled());
        flag->onClick();check("flag_tab_uses_existing_tool",envelopeLane==EnvelopeLane::flagCurve&&pianoRoll.currentTool()==PianoRollComponent::Tool::flagCurve);
        refreshTrackEditingInterface(&song.tracks.front());
        check("unsupported_kernel_releases_flag_tool",!flag->isEnabled()&&!flag->getToggleState()&&envelopeLane==EnvelopeLane::none&&pianoRoll.currentTool()==PianoRollComponent::Tool::note);
        if(auto* remove=dynamic_cast<juce::Button*>(laneTabs.findChildWithID("flag-tab-close")))remove->onClick();
    }
    const auto place=[&](int zoom,double vertical,int x,int y){
        zoomSlider.setValue(zoom,juce::sendNotificationSync);vZoomSlider.setValue(vertical,juce::sendNotificationSync);
        pianoViewport.setViewPosition(x,y);
    };
    const auto matches=[&](int zoom,double vertical,int x,int y){
        return zoomSlider.getValue()==zoom&&std::abs(vZoomSlider.getValue()-vertical)<1.e-6
            &&std::abs(pianoViewport.getViewPositionX()-x)<=1&&std::abs(pianoViewport.getViewPositionY()-y)<=1;
    };
    pianoRoll.setSelectedNoteIds({"a-note"});place(400,1.25,900,450);
    diagnosticSelectTrack("b");place(220,.75,0,325);const auto playhead=audio.position();
    diagnosticSelectTrack("a");
    check("track_a_zoom_scroll",matches(400,1.25,900,450));
    check("selection_restored_no_seek",pianoRoll.selectedNoteIds()==std::vector<juce::String>{"a-note"}&&audio.position()==playhead);
    check("no_music_edit",!hasUnsavedProject()&&!project.canUndo()&&project.revisionNumber()==revision&&project.contentFingerprint()==fingerprint);
    diagnosticSelectTrack("b");check("left_edge_and_second_zoom",matches(220,.75,0,325)&&pianoRoll.selectedNoteIds().empty());
    project.setTrackEditorView("a",{0,1,1,1},doc);project.setTrackEditorView("a",{600,1,2,3},doc+1);
    check("invalid_and_stale_ignored",project.trackEditorView("a")&&project.trackEditorView("a")->horizontalZoom==400);
    project.setTrackName("a","renamed");place(340,1.5,760,310);rememberTrackEditorView();
    check("undo_keeps_view",project.undo()&&project.trackEditorView("b")->horizontalZoom==340&&!hasUnsavedProject());
    check("redo_keeps_view",project.redo()&&project.trackEditorView("b")->horizontalZoom==340);
    const auto file=folder.getChildFile("views.hjpx");
    check("save",saveProjectTo(file));diagnosticSelectTrack("a");
    check("cold_load_active_track",loadProjectFile(file,false,false)&&selectedTrackId=="b"&&matches(340,1.5,760,310)&&!hasUnsavedProject());
    diagnosticSelectTrack("a");check("second_view_reopened_no_old_selection",matches(400,1.25,900,450)&&pianoRoll.selectedNoteIds().empty());
    pianoRoll.setSelectedNoteIds({"a-note"});duplicateTrackFromMenu("a");
    const auto copied=project.snapshot();const auto selected=pianoRoll.selectedNoteIds();
    check("copy_inherits_view_and_remaps_selection",copied.tracks.size()==3&&selectedTrackId==copied.tracks[1].id
        &&matches(400,1.25,900,450)&&selected.size()==1&&selected[0]==copied.tracks[1].clips[0].notes[0].id&&selected[0]!="a-note");
    project.resetDocument(song);project.dispatchPendingMessages();
    check("same_ids_other_document_isolated",!project.trackEditorView("a")&&!project.trackEditorView("b"));
    pianoRoll.setReadsVoicebankInBackground(false);
    ProjectData mixed;
    for (auto type:{TrackType::hachi,TrackType::utau,TrackType::diffSinger}) {
        TrackData t;t.id=t.name="view-"+juce::String(int(mixed.tracks.size()));t.trackType=type;t.compose=false;
        t.pitchAlgorithm=type==TrackType::hachi?PitchAlgorithm::mld5:PitchAlgorithm::utau;
        ClipData c;c.id=t.id+"-clip";c.durationSeconds=c.sourceDurationSeconds=120;t.clips={c};mixed.tracks.push_back(t);
    }
    project.resetDocument(mixed);project.dispatchPendingMessages();pianoRoll.refreshFromModel();markCurrentSaved();
    timeline.setPixelsPerSecond(110.f);
    const auto original=project.savePoint();
    const auto select=[&](int i){trackList.onTrackSelected(mixed.tracks[size_t(i)].id);};
    const auto aligned=[&]{return std::abs(timeline.secondsForPixel(timelineViewport.getViewPositionX())
        -pianoRoll.viewSecondsAtPixel(pianoViewport.getViewPositionX()))<.02;};
    select(0);place(220,1.5,2698,450);select(1);place(460,.75,17078,325);select(2);place(1000,1.25,80058,310);
    select(0);check("native_ruler_and_view",matches(220,1.5,2698,450)&&aligned());
    select(1);check("utau_ruler_and_view",matches(460,.75,17078,325)&&aligned());
    select(2);check("ds_ruler_and_view",matches(1000,1.25,80058,310)&&aligned());
    check("three_modes_clean",original==project.savePoint()&&!project.canUndo());
    const auto all=folder.getChildFile("three-views.hjpx");
    if(!saveProjectTo(all))return false;
    const auto oldDoc=project.documentIdentity();
    ProjectModel reopened;juce::String error;
    check("all_views_serialized",reopened.load(all,error)&&reopened.snapshot().trackEditorViews.size()==3);
    timeline.setSize(100,timeline.getHeight());
    if(!loadProjectFile(all,false,false))return false;
    project.dispatchPendingMessages();
    check("rebuild_before_scroll",selectedTrackId=="view-2"&&matches(1000,1.25,80058,310)&&aligned());
    project.setTrackEditorView("view-2",{120,1,0,60},oldDoc);
    project.setTrackEditorView("view-2",{120,1,std::numeric_limits<double>::quiet_NaN(),60},project.documentIdentity());
    const auto retained=project.trackEditorView("view-2");
    check("reject_old_document_and_nan",retained&&retained->horizontalZoom==1000);
    select(1);rememberTrackEditorView();
    const auto recovery=folder.getChildFile("view-recovery.hjpx");
    if(!ProjectModel::saveRecoverySnapshot(project.snapshot(),recovery,all,error)||!loadProjectFile(recovery,true,false))return false;
    project.dispatchPendingMessages();
    check("recovery_view",selectedTrackId=="view-1"&&matches(460,.75,17078,325)&&aligned()&&hasUnsavedProject());
    pianoViewport.setSize(0,0);
    if(!loadProjectFile(all,false,false))return false;
    resized();project.dispatchPendingMessages();
    check("restore_after_layout",matches(1000,1.25,80058,310)&&aligned());
    select(0);place(220,1.5,0,450);select(2);select(0);
    check("keyboard_gutter_preserved",pianoViewport.getViewPositionX()==0&&!hasUnsavedProject());
    juce::MemoryBlock bytes;if(!all.loadFileAsData(bytes))return false;
    auto tree=projectio::validatedTree(bytes);
    for(int i=tree.getNumChildren()-1;i>=0;--i)if(tree.getChild(i).hasType("TrackEditorView"))tree.removeChild(i,nullptr);
    const auto testState=[&](juce::String name){juce::MemoryOutputStream out;tree.writeToStream(out);auto dest=folder.getChildFile(name);
        return dest.replaceWithData(out.getData(),out.getDataSize())&&reopened.load(dest,error)&&reopened.snapshot().trackEditorViews.empty();};
    check("legacy_views_absent",testState("legacy.hjpx"));
    juce::ValueTree invalid("TrackEditorView");invalid.setProperty("trackId","view-1",nullptr);
    invalid.setProperty("horizontalZoom",-1,nullptr);invalid.setProperty("verticalZoom",1,nullptr);tree.addChild(invalid,-1,nullptr);
    check("invalid_saved_view_ignored",testState("invalid.hjpx"));

    // Exercise the actual toolbar and mouse handlers, including an empty track
    // above a populated one. A missing clip must never redirect the first note.
    using Tool = PianoRollComponent::Tool;
    using Action = PianoRollComponent::DrawAction;
    pianoRoll.setDrawAction(Action::pitchCurve);
    const auto event = [&](juce::Point<float> at, juce::Point<float> down)
    {
        return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), at,
            juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier), 0,0,0,0,0, &pianoRoll,&pianoRoll,
            juce::Time::getCurrentTime(), down, juce::Time::getCurrentTime(), 1, at != down);
    };
    for (const auto mode : { UtauMode::classic, UtauMode::jie, UtauMode::mou })
    {
        ProjectData score;
        TrackData lane;
        lane.id = "draw"; lane.trackType = TrackType::utau; lane.compose = true;
        lane.pitchAlgorithm = PitchAlgorithm::utau; lane.utauMode = mode;
        score.tracks = {lane, song.tracks.front()};
        project.resetDocument(score); project.dispatchPendingMessages(); pianoRoll.diagnosticRefresh();
        diagnosticSelectTrack(lane.id); resized();
        const auto test = [&](const char* name, bool result)
        { check(("draw_" + juce::String(int(mode)) + "_" + name).toRawUTF8(), result); };
        test("voicebank_without_notes", utauVoicebankButton.isEnabled() && utauVoicebankButton.isVisible()
            && utauVoicebankButton.onClick && !spliceButton.isVisible());
        test("between_wrench_and_arrow", drawNoteButton.isVisible() && drawNoteButton.isEnabled()
            && drawNoteButton.getWidth() > 0 && wrenchButton.getRight() <= drawNoteButton.getX()
            && drawNoteButton.getRight() <= noteEditButton.getX() && drawNoteButton.getY() == noteEditButton.getY());
        const auto initial = project.revisionNumber();
        drawNoteButton.onClick();
        test("independent_of_pencil", pianoRoll.currentTool() == Tool::drawNote && drawNoteButton.getToggleState()
            && !drawButton.getToggleState() && !noteEditButton.getToggleState() && pianoRoll.drawAction() == Action::pitchCurve);
        if (mode == UtauMode::classic)
        {
            auto image = createComponentSnapshot(wrenchButton.getBounds().getUnion(lineButton.getBounds()).expanded(3), true, 2.f);
            auto stream = folder.getChildFile("utau-draw-toolbar.png").createOutputStream();
            test("toolbar_snapshot", stream && image.isValid() && juce::PNGImageFormat().writeImageToStream(image,*stream));
        }
        pianoRoll.setPixelsPerSecond(200.f); pianoRoll.setRowHeight(24.f);
        pianoRoll.setDrawLengthDivision(64); pianoViewport.setViewPosition(0,0);
        const juce::Point<float> from(pianoRoll.diagnosticEdgeX(.51), pianoRoll.diagnosticYForMidi(64)+5.f);
        const auto to = from.translated(85.f, 0.f);
        pianoRoll.mouseDown(event(from,from)); pianoRoll.mouseDrag(event(to,from));
        test("preview_only", pianoRoll.diagnosticDrawingNote() && pianoRoll.diagnosticDrawnLength() > .35
            && project.revisionNumber() == initial && project.snapshot().tracks[0].clips.empty());
        pianoRoll.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey));
        pianoRoll.mouseUp(event(to,from));
        test("cancel_no_clip", project.revisionNumber() == initial && project.snapshot().tracks[0].clips.empty());
        pianoRoll.mouseDown(event(from,from)); pianoRoll.mouseDrag(event(to,from));
        const auto start = pianoRoll.diagnosticDrawnStart(), length = pianoRoll.diagnosticDrawnLength();
        pianoRoll.mouseUp(event(to,from));
        project.dispatchPendingMessages(); pianoRoll.diagnosticRefresh();
        const auto written = project.snapshot();
        const auto firstFingerprint = project.contentFingerprint();
        const auto& clips = written.tracks[0].clips;
        const auto* note = clips.size() == 1 && clips[0].notes.size() == 1 ? &clips[0].notes[0] : nullptr;
        test("one_empty_note", note && note->label.isEmpty() && note->midiNote == 64.f
            && std::abs(note->startSeconds-start) < 1.e-6 && std::abs(note->durationSeconds-length) < 1.e-6
            && written.tracks[1].clips[0].notes.size() == 1 && project.revisionNumber() == initial + 1);
        const auto again = to.translated(92.f, -24.f);
        pianoRoll.mouseDown(event(again,again)); pianoRoll.mouseUp(event(again,again));
        const auto second = project.snapshot();
        test("draw_again", second.tracks[0].clips.size() == 1 && second.tracks[0].clips[0].notes.size() == 2);
        test("undo_second", project.undo() && project.contentFingerprint() == firstFingerprint);
        test("undo_first_removes_seed", project.undo() && project.snapshot().tracks[0].clips.empty());
        project.dispatchPendingMessages(); pianoRoll.diagnosticRefresh();
        drawButton.onClick();
        test("pencil_restored", pianoRoll.currentTool() == Tool::draw && pianoRoll.drawAction() == Action::pitchCurve
            && !drawNoteButton.getToggleState());
        drawNoteButton.onClick(); pianoRoll.mouseDown(event(from,from));
        diagnosticSelectTrack("a"); resized(); pianoRoll.mouseUp(event(to,from));
        test("native_switch_cancels", !drawNoteButton.isVisible() && pianoRoll.currentTool() != Tool::drawNote
            && project.snapshot().tracks[0].clips.empty());
    }
    for (const auto type : { TrackType::diffSinger, TrackType::utau })
    {
        ProjectData blocked;
        TrackData track; track.id = "blocked"; track.trackType = type; track.pitchAlgorithm = PitchAlgorithm::utau;
        track.compose = true; track.accompaniment = type == TrackType::utau;
        blocked.tracks.push_back(track);
        project.resetDocument(blocked); project.dispatchPendingMessages(); pianoRoll.diagnosticRefresh();
        diagnosticSelectTrack(track.id); resized();
        drawNoteButton.onClick();
        check(track.accompaniment ? "draw_hidden_accompaniment" : "draw_hidden_diffsinger",
            !drawNoteButton.isVisible() && !drawNoteButton.isEnabled() && pianoRoll.currentTool() != Tool::drawNote
            && project.addNoteFrom({},.1,.2,60,track.id).isEmpty());
    }
    return ok;
}

inline void MainComponent::diagnosticSavePoint(const juce::File& folder,std::function<void(bool)> done)
{
    stopTimer();
    if(folder.exists()||folder.createDirectory().failed()){done(false);return;}
    auto success=std::make_shared<bool>(true);
    const auto check=[success](const char* name,bool pass){*success&=pass;std::cout<<name<<'='<<pass<<std::endl;};
    if(juce::SystemStats::getEnvironmentVariable("HACHI_TEST_SETTINGS_DIR",{}).isEmpty()){done(false);return;}
    check("startup_blank_clean",!hasUnsavedProject());
    const auto approvals=std::make_shared<int>(0);
    requestClose([approvals]{++*approvals;});
    check("blank_exits_without_prompt",*approvals==1&&!unsavedCheckPending);
    ProjectData song;song.name="before-save";project.resetDocument(song);
    const auto prior=folder.getChildFile("prior.hjpx");
    if(!saveProjectTo(prior)){done(false);return;}
    project.addTrack("unsaved");
    check("undo_saved_clean",project.undo()&&!hasUnsavedProject());
    requestClose([approvals]{++*approvals;});
    check("undo_to_save_skips_close_prompt",*approvals==2&&!unsavedCheckPending);
    check("redo_dirty",project.redo()&&hasUnsavedProject());
    project.resetDocument(song);currentProjectFile=juce::File{};
    const auto file=folder.getChildFile("frozen.hjpx");
    saveProjectAsync(file,[this,file,check,success,done](bool mayClose){
        ProjectModel disk;juce::String error;
        check("save_while_editing_cannot_approve_close",!mayClose&&hasUnsavedProject()&&currentProjectFile==file);
        check("disk_contains_only_captured_state",disk.load(file,error)&&disk.snapshot().name=="before-save");
        check("undo_to_async_save_clean",project.undo()&&!hasUnsavedProject());
        check("redo_to_newer_edit_dirty",project.redo()&&hasUnsavedProject());
        auto approved=std::make_shared<bool>(false);
        requestClose([approved]{*approved=true;});auto dialog=unsavedProjectDialog;
        requestClose([approved]{*approved=true;});
        check("one_prompt_for_repeated_close",dialog&&dialog==unsavedProjectDialog.getComponent()&&unsavedCheckPending);
        if(!dialog){done(false);return;}
        project.addTrack("later edit");dialog->exitModalState(2);
        juce::MessageManager::callAsync([this,file,approved,check,success,done]{
            check("stale_discard_cannot_close_new_edit",!*approved&&!unsavedCheckPending&&hasUnsavedProject());
            ProjectData pending;TrackData track;track.id="importing";track.trackType=TrackType::hachi;track.pitchAlgorithm=PitchAlgorithm::mld5;
            ClipData c;c.id="pending";c.durationSeconds=c.sourceDurationSeconds=1;track.clips={c};pending.tracks={track};project.resetDocument(pending);
            const auto destination=file.getSiblingFile("before-segmentation.hjpx");
            saveProjectAsync(destination,[this,destination,check,success,done](bool mayClose){
                ProjectModel previous;juce::String error;
                check("late_segmentation_blocks_save_and_close",!mayClose&&hasUnsavedProject()&&!project.canUndo());
                check("inflight_save_does_not_include_later_notes",previous.load(destination,error)&&previous.snapshot().tracks.front().clips.front().notes.empty());
                check("resave_includes_analysis_and_cleans",saveProjectTo(destination)&&!hasUnsavedProject()&&previous.load(destination,error)
                    &&previous.snapshot().tracks.front().clips.front().notes.size()==1);
                if(juce::SystemStats::getEnvironmentVariable("HACHI_TEST_SETTINGS_DIR",{}).isEmpty()){done(false);return;}
                currentProjectFile=juce::File{};project.resetDocument();markCurrentSaved();project.addTrack("pending TTS");
                const auto staging=pendingTtsMaterials();
                if(staging==juce::File{}||staging.exists()||!staging.createDirectory()||!staging.getChildFile("fixture.wav").replaceWithText("fixture")){done(false);return;}
                auto close=std::make_shared<bool>(false);requestClose([close]{*close=true;});
                if(!unsavedProjectDialog){done(false);return;}unsavedProjectDialog->exitModalState(2);
                juce::MessageManager::callAsync([this,staging,close,check,success,done]{
                    check("discard_project_asks_separately_for_tts",!*close&&unsavedCheckPending&&unsavedProjectDialog);
                    if(!unsavedProjectDialog){done(false);return;}
                    unsavedProjectDialog->exitModalState(0);
                    juce::MessageManager::callAsync([this,staging,close,check,success,done]{
                        check("cancel_tts_keeps_document_and_staging",!*close&&!unsavedCheckPending&&hasUnsavedProject()&&staging.getChildFile("fixture.wav").existsAsFile());
                        askToKeepTtsMaterials([close]{*close=true;});if(!unsavedProjectDialog){done(false);return;}
                        project.addTrack("changed during prompt");unsavedProjectDialog->exitModalState(2);
                        juce::MessageManager::callAsync([this,staging,close,check,success,done]{
                            check("stale_tts_discard_cannot_close",!*close&&!unsavedCheckPending);
                            const auto frozen=project.savePoint();
                            newProject();
                            if(!unsavedProjectDialog){done(false);return;}
                            unsavedProjectDialog->exitModalState(0);
                            juce::MessageManager::callAsync([this,staging,frozen,check,success,done]{
                                check("cancel_new_keeps_document_and_original",!unsavedCheckPending&&project.savePoint()==frozen
                                    &&pendingTtsMaterials()==staging&&staging.getChildFile("fixture.wav").loadFileAsString()=="fixture");
                                newProject();
                                if(!unsavedProjectDialog){done(false);return;}
                                unsavedProjectDialog->exitModalState(2);
                                juce::MessageManager::callAsync([this,staging,frozen,check,success,done]{
                                    if(!unsavedProjectDialog){done(false);return;}
                                    auto* materialPrompt=unsavedProjectDialog.getComponent();newProject();
                                    check("repeat_new_preserves_second_prompt",unsavedProjectDialog.getComponent()==materialPrompt);
                                    materialPrompt->exitModalState(0);
                                    juce::MessageManager::callAsync([this,staging,frozen,check,success,done]{
                                        check("cancel_material_choice_aborts_new",!unsavedCheckPending&&project.savePoint()==frozen
                                            &&pendingTtsMaterials()==staging&&staging.getChildFile("fixture.wav").loadFileAsString()=="fixture");
                                        if(!*success){done(false);return;}
                                        diagnosticMaterialSwitch(staging,done);
                                    });
                                });
                            });
                        });
                    });
                });
            });
            NoteData note;note.id="late";note.durationSeconds=1;note.midiNote=60;
            check("segmentation_after_snapshot_accepted",project.setClipNotesIfEmpty(c.id,{note}));
        });
    });
    song.name="after-save";project.replace(song);
}

inline void MainComponent::diagnosticMaterialSwitch(const juce::File& staging,std::function<void(bool)> done)
{
    const auto wav=staging.getChildFile("fixture.wav"),otto=staging.getChildFile("otto.ini");
    const auto root=juce::File(juce::SystemStats::getEnvironmentVariable("HACHI_TEST_SETTINGS_DIR",{})).getChildFile("switch-check-"+juce::Uuid().toString());
    if(root.exists()||root.createDirectory().failed()||!otto.replaceWithText("fixture-annotation")){done(false);return;}
    const auto preserved=[wav,otto]{return wav.loadFileAsString()=="fixture"&&otto.loadFileAsString()=="fixture-annotation";};
    const auto point=project.savePoint();const auto count=std::make_shared<int>(0);
    const auto unexpected=[count]{++*count;};
    const auto check=[](const char* key,bool pass){std::cout<<key<<'='<<pass<<std::endl;return pass;};
    unsavedCheckPending=true;
    finishTtsMaterialChoice({},staging,point,unexpected,{});
    if(!check("picker_cancel_releases_guard",!*count&&!unsavedCheckPending&&project.savePoint()==point&&preserved())){done(false);return;}
    unsavedCheckPending=true;
    finishTtsMaterialChoice(staging,staging,point,unexpected,[=,this](juce::String error){
        if(!check("failed_export_blocks_switch",error.isNotEmpty()&&!*count&&!unsavedCheckPending&&project.savePoint()==point&&preserved())){done(false);return;}
        unsavedCheckPending=true;
        finishTtsMaterialChoice(root,staging,point,unexpected,[=,this](juce::String stale){
            if(!check("edit_during_export_blocks_switch",stale.isEmpty()&&!*count&&!unsavedCheckPending&&project.savePoint()!=point&&preserved())){done(false);return;}
            const auto folder=root.getChildFile("accepted");
            if(folder.createDirectory().failed()){done(false);return;}
            unsavedCheckPending=true;
            finishTtsMaterialChoice(folder,staging,project.savePoint(),[=,this]{
                ++*count;
                const auto exported=folder.getChildFile(juce::String::fromUTF8("无中生有"));
                if(!check("export_continues_once_and_preserves_both",*count==1&&!unsavedCheckPending&&preserved()
                    &&exported.getChildFile("fixture.wav").hasIdenticalContentTo(wav)&&exported.getChildFile("otto.ini").hasIdenticalContentTo(otto))){done(false);return;}
                const auto first=root.getChildFile("first.hjpx"),second=root.getChildFile("second.hjpx");
                ProjectModel target;ProjectData data;data.name="second";target.resetDocument(data);juce::String reason;
                if(!target.save(second,reason)){done(false);return;}
                data.name="first";project.resetDocument(data);currentProjectFile=juce::File{};
                if(!saveProjectTo(first)){done(false);return;}
                data.name="edited-first";project.replace(data);
                performWithUnsavedCheck([=,this]{
                    ProjectModel disk;juce::String issue;
                    const bool saved=disk.load(first,issue)&&disk.snapshot().name=="edited-first"&&!projectSavePending&&!unsavedCheckPending;
                    const bool opened=saved&&loadProjectFile(second,false,false)&&currentProjectFile==second&&project.snapshot().name=="second"&&!hasUnsavedProject();
                    done(check("save_completed_before_open",opened&&preserved()&&++*count==2));
                });
                if(!unsavedProjectDialog){done(false);return;}
                unsavedProjectDialog->exitModalState(1);
            },[done](juce::String){done(false);});
        });
        project.addTrack("edit before delivery");
    });
}

inline bool MainComponent::diagnosticProjectSafety(const juce::File& folder)
{
    folder.createDirectory(); stopTimer(); bool ok=true;
    const auto check=[&](const char* name,bool pass){ok=ok&&pass;std::cout<<name<<'='<<pass<<std::endl;};
    const auto bytes=[](const juce::File& f){juce::MemoryBlock b;f.loadFileAsData(b);return b;};
    const auto file=folder.getChildFile(juce::String::fromUTF8("工程.hjpx"));
    const auto backup=projectio::backupFile(file);
    const auto media=folder.getChildFile("source.wav");media.replaceWithText("fixture");
    const auto make=[&](const char* name)
    {
        ProjectData d;d.name=name;TrackData t;t.id="voice";t.name=name;t.compose=false;
        ClipData c;c.id="clip";c.durationSeconds=c.sourceDurationSeconds=2;c.sourceFile=media;
        c.showNoteHints=true;c.showNormalDisplay=true;c.gainEnvelope={{0,0},{2,-6}};
        ClipData part=c;part.id="part";part.notes.clear();c.parts.push_back(part);
        NoteData n;n.id="note";n.label="bang";n.durationSeconds=1;n.midiNote=62;
        n.utauFlags="g-20B15";n.utauFlagCurveEnabled=true;n.utauFlagCurves={{"g",{{0,-10},{1,20}}}};
        n.diffSingerPitchReference={{0,61},{.5,62.5f},{1,62}};
        n.pitchControlPoints={{0,62},{1,63}};n.diffSingerTiming="{\"b\":-0.08}";
        c.notes.push_back(n);t.clips.push_back(c);d.tracks.push_back(t);return d;
    };
    auto a=make("DOCUMENT-A"),b=make("DOCUMENT-B"),c=make("DOCUMENT-C");
    juce::String error;ProjectModel model;
    model.resetDocument(a);model.replace(b);
    check("ordinary_edit_remains_undoable",model.undo()&&model.snapshot().name==a.name);
    check("ordinary_edit_redo",model.redo()&&model.snapshot().name==b.name);
    model.undo();model.resetDocument(b);
    check("new_document_clears_undo_and_redo",!model.canUndo()&&!model.canRedo()&&!model.undo());
    model.replace(c);check("new_document_edits_undo_only_to_itself",model.undo()&&model.snapshot().name==b.name&&!model.undo());
    model.clear();check("new_blank_cannot_restore_previous_document",model.snapshot().tracks.empty()&&!model.canUndo()&&!model.canRedo());
    model.resetDocument(a);check("first_save_unicode_path",model.save(file,error)&&error.isEmpty());
    const auto aBytes=bytes(file);check("first_save_needs_no_backup",!backup.exists());
    model.replace(b);check("second_save_succeeds",model.save(file,error));const auto bBytes=bytes(file);
    check("backup_is_exact_previous_version",bytes(backup)==aBytes);
    ProjectModel loaded;check("new_project_load_succeeds",loaded.load(file,error)&&error.isEmpty());
    check("save_load_flags_refs_envelopes_and_parts",loaded.contentFingerprint()==model.contentFingerprint());
    loaded.replace(c);loaded.undo();check("history_exists_before_reload",loaded.canRedo());
    check("successful_load_discards_old_history",loaded.load(file,error)&&!loaded.canUndo()&&!loaded.canRedo());
    loaded.replace(c);const auto beforeBad=loaded.contentFingerprint();const auto revision=loaded.revisionNumber();
    const auto bad=folder.getChildFile("truncated.hjpx");bad.replaceWithData(bBytes.getData(),bBytes.getSize()/2);
    check("truncated_project_is_rejected",!loaded.load(bad,error));
    check("failed_load_keeps_content_revision_and_history",loaded.contentFingerprint()==beforeBad&&loaded.revisionNumber()==revision&&loaded.canUndo());
    check("undo_still_works_after_failed_load",loaded.undo()&&loaded.snapshot().name==b.name);
    check("backup_itself_loads",loaded.load(backup,error)&&loaded.snapshot().name==a.name);
    model.replace(c);check("third_save_rotates_backup",model.save(file,error)&&bytes(backup)==bBytes);
    const auto cBytes=bytes(file);
    file.replaceWithData(cBytes.getData(),cBytes.getSize()/2);const auto corrupt=bytes(file);
    check("refuse_overwriting_corrupt_project",!model.save(file,error)&&error.isNotEmpty());
    check("corrupt_original_and_last_good_backup_preserved",bytes(file)==corrupt&&bytes(backup)==bBytes);
    file.replaceWithData(cBytes.getData(),cBytes.getSize());
    const auto blocker=folder.getChildFile("not-a-directory");blocker.replaceWithText("keep");
    check("write_failure_is_reported",!model.save(blocker.getChildFile("project.hjpx"),error)&&error.isNotEmpty());
    check("write_failure_keeps_unrelated_file",blocker.loadFileAsString()=="keep");
    const auto failDir=folder.getChildFile("backup-failure");failDir.createDirectory();
    const auto failFile=failDir.getChildFile("project.hjpx");model.resetDocument(a);model.save(failFile,error);
    projectio::backupFile(failFile).createDirectory();const auto failOriginal=bytes(failFile);
    const auto fileCount=failDir.findChildFiles(juce::File::findFiles,false).size();model.replace(b);
    check("backup_failure_aborts_main_save",!model.save(failFile,error));
    check("backup_failure_preserves_original_and_cleans_temps",bytes(failFile)==failOriginal&&failDir.findChildFiles(juce::File::findFiles,false).size()==fileCount);
    const auto readonly=folder.getChildFile("readonly.hjpx");model.resetDocument(a);model.save(readonly,error);
    const auto roBytes=bytes(readonly);const auto roSet=readonly.setReadOnly(true);model.replace(b);
    const auto roSaved=model.save(readonly,error);readonly.setReadOnly(false);
    check("replacement_failure_reported",roSet&&!roSaved&&error.isNotEmpty());
    check("replacement_failure_preserves_original_and_backup",bytes(readonly)==roBytes&&bytes(projectio::backupFile(readonly))==roBytes);
    const auto recRoot=folder.getChildFile("Recovery");juce::File abandoned;
    {
        ProjectRecovery recovery(recRoot);model.resetDocument(b);abandoned=recovery.currentFile();
        check("recovery_capture_starts",recovery.capture(model,file));recovery.finish();
        const auto tree=projectio::validatedTree(bytes(abandoned));
        check("recovery_contains_timestamp_and_original_path",tree["recoverySavedAt"].toString().isNotEmpty()&&tree["recoveryOriginalFile"].toString()==file.getFullPathName());
        check("autosave_never_overwrites_original",bytes(file)==cBytes);
        check("autosave_keeps_all_project_data",loaded.load(abandoned,error)&&loaded.contentFingerprint()==model.contentFingerprint());
        const auto rd=loaded.snapshot();check("recovery_media_and_merged_part_paths_resolve",rd.tracks[0].clips[0].sourceFile==media&&rd.tracks[0].clips[0].parts[0].sourceFile==media);
        check("own_active_recovery_not_offered",recovery.entries().empty());
        const auto blocked=std::async(std::launch::async,[&]{ProjectRecovery other(recRoot);return other.entries().empty();}).get();
        check("another_active_session_is_not_offered",blocked);
    }
    check("unapproved_shutdown_keeps_recovery",abandoned.existsAsFile());
    ProjectRecovery scanner(recRoot);const auto entries=scanner.entries();
    check("next_session_finds_interrupted_project",entries.size()==1&&entries[0].file==abandoned&&entries[0].original==file);
    {
        ProjectRecovery timer(folder.getChildFile("TimerRecovery"));auto now=juce::Time::getMillisecondCounterHiRes()+31000;
        timer.tick(model,{},false,now);check("clean_project_does_not_autosave",!timer.busy()&&!timer.currentFile().exists());
        timer.tick(model,{},true,now+31000);timer.finish();check("dirty_unnamed_project_autosaves",timer.currentFile().existsAsFile());
        const auto saved=bytes(timer.currentFile());timer.tick(model,{},true,now+62000);
        check("unchanged_revision_not_rewritten",!timer.busy()&&bytes(timer.currentFile())==saved);
        model.replace(c);timer.tick(model,{},true,now+93000);timer.finish();
        check("new_revision_captured",loaded.load(timer.currentFile(),error)&&loaded.snapshot().name==c.name);
        model.replace(a);timer.capture(model,{});timer.discard();
        check("discard_waits_for_pending_writer_and_removes_snapshot",!timer.busy()&&!timer.currentFile().exists());
    }
    {
        auto raw=make("pending");auto& lane=raw.tracks.front();lane.compose=true;lane.trackType=TrackType::hachi;lane.pitchAlgorithm=PitchAlgorithm::mld5;
        auto& clip=lane.clips.front();clip.parts.clear();clip.notes.clear();
        ProjectModel imports;imports.resetDocument(raw);const auto empty=imports.savePoint();
        ProjectRecovery timer(folder.getChildFile("ImportRecovery"));const auto now=juce::Time::getMillisecondCounterHiRes()+31000;
        timer.tick(imports,{},true,now);timer.finish();
        NoteData detected;detected.id="detected";detected.durationSeconds=2;detected.midiNote=detected.sourceMidiCenter=60;
        detected.sourcePitchMeasured=true;detected.contour={{0,0,0,true},{1,10,10,true},{2,0,0,true}};
        check("analysis_completes_import_without_undo",imports.setClipAudioAnalysis(clip.id,{detected},clip,imports.documentIdentity())
            &&imports.savePoint()!=empty&&!imports.canUndo());
        timer.tick(imports,{},true,now+31000);timer.finish();ProjectModel restored;
        check("recovery_rewrites_after_segmentation",restored.load(timer.currentFile(),error)&&!restored.snapshot().tracks.front().clips.front().notes.empty());
        imports.resetDocument(raw);const auto original=imports.savePoint();imports.setTempo(140,4,4);imports.setClipGain(clip.id,.5f);
        imports.setTrackName(lane.id,"new name");imports.undo();
        check("late_import_between_undo_and_redo",imports.setClipAudioAnalysis(clip.id,{detected},clip,imports.documentIdentity())&&imports.canRedo());
        const auto measured=imports.savePoint();
        const auto populated=[&]{const auto d=imports.snapshot();const auto& current=d.tracks.front().clips.front();return current.nativeSourcePitchComplete&&!current.notes.empty()&&current.notes.front().id==detected.id;};
        check("redo_keeps_imported_notes",imports.redo()&&populated()&&imports.undo()&&imports.savePoint()==measured);
        check("undo_mixes_delta_and_completed_import",imports.undo()&&populated()&&imports.undo()&&populated()&&!imports.canUndo()&&imports.savePoint()!=original);
        const auto dirty=imports.savePoint();check("completed_history_steps_have_distinct_savepoints",imports.redo()&&imports.savePoint()!=dirty&&imports.undo()&&imports.savePoint()==dirty);
        imports.resetDocument(raw);auto other=raw;other.tracks.front().clips.front().sourceFile=folder.getChildFile("other-source.wav");imports.replace(other);
        check("source_change_stops_history_propagation",imports.setClipNotesIfEmpty(clip.id,{detected})&&imports.undo()&&imports.snapshot().tracks.front().clips.front().notes.empty());
        timer.discard();
    }
    const auto unrelated=recRoot.getChildFile("other.hjpx");ProjectModel::saveRecoverySnapshot(a,unrelated,{},error);
    projectRecovery=std::make_unique<ProjectRecovery>(recRoot);project.resetDocument(a);currentProjectFile=file;markCurrentSaved();
    check("gui_recovery_restore_succeeds",!entries.empty()&&restoreProjectRecovery(entries[0]));
    check("gui_recovery_is_unnamed_dirty_new_document",currentProjectFile==juce::File{}&&savedProjectRevision!=project.revisionNumber()&&!project.canUndo()&&project.snapshot().name==b.name);
    check("recovery_source_kept_until_explicit_save",abandoned.existsAsFile());
    project.replace(c);projectRecovery->capture(project,{});projectRecovery->finish();const auto own=projectRecovery->currentFile();
    check("restored_changes_also_get_recovery",own.existsAsFile());
    const auto failedSave=saveProjectTo(blocker.getChildFile("gui.hjpx"));
    check("gui_failed_save_preserves_dirty_path_and_recoveries",!failedSave&&currentProjectFile==juce::File{}&&savedProjectRevision!=project.revisionNumber()&&own.existsAsFile()&&abandoned.existsAsFile());
    if(auto* modal=juce::Component::getCurrentlyModalComponent())modal->exitModalState(0);
    const auto recovered=folder.getChildFile("recovered.hjpx");check("gui_successful_save",saveProjectTo(recovered));
    check("gui_save_clears_only_its_own_recovery",!own.exists()&&!abandoned.exists()&&unrelated.existsAsFile());
    check("gui_saved_revision_and_path_match",currentProjectFile==recovered&&savedProjectRevision==project.revisionNumber());
    project.replace(b);check("gui_open_project_succeeds",loadProjectFile(file));
    check("gui_open_resets_undo_and_keeps_correct_path",currentProjectFile==file&&project.snapshot().name==c.name&&!project.canUndo()&&!project.canRedo());
    project.replace(a);check("gui_edit_after_load_undo_stays_in_document",project.undo()&&project.snapshot().name==c.name&&!project.undo());
    check("undo_to_loaded_state_clean_without_rewinding_revision",!hasUnsavedProject()&&savedProjectRevision<project.revisionNumber());
    check("redo_after_saved_state_dirty",project.redo()&&hasUnsavedProject());
    check("save_on_history_branch",saveProjectTo(folder.getChildFile("history.hjpx"))&&!hasUnsavedProject());
    check("undo_away_from_save_dirty",project.undo()&&hasUnsavedProject());
    check("redo_to_save_clean",project.redo()&&!hasUnsavedProject());
    project.undo();project.replace(b);
    check("different_edit_at_equal_history_depth_dirty",hasUnsavedProject()&&!project.canRedo());
    ProjectModel::SavePoint token;std::uint64_t captured=0;
    auto snapshot=project.persistenceSnapshot(token,captured);project.replace(c);
    check("frozen_snapshot_and_token",snapshot.name==b.name&&captured<project.revisionNumber()&&token!=project.savePoint());
    check("undo_restores_captured_identity",project.undo()&&project.savePoint()==token&&project.revisionNumber()>captured);
    project.setAssetManagerVisible(true);project.replace(a);
    check("undo_cannot_erase_independent_panel_change",project.undo()&&project.savePoint()!=token);
    project.setAssetManagerVisible(snapshot.assetManagerVisible);
    check("restored_panel_rejoins_saved_identity",project.savePoint()==token);
    markCurrentSaved();newProject();
    check("gui_new_project_has_no_previous_history_or_path",!project.canUndo()&&!project.canRedo()&&currentProjectFile==juce::File{}&&project.snapshot().tracks.empty());
    project.replace(a);currentProjectFile=file;replaceImportedProject(b);
    check("replacement_import_cannot_overwrite_previous_path",currentProjectFile==juce::File{}&&savedProjectRevision!=project.revisionNumber()&&!project.canUndo()&&project.snapshot().name==b.name);
    check("import_is_unsaved",hasUnsavedProject());
    projectRecovery->capture(project,{});projectRecovery->finish();markCurrentSaved();bool closed=false;
    requestClose([&]{closed=true;});check("approved_close_removes_own_snapshot",closed&&!projectRecovery->currentFile().exists()&&unrelated.existsAsFile());
    projectRecovery.reset();
    project.resetDocument();setAssetManagerVisible(false);
    markCurrentSaved();
    showAssetManager();
    check("asset_panel_toggle_is_saved_dirty_state_without_undo",assetManagerVisible
        &&project.snapshot().assetManagerVisible&&project.revisionNumber()!=savedProjectRevision&&!project.canUndo());
    const auto panelOpen=folder.getChildFile("panel-open.hjpx");
    check("asset_panel_open_save",saveProjectTo(panelOpen));
    const auto cleanRevision=project.revisionNumber();
    project.setAssetManagerVisible(true);
    check("asset_panel_unchanged_setting_keeps_clean_revision",project.revisionNumber()==cleanRevision);
    showAssetManager();
    const auto panelClosed=folder.getChildFile("panel-closed.hjpx");
    check("asset_panel_closed_save",!assetManagerVisible&&saveProjectTo(panelClosed));
    check("asset_panel_load_open_restores_component",loadProjectFile(panelOpen)&&assetManagerVisible
        &&assetManager!=nullptr&&assetManager->isVisible()&&assetManagerResizer->isVisible()
        &&project.revisionNumber()==savedProjectRevision);
    check("asset_panel_load_closed_hides_component",loadProjectFile(panelClosed)&&!assetManagerVisible
        &&!assetManager->isVisible()&&!assetManagerResizer->isVisible());
    ProjectModel fresh;
    check("asset_panel_fresh_model_reads_disk",fresh.load(panelOpen,error)&&fresh.snapshot().assetManagerVisible);
    auto legacy=projectio::validatedTree(bytes(panelOpen));legacy.removeProperty("assetManagerVisible",nullptr);
    juce::MemoryOutputStream legacyBytes;legacy.writeToStream(legacyBytes);
    const auto legacyFile=folder.getChildFile("panel-legacy.hjpx");
    legacyFile.replaceWithData(legacyBytes.getData(),legacyBytes.getDataSize());
    loadProjectFile(panelOpen);
    check("asset_panel_legacy_missing_field_defaults_closed",loadProjectFile(legacyFile)&&!assetManagerVisible);
    showAssetManager();project.addTrack("undo fixture");showAssetManager();
    check("asset_panel_music_undo_preserves_visibility",project.undo()&&!project.snapshot().assetManagerVisible);
    showAssetManager();
    check("asset_panel_toggle_preserves_music_redo",project.redo()&&project.snapshot().assetManagerVisible);
    const auto panelRecovery=folder.getChildFile("panel-recovery.hjpx");
    check("asset_panel_recovery_keeps_state",ProjectModel::saveRecoverySnapshot(project.snapshot(),panelRecovery,{},error)
        &&fresh.load(panelRecovery,error)&&fresh.snapshot().assetManagerVisible);
    markCurrentSaved();newProject();
    check("asset_panel_new_project_defaults_closed",!assetManagerVisible&&!project.snapshot().assetManagerVisible);
    return ok;
}
}
