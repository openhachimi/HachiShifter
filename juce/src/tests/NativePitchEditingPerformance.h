#pragma once
#include "../PianoRollComponent.h"
#include "../AudioEngine.h"
#include <juce_cryptography/juce_cryptography.h>
#include <iostream>
#include <algorithm>
#include <cmath>
#if JUCE_WINDOWS
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#ifdef near
#undef near
#endif
#ifdef far
#undef far
#endif
#ifdef small
#undef small
#endif
#endif

namespace hachi
{
// Real input remains read-only. --native-peer measures dispatched OS-window
// paints; the default is explicitly a software offscreen correctness oracle.
inline bool runNativePitchEditingPerformance(const juce::File& input,const juce::File& output,
    bool enforceBudget=false,bool nativePeer=false,bool softwarePeer=false,bool verifyVisible=false)
{
    if(output.createDirectory().failed())return false;
    juce::String error,log;bool ok=true;
    const auto check=[&](const juce::String& name,bool pass){ok&=pass;log+=name+"="+(pass?"PASS":"FAIL")+"\n";std::cout<<name<<"="<<pass<<std::endl;};
    const auto now=[]{return juce::Time::getMillisecondCounterHiRes();};
    const auto inputSHA=juce::SHA256(input).toHexString();
    ProjectModel model;check("real_input_loaded",model.load(input,error));if(!ok)return false;
    const auto base=model.snapshot();std::size_t notes=0,points=0;for(const auto& t:base.tracks)for(const auto& p:t.clips)for(const auto& n:p.notes){++notes;points+=n.contour.size()+n.pitchControlPoints.size();}
    juce::String trackId,parentId,noteId;double origin=0,duration=0;float nominal=60;
    for(const auto& t:base.tracks)if(trackShowsAllNativeRegions(t))for(const auto& p:t.clips)for(const auto& n:p.notes)
        if(noteId.isEmpty()&&n.label=="ba"&&n.durationSeconds>.4&&n.pronunciationKind==PronunciationKind::normal)
        {trackId=t.id;parentId=p.id;noteId=n.id;origin=p.startSeconds+n.startSeconds;duration=n.durationSeconds;nominal=n.midiNote;}
    check("real_editable_long_ba_found",noteId.isNotEmpty());if(!ok)return false;
    // Opt-in companion fixture, never a fallback for the original candidate
    // check. Retain the real project workload; add an isolated editable lane
    // only in memory, using the same recording and measured note contour.
    std::optional<ProjectData> augmented;
    if(juce::SystemStats::getEnvironmentVariable("HACHI_PROFILE_STANDALONE",{})=="1")
    {
        augmented=base;
        TrackData extra;extra.id="profile-isolated-lane";extra.compose=true;extra.pitchAlgorithm=PitchAlgorithm::mld5;
        for(const auto& t:base.tracks)if(t.id==trackId)for(const auto& c:t.clips)if(c.id==parentId)
            for(const auto& part:expandedClipParts(c))for(const auto& n:part.notes)if(n.id==noteId)
            {
                ClipData sample;sample.id="profile-isolated-clip";sample.startSeconds=3.;sample.sourceFile=part.sourceFile;
                sample.sourceOffsetSeconds=part.sourceOffsetSeconds;sample.sourceDurationSeconds=part.sourceDurationSeconds;
                sample.durationSeconds=part.durationSeconds;sample.sourceTimeMap=part.sourceTimeMap;
                sample.notes={n};sample.notes.front().id="profile-isolated-note";sample.notes.front().clipPartId.clear();
                extra.clips.push_back(std::move(sample));
            }
        check("isolated_fixture_real_source",extra.clips.size()==1&&extra.clips.front().sourceFile.existsAsFile());
        augmented->tracks.insert(augmented->tracks.begin(),std::move(extra));
    }
    struct ProfileWindow final : juce::DocumentWindow
    {
        ProfileWindow():DocumentWindow("HachiShifter pitch-edit performance",juce::Colour(0xff252525),DocumentWindow::closeButton){}
        void closeButtonPressed() override {setVisible(false);}
    };
    I18n strings;PianoRollComponent roll(model,strings);roll.setReadsVoicebankInBackground(false);roll.setPaintDiagnosticEnabled(true);roll.setDiagnosticVisiblePitchReference(verifyVisible);
    roll.onEditRejected = [&](const juce::String& reason) { log += "gesture_rejected=" + reason + "\n"; };
    juce::Viewport viewport;viewport.setBounds(0,0,1280,720);viewport.setViewedComponent(&roll,false);
    roll.setPixelsPerSecond(220);roll.setRowHeight(24);roll.setFocusedTrack(trackId);roll.setFocusedClip(parentId);roll.setShowPitchLine(true);
    std::unique_ptr<ProfileWindow> window;
    if(nativePeer)
    {
        window=std::make_unique<ProfileWindow>();window->setUsingNativeTitleBar(true);window->setContentNonOwned(&viewport,false);window->centreWithSize(1280,760);
        if(auto* peer=window->getPeer())
        {
            const auto engines=peer->getAvailableRenderingEngines();int requested=-1;
            if(softwarePeer)requested=engines.indexOf("Software Renderer");
           #if JUCE_WINDOWS
            else requested=engines.indexOf("Direct2D");
           #endif
            if(requested>=0)peer->setCurrentRenderingEngine(requested);
        }
        window->setVisible(true);
        check("real_window_peer_created",roll.getPeer()!=nullptr);
    }
    const auto engineName=[&](){if(auto* peer=roll.getPeer()){const auto engines=peer->getAvailableRenderingEngines();const auto index=peer->getCurrentRenderingEngine();if(index>=0&&index<engines.size())return engines[index];}return juce::String("offscreen SoftwareImageType; no native peer");};
    juce::String outputAdapter;
   #if JUCE_WINDOWS
    if(auto* peer=roll.getPeer())
    {
        MONITORINFOEXW monitor{};monitor.cbSize=sizeof(monitor);
        if(GetMonitorInfoW(MonitorFromWindow(static_cast<HWND>(peer->getNativeHandle()),MONITOR_DEFAULTTONEAREST),&monitor))
            for(DWORD i=0;;++i)
            {
                DISPLAY_DEVICEW device{};device.cb=sizeof(device);if(!EnumDisplayDevicesW(nullptr,i,&device,0))break;
                if(juce::String(device.DeviceName)==juce::String(monitor.szDevice)){outputAdapter=juce::String(device.DeviceString);break;}
            }
    }
   #endif
    std::cout<<"rendering_engine="<<engineName()<<" output_adapter="<<outputAdapter<<std::endl;
   #if JUCE_WINDOWS
    if(nativePeer)check("requested_native_engine_active",engineName()==(softwarePeer?"Software Renderer":"Direct2D"));
   #endif
    const auto refresh=[&]{model.dispatchPendingMessages();};
    const auto setView=[&](double time,float midi){viewport.setViewPosition(std::max(0,roll.pixelForSeconds(time)-300),std::max(0,int(roll.diagnosticYForMidi(midi))-300));};
    setView(origin,nominal);
    // JUCE Viewport::getViewArea is in the VIEWED CHILD's coordinates. Do not
    // subtract the scroll offset: that would paint time zero instead of the edit.
    const auto snapshot=[&]{return roll.createComponentSnapshot(viewport.getViewArea(),false,1.f);};
    const auto paint=[&]()->bool
    {
        if(!nativePeer){auto image=snapshot();return image.isValid();}
       #if JUCE_WINDOWS
        const auto previous=roll.diagnosticPaint().count;roll.repaint();
        const auto deadline=now()+10000.;
        while(roll.diagnosticPaint().count==previous&&now()<deadline&&window->isVisible())
        {
            MSG message{};int count=0;
            while(count++<64&&PeekMessageW(&message,nullptr,0,0,PM_REMOVE))
            {if(message.message==WM_QUIT)return false;TranslateMessage(&message);DispatchMessageW(&message);}
            if(roll.diagnosticPaint().count==previous)MsgWaitForMultipleObjectsEx(0,nullptr,5,QS_ALLINPUT,MWMO_INPUTAVAILABLE);
        }
        return roll.diagnosticPaint().count>previous;
       #else
        // Native frame collection requires an asynchronous event-loop harness on
        // this platform; never mislabel an offscreen Image as hardware output.
        return false;
       #endif
    };
    const auto mouse=[&](juce::Point<float> at,juce::Point<float> down){return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(),at,juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier),0,0,0,0,0,&roll,&roll,juce::Time::getCurrentTime(),down,juce::Time::getCurrentTime(),1,at!=down);};
    juce::Array<juce::var> scenarios;
    for(const auto* kind:{"anchor","graph-anchor","track-line"})
    {
        model.resetDocument(base);refresh();roll.setFocusedTrack(trackId);roll.setFocusedClip(parentId);roll.setSelectedNoteIds({noteId});
        roll.setPitchScope(PianoRollComponent::PitchScope::currentTrack);roll.setTool(juce::String(kind)=="track-line"?PianoRollComponent::Tool::line:PianoRollComponent::Tool::points);
        juce::String probeNote=noteId;double probe=origin+duration*.5;juce::Point<float> down;bool found=false;
        const auto controlsStart=now();
        if(juce::String(kind)=="anchor")
        {
            const auto anchors=roll.diagnosticOfferedPitchAnchors(noteId);
            for(std::size_t i=1;i+1<anchors.size();++i){const auto time=origin+anchors[i].timeSeconds;if(time<origin+.05||time>origin+duration-.05)continue;{probe=time;down={roll.diagnosticEdgeX(time),roll.diagnosticYForMidi(anchors[i].targetMidi)};found=true;break;}}
        }
        else if(juce::String(kind)=="graph-anchor")
        {
            for(const auto& c:roll.diagnosticConnectionPitchCurves())if(!found&&c.active&&c.points.size()>2){const int i=int(c.points.size()/2);if(const auto p=roll.diagnosticConnectionPitchPoint(c.connectionId,i)){down=*p;probe=c.points[std::size_t(i)].timeSeconds;probeNote=c.leftNoteId;found=true;}}
        }
        else {down={roll.diagnosticEdgeX(origin+duration*.25),roll.diagnosticYForMidi(nominal+1)};probe=origin+duration*.5;found=true;}
        check(juce::String(kind)+"_editable_control_found",found);if(!found)continue;
        setView(juce::String(kind)=="graph-anchor"?probe:origin,nominal);check(juce::String(kind)+"_initial_paint",paint());
        const auto controlsMs=now()-controlsStart;const auto beforeSHA=ProjectModel::canonicalStateFingerprint(model.snapshot());const auto revision=model.revisionNumber();
        const auto beforePitch=roll.diagnosticPitchLineAt(probeNote,probe);
        // A hidden sample a quarter of the way to the next offered handle: a
        // curve edit moves it with the handle; a single-sample edit leaves a spike.
        double nearProbe=probe;
        if(juce::String(kind)=="anchor")for(const auto& a:roll.diagnosticOfferedPitchAnchors(noteId))if(origin+a.timeSeconds>probe+1.e-6){nearProbe=probe+(origin+a.timeSeconds-probe)*.25;break;}
        const auto beforeNear=roll.diagnosticPitchLineAt(probeNote,nearProbe);
        const auto pressStart=now();roll.mouseDown(mouse(down,down));const auto pressMs=now()-pressStart;
        if (juce::String(kind) == "graph-anchor")
            log += "graph-anchor after mouseDown: " + roll.diagnosticPitchGestureState() + "\n";
        if(juce::String(kind)=="anchor")check("anchor_real_mouseDown_grabs_handle",roll.diagnosticDraggingAnchor());
        juce::Array<juce::var> samples;std::vector<double> frameTimes;juce::Point<float> last=down;
        for(int i=1;i<=12;++i)
        {
            last=juce::String(kind)=="track-line"?juce::Point<float>{roll.diagnosticEdgeX(origin+duration*(.25+.5*i/12.)),roll.diagnosticYForMidi(nominal+1.f+.4f*i/12.f)}:down.translated(0.f,-float(i));
            const auto dragStart=now();roll.mouseDrag(mouse(last,down));const auto dragMs=now()-dragStart;
            const auto paintStart=now();const bool painted=paint();const auto paintMs=now()-paintStart;
            juce::DynamicObject::Ptr sample(new juce::DynamicObject());sample->setProperty("dragMs",dragMs);sample->setProperty("paintWaitMs",paintMs);sample->setProperty("paintCpuMs",roll.diagnosticPaint().cpuMs);sample->setProperty("sharedResolveMs",roll.diagnosticPaint().sharedResolveMs);sample->setProperty("baseSharedMs",roll.diagnosticPaint().baseSharedMs);sample->setProperty("virtualOverlayMs",roll.diagnosticPaint().virtualOverlayMs);{juce::Array<juce::var> stages;for(const auto time:roll.diagnosticPaint().virtualStages)stages.add(time);sample->setProperty("virtualStages",juce::var(stages));sample->setProperty("maximumGroupMembers",juce::int64(roll.diagnosticPaint().maximumGroupMembers));sample->setProperty("continuityPoints",juce::int64(roll.diagnosticPaint().continuityPoints));}sample->setProperty("midiSamplingMs",roll.diagnosticPaint().midiSamplingMs);sample->setProperty("handleQueryMs",roll.diagnosticPaint().handleQueryMs);sample->setProperty("connectionResolveMs",roll.diagnosticPaint().connectionResolveMs);sample->setProperty("sharedRequests",juce::int64(roll.diagnosticPaint().sharedLineRequests));sample->setProperty("sharedResolutions",juce::int64(roll.diagnosticPaint().sharedLineResolutions));sample->setProperty("clipX",roll.diagnosticPaint().clip.getX());sample->setProperty("clipWidth",roll.diagnosticPaint().clip.getWidth());samples.add(juce::var(sample));frameTimes.push_back(dragMs+paintMs);
            check(juce::String(kind)+"_preview_revision_and_paint_"+juce::String(i),painted&&model.revisionNumber()==revision);
            if(verifyVisible)check(juce::String(kind)+"_visible_equals_full_canonical_"+juce::String(i),roll.diagnosticPaint().visibleReferenceMatches);
        }
        if(verifyVisible&&!nativePeer)
        {
            // A partial repaint can cut through an active note or land far
            // from the edited group after a pan. Compare both to full planning.
            const auto area=viewport.getViewArea();
            for(const int delta:{-310,-5,0,69,400,1300,4100})
            {
                const auto strip=area.withX(std::max(0,roll.pixelForSeconds(probe)+delta)).withWidth(48);
                const auto previous=roll.diagnosticPaint().count;
                const auto image=roll.createComponentSnapshot(strip,false,1.f);
                check(juce::String(kind)+"_strip_full_reference_"+juce::String(delta),image.isValid()
                    &&roll.diagnosticPaint().count>previous&&roll.diagnosticPaint().visibleReferenceMatches&&model.revisionNumber()==revision);
            }
        }
        const auto previewPitch=roll.diagnosticPitchLineAt(probeNote,probe);
        if (juce::String(kind) == "graph-anchor")
            log += "graph-anchor before mouseUp: " + roll.diagnosticPitchGestureState() + "\n";
        if(auto stream=output.getChildFile(juce::String(kind)+"-preview-software-oracle.png").createOutputStream())juce::PNGImageFormat().writeImageToStream(snapshot(),*stream);
        const auto releaseStart=now();roll.mouseUp(mouse(last,down));const auto commitMs=now()-releaseStart;
        const auto notifyStart=now();refresh();const auto notifyMs=now()-notifyStart;const auto afterPitch=roll.diagnosticPitchLineAt(probeNote,probe);
        check(juce::String(kind)+"_one_gesture_one_transaction",model.revisionNumber()==revision+1);
        log+=juce::String(kind)+"_preview_vs_commit: before="+juce::String(beforePitch?*beforePitch:-1.f,4)+" preview="+juce::String(previewPitch?*previewPitch:-1.f,4)+" after="+juce::String(afterPitch?*afterPitch:-1.f,4)+"\n";
        check(juce::String(kind)+"_preview_matches_commit",previewPitch&&afterPitch&&std::abs(*previewPitch-*afterPitch)<.001f);
        check(juce::String(kind)+"_pitch_really_changed",beforePitch&&afterPitch&&std::abs(*beforePitch-*afterPitch)>.001f);
        if(juce::String(kind)=="anchor")
        {
            const auto afterNear=roll.diagnosticPitchLineAt(probeNote,nearProbe);
            const auto centre=beforePitch&&afterPitch?*afterPitch-*beforePitch:0.f,near=beforeNear&&afterNear?*afterNear-*beforeNear:0.f;
            log+="anchor_curve_edit: centre_semitones="+juce::String(centre,3)+" quarter_to_next_handle="+juce::String(near,3)+" at "+juce::String((nearProbe-probe)*1000.,1)+"ms\n";
            check("anchor_edit_sounds_as_drawn_not_trimmed",std::abs(centre)>.45f);
            check("anchor_moves_curve_not_spike",nearProbe>probe&&std::abs(centre)>.05f&&near*centre>0.f&&std::abs(near)>=.5f*std::abs(centre));
        }
        const auto undoStart=now();const auto undone=model.undo();refresh();const auto undoMs=now()-undoStart;
        check(juce::String(kind)+"_single_undo_restores_exact_project",undone&&ProjectModel::canonicalStateFingerprint(model.snapshot())==beforeSHA);
        std::sort(frameTimes.begin(),frameTimes.end());const auto p95=frameTimes[std::min(frameTimes.size()-1,std::size_t(std::ceil(frameTimes.size()*.95)-1))];
        if(enforceBudget)check(juce::String(kind)+"_preview_p95_under_100ms",p95<100.);
        juce::DynamicObject::Ptr row(new juce::DynamicObject());row->setProperty("kind",kind);row->setProperty("controlSetupMs",controlsMs);row->setProperty("mouseDownMs",pressMs);row->setProperty("frames",juce::var(samples));row->setProperty("frameP95Ms",p95);row->setProperty("frameMaxMs",frameTimes.back());row->setProperty("mouseUpCommitMs",commitMs);row->setProperty("modelNotificationMs",notifyMs);row->setProperty("undoMs",undoMs);scenarios.add(juce::var(row));
        std::cout<<kind<<" p95="<<p95<<" max="<<frameTimes.back()<<" down="<<pressMs<<" commit="<<commitMs<<" notify="<<notifyMs<<std::endl;
    }
    // --- native note move / edge stretch drag --------------------------------
    // Task card 2 of the perf audit: a native note move/resize repaint used to
    // rebuild the whole project every frame. These scenarios drive the real
    // gesture on the real project, report each frame's cost and the phases the
    // paint diagnostic records, and check the contract the preview exists for:
    // what the drag draws is what mouse-up commits, on the same clock and the
    // same pitch line.
    juce::StringArray insideVirtualGroups, insideTransitions;
    for(const auto& group:base.nativeVirtualGroups)for(const auto& id:group.orderedNoteIds)insideVirtualGroups.add(id);
    for(const auto& annotation:base.logicalTransitions){insideTransitions.add(annotation.evidence.frontNoteId);insideTransitions.add(annotation.evidence.backNoteId);}
    juce::String dragTrackId,dragParentId,dragNoteId;double dragOrigin=0,dragDuration=0,dragProbe=0;float dragNominal=60;
    const auto& dragBase=augmented?*augmented:base;
    for(const auto& lane:dragBase.tracks)
    {
        if(!trackShowsAllNativeRegions(lane)||lane.accompaniment)continue;
        for(const auto& clip:lane.clips)for(const auto& note:clip.notes)
            if(dragNoteId.isEmpty()&&note.pronunciationKind==PronunciationKind::normal
                &&note.durationSeconds>.30&&!insideVirtualGroups.contains(note.id)
                &&!insideTransitions.contains(note.id)
                &&!clip.nativeAudioLinked&&clip.parts.empty())
            {dragTrackId=lane.id;dragParentId=clip.id;dragNoteId=note.id;
             dragOrigin=clip.startSeconds+note.startSeconds;dragDuration=note.durationSeconds;dragNominal=note.midiNote;
             dragProbe=dragOrigin+dragDuration*.5;}
    }
    check("note_drag_candidate_found",dragNoteId.isNotEmpty());
    if(dragNoteId.isNotEmpty())
    for(const auto* kind:{"note-move","note-edge-left","note-edge-right"})
    {
        const juce::String gesture(kind);
        const bool edge=gesture!="note-move";const bool leftEdge=gesture=="note-edge-left";
        model.resetDocument(dragBase);refresh();
        roll.setFocusedTrack(dragTrackId);roll.setFocusedClip(dragParentId);
        roll.setPitchScope(PianoRollComponent::PitchScope::currentTrack);
        roll.setTool(PianoRollComponent::Tool::note);roll.setSelectedNoteIds({dragNoteId});
        setView(dragOrigin,dragNominal);check(gesture+"_initial_paint",paint());
        const auto leftX=roll.diagnosticEdgeX(dragOrigin),rightX=roll.diagnosticEdgeX(dragOrigin+dragDuration);
        const auto rowY=roll.diagnosticYForMidi(dragNominal);
        const juce::Point<float> down=edge?juce::Point<float>(leftEdge?leftX+2.f:rightX-2.f,rowY)
            :juce::Point<float>((leftX+rightX)*.5f,rowY);
        const auto revision=model.revisionNumber();
        const auto beforeSHA=ProjectModel::canonicalStateFingerprint(model.snapshot());
        roll.mouseDown(mouse(down,down));
        roll.diagnosticDragProbe=std::pair{dragNoteId,dragProbe};
        juce::Array<juce::var> dragSamples;std::vector<double> dragFrames;std::vector<double> previewPhase;
        juce::Point<float> last=down;
        for(int i=1;i<=12;++i)
        {
            // Past the 6 px drag threshold on the very first step: a shorter
            // step is deliberately ignored and would paint no preview frame.
            const auto travel=edge?(leftEdge?-1.5f*i-9.f:2.f*i+9.f):3.f*i+6.f;
            last=down.translated(travel,0.f);
            const auto dragStart=now();roll.mouseDrag(mouse(last,down));const auto dragMs=now()-dragStart;
            const auto paintStart=now();const bool painted=paint();const auto paintMs=now()-paintStart;
            const auto& diagnostic=roll.diagnosticPaint();
            juce::DynamicObject::Ptr sample(new juce::DynamicObject());
            sample->setProperty("dragMs",dragMs);sample->setProperty("paintWaitMs",paintMs);
            sample->setProperty("paintCpuMs",diagnostic.cpuMs);
            sample->setProperty("previewActive",diagnostic.dragPreview);
            sample->setProperty("previewMs",diagnostic.dragPreviewMs);
            sample->setProperty("baselineMs",diagnostic.dragBaselineMs);
            sample->setProperty("copyMs",diagnostic.dragCopyMs);
            sample->setProperty("planMs",diagnostic.dragPlanMs);
            sample->setProperty("seamMs",diagnostic.dragSeamMs);
            sample->setProperty("expandMs",diagnostic.dragExpandMs);
            sample->setProperty("replacedClips",juce::int64(diagnostic.dragReplacedClips));
            sample->setProperty("copiedTracks",juce::int64(diagnostic.dragCopiedTracks));
            sample->setProperty("baselineCopies",juce::int64(diagnostic.dragBaselineCopies));
            sample->setProperty("baselineReuses",juce::int64(diagnostic.dragBaselineReuses));
            dragSamples.add(juce::var(sample));
            previewPhase.push_back(diagnostic.dragPreviewMs);
            dragFrames.push_back(dragMs+paintMs);
            check(gesture+"_preview_revision_and_paint_"+juce::String(i),painted&&model.revisionNumber()==revision);
        }
        // The roll restores its baseline when paint returns. Read the actual
        // temporary projection recorded inside paint, not the restored note.
       #if JUCE_WINDOWS
        const auto deadline=now()+10000.;
        while(roll.diagnosticTimingPending()&&now()<deadline){MSG msg{};if(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)){TranslateMessage(&msg);DispatchMessageW(&msg);}else MsgWaitForMultipleObjectsEx(0,nullptr,5,QS_ALLINPUT,MWMO_INPUTAVAILABLE);}
       #endif
        check(gesture+"_latest_request_resolved",!roll.diagnosticTimingPending()&&paint()&&roll.diagnosticPaint().dragPreview);
        const auto drawnDuringDrag=roll.diagnosticPaint().dragYellow;
        const auto pitchDuringDrag=roll.diagnosticPaint().dragPitch;
        const auto clocks=roll.diagnosticPaint().dragNoteClocks;
        roll.diagnosticDragProbe.reset();
        const auto commitStart=now();roll.mouseUp(mouse(last,down));const auto commitMs=now()-commitStart;
        refresh();
        const auto drawnAfterCommit=roll.diagnosticNativeYellowBounds(dragNoteId);
        const auto pitchAfterCommit=roll.diagnosticPitchLineAt(dragNoteId,dragProbe);
        const auto nearP=[&](const juce::Rectangle<float>& a,const juce::Rectangle<float>& b)
        {return std::abs(a.getX()-b.getX())<.51f&&std::abs(a.getRight()-b.getRight())<.51f;};
        log+=gesture+"_preview_vs_commit: drawn=["+juce::String(drawnDuringDrag.getX(),2)+".."+juce::String(drawnDuringDrag.getRight(),2)
            +"] committed=["+juce::String(drawnAfterCommit.getX(),2)+".."+juce::String(drawnAfterCommit.getRight(),2)+"] pitch="
            +juce::String(pitchDuringDrag?*pitchDuringDrag:-1.f,4)+"/"+juce::String(pitchAfterCommit?*pitchAfterCommit:-1.f,4)+"\n";
        bool sameClock=false;
        const auto committed=model.snapshot();
        for(const auto& [id,clock]:clocks)if(id==dragNoteId)
            for(const auto& lane:committed.tracks)for(const auto& c:lane.clips)for(const auto& n:c.notes)if(n.id==dragNoteId)
                sameClock=std::abs(c.startSeconds+n.startSeconds-clock[0])<1.e-9&&std::abs(n.durationSeconds-clock[1])<1.e-9;
        check(gesture+"_preview_clock_equals_committed_clock",sameClock&&nearP(drawnDuringDrag,drawnAfterCommit));
        check(gesture+"_preview_pitch_equals_committed_pitch",pitchDuringDrag&&pitchAfterCommit
            &&std::abs(*pitchDuringDrag-*pitchAfterCommit)<.001f);
        check(gesture+"_one_gesture_one_transaction",model.revisionNumber()==revision+1);
        model.undo();refresh();
        check(gesture+"_single_undo_restores_exact_project",ProjectModel::canonicalStateFingerprint(model.snapshot())==beforeSHA);
        std::sort(dragFrames.begin(),dragFrames.end());
        const auto dragP95=dragFrames[std::min(dragFrames.size()-1,std::size_t(std::ceil(dragFrames.size()*.95)-1))];
        const auto dragP50=dragFrames[std::size_t(std::ceil(dragFrames.size()*.5)-1)];
        std::sort(previewPhase.begin(),previewPhase.end());
        const auto phaseP50=previewPhase[std::size_t(std::ceil(previewPhase.size()*.5)-1)];
        const auto phaseP95=previewPhase[std::min(previewPhase.size()-1,std::size_t(std::ceil(previewPhase.size()*.95)-1))];
        if(enforceBudget)check(gesture+"_drag_frame_p95_under_100ms",dragP95<100.);
        juce::DynamicObject::Ptr row(new juce::DynamicObject());
        row->setProperty("kind",gesture);row->setProperty("frames",juce::var(dragSamples));
        row->setProperty("noteStartSeconds",dragOrigin);row->setProperty("noteDurationSeconds",dragDuration);
        row->setProperty("frameP50Ms",dragP50);row->setProperty("frameP95Ms",dragP95);row->setProperty("frameMaxMs",dragFrames.back());
        row->setProperty("previewP50Ms",phaseP50);row->setProperty("previewP95Ms",phaseP95);
        row->setProperty("mouseUpCommitMs",commitMs);
        row->setProperty("drawnDuringDragX",drawnDuringDrag.getX());row->setProperty("drawnAfterCommitX",drawnAfterCommit.getX());
        scenarios.add(juce::var(row));
        std::cout<<gesture<<" p50="<<dragP50<<" p95="<<dragP95<<" max="<<dragFrames.back()
            <<" previewP50="<<phaseP50<<" previewP95="<<phaseP95<<std::endl;
    }
    check("input_file_bytes_unchanged",juce::SHA256(input).toHexString()==inputSHA);    juce::DynamicObject::Ptr report(new juce::DynamicObject());report->setProperty("passed",ok);report->setProperty("input",input.getFullPathName());report->setProperty("tracks",int(base.tracks.size()));report->setProperty("notes",int(notes));report->setProperty("pitchPoints",juce::int64(points));report->setProperty("scope",nativePeer?"OS-window repaint request to completed peer paint dispatch; CPU handler timing; excludes Main audio sync and physical mouse":"offscreen SoftwareImageType correctness/CPU oracle, not GPU timing");report->setProperty("renderingEngine",engineName());report->setProperty("windowOutputAdapter",outputAdapter);report->setProperty("scenarios",juce::var(scenarios));
    const bool saved=output.getChildFile("pitch-edit-profile.json").replaceWithText(juce::JSON::toString(juce::var(report),false))&&output.getChildFile("verification.txt").replaceWithText(log);
    return ok&&saved;
}
}
