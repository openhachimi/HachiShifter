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
    check("input_file_bytes_unchanged",juce::SHA256(input).toHexString()==inputSHA);
    juce::DynamicObject::Ptr report(new juce::DynamicObject());report->setProperty("passed",ok);report->setProperty("input",input.getFullPathName());report->setProperty("tracks",int(base.tracks.size()));report->setProperty("notes",int(notes));report->setProperty("pitchPoints",juce::int64(points));report->setProperty("scope",nativePeer?"OS-window repaint request to completed peer paint dispatch; CPU handler timing; excludes Main audio sync and physical mouse":"offscreen SoftwareImageType correctness/CPU oracle, not GPU timing");report->setProperty("renderingEngine",engineName());report->setProperty("windowOutputAdapter",outputAdapter);report->setProperty("scenarios",juce::var(scenarios));
    const bool saved=output.getChildFile("pitch-edit-profile.json").replaceWithText(juce::JSON::toString(juce::var(report),false))&&output.getChildFile("verification.txt").replaceWithText(log);
    return ok&&saved;
}
}
