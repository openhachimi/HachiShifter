#pragma once
#include "../PianoRollComponent.h"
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
// Task card 2 of the performance audit: a native note move/resize repaint used
// to rebuild the whole project every frame (a model snapshot copy, then a whole
// clip->parts expansion). This profile drives the real gesture on a real
// project, reports the per-frame cost and the phases the paint diagnostic
// records, and checks the contract the preview exists for: what the drag draws
// is what mouse-up commits, on the same clock and the same pitch line.
//
// --native-peer measures dispatched OS-window paints; without it the run is an
// offscreen software oracle and its timings are not a GPU claim.
inline bool runNativeNoteDragPerformance(const juce::File& input,const juce::File& output,bool nativePeer=false,
    bool plainPaint=false,int frameCount=0)
{
    if(output.createDirectory().failed())return false;
    juce::String error,log;bool ok=true;
    const auto check=[&](const juce::String& name,bool pass){ok&=pass;log+=name+"="+(pass?"PASS":"FAIL")+"\n";std::cout<<name<<"="<<pass<<std::endl;};
    const auto now=[]{return juce::Time::getMillisecondCounterHiRes();};
    const auto inputSHA=juce::SHA256(input).toHexString();
    ProjectModel model;check("real_input_loaded",model.load(input,error));if(!ok)return false;
    const auto base=model.snapshot();std::size_t notes=0,groups=0;
    for(const auto& t:base.tracks)for(const auto& c:t.clips)notes+=c.notes.size();
    groups=base.nativeVirtualGroups.size();
    for(const auto& lane:base.tracks)
    {
        std::cout<<"track "<<lane.id<<" compose="<<lane.compose<<" accom="<<lane.accompaniment
            <<" nativeRegions="<<trackShowsAllNativeRegions(lane)<<" clips="<<lane.clips.size()<<std::endl;
        for(const auto& clip:lane.clips)
            std::cout<<"  clip "<<clip.id<<" parts="<<clip.parts.size()<<" linked="<<clip.nativeAudioLinked
                <<" notes="<<clip.notes.size()<<(clip.notes.empty()?juce::String():
                    " first="+clip.notes.front().id+" label="+clip.notes.front().label
                    +" dur="+juce::String(clip.notes.front().durationSeconds,3)
                    +" kind="+juce::String(int(clip.notes.front().pronunciationKind)))<<std::endl;
    }
    // Pick a plain native note that is not part of a virtual group or a logical
    // transition, so the gesture exercises the ordinary free-move path rather
    // than a refused coupled preview.
    juce::StringArray insideGroups,insideTransitions;
    for(const auto& group:base.nativeVirtualGroups)for(const auto& id:group.orderedNoteIds)insideGroups.add(id);
    for(const auto& annotation:base.logicalTransitions){insideTransitions.add(annotation.evidence.frontNoteId);insideTransitions.add(annotation.evidence.backNoteId);}
    juce::String trackId,parentId,noteId;double origin=0,duration=0;float nominal=60;
    int candidates=0;
    for(const auto& lane:base.tracks)
    {
        if(!trackShowsAllNativeRegions(lane)||lane.accompaniment||!lane.compose)continue;
        for(const auto& clip:lane.clips)for(const auto& note:clip.notes)
            if(note.pronunciationKind==PronunciationKind::normal&&note.durationSeconds>.30
                &&!insideGroups.contains(note.id)&&!insideTransitions.contains(note.id))
            {
                ++candidates;
                if(noteId.isEmpty())
                {trackId=lane.id;parentId=clip.id;noteId=note.id;
                 origin=clip.startSeconds+note.startSeconds;duration=note.durationSeconds;nominal=note.midiNote;}
            }
    }
    std::cout<<"drag_candidates="<<candidates<<" chosen="<<noteId<<" clip="<<parentId
        <<" start="<<origin<<" duration="<<duration<<" midi="<<nominal<<std::endl;
    check("plain_native_note_found",noteId.isNotEmpty());if(!ok)return false;
    struct ProfileWindow final : juce::DocumentWindow
    {
        ProfileWindow():DocumentWindow("HachiShifter note-drag performance",juce::Colour(0xff252525),DocumentWindow::closeButton){}
        void closeButtonPressed() override {setVisible(false);}
    };
    I18n strings;PianoRollComponent roll(model,strings);
    roll.setReadsVoicebankInBackground(false);roll.setPaintDiagnosticEnabled(true);
    roll.onEditRejected=[&](const juce::String& reason){log+="gesture_rejected="+reason+"\n";};
    juce::Viewport viewport;viewport.setBounds(0,0,1280,720);viewport.setViewedComponent(&roll,false);
    roll.setPixelsPerSecond(220);roll.setRowHeight(24);
    roll.setFocusedTrack(trackId);roll.setFocusedClip(parentId);
    roll.setShowPitchLine(true);roll.setShowWaveforms(false);roll.setShowNativeWaveforms(!plainPaint);
    // Drawing the measured waveform per frame costs a per-clip identity hash;
    // --plain-paint turns that off so the note-drag preview block (the audit's
    // task card 2) can be measured without that unrelated cost dominating.
    roll.setShowNativeRenderedWaveforms(!plainPaint);
    std::unique_ptr<ProfileWindow> window;
    if(nativePeer)
    {
        window=std::make_unique<ProfileWindow>();window->setUsingNativeTitleBar(true);
        window->setContentNonOwned(&viewport,false);window->centreWithSize(1280,760);
        if(auto* peer=window->getPeer())
        {
            const auto engines=peer->getAvailableRenderingEngines();int requested=-1;
           #if JUCE_WINDOWS
            requested=engines.indexOf("Direct2D");
           #endif
            if(requested>=0)peer->setCurrentRenderingEngine(requested);
        }
        window->setVisible(true);
        check("real_window_peer_created",roll.getPeer()!=nullptr);
    }
    const auto engineName=[&](){if(auto* peer=roll.getPeer()){const auto engines=peer->getAvailableRenderingEngines();const auto index=peer->getCurrentRenderingEngine();if(index>=0&&index<engines.size())return engines[index];}return juce::String("offscreen SoftwareImageType; no native peer");};
    const auto refresh=[&]{model.dispatchPendingMessages();};
    const auto setView=[&](double time,float midi){viewport.setViewPosition(std::max(0,roll.pixelForSeconds(time)-300),std::max(0,int(roll.diagnosticYForMidi(midi))-300));};
    setView(origin,nominal);
    const auto snapshotImage=[&]{return roll.createComponentSnapshot(viewport.getViewArea(),false,1.f);};
    const auto paint=[&]()->bool
    {
        if(!nativePeer){auto image=snapshotImage();return image.isValid();}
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
        return false;
       #endif
    };
    const auto mouse=[&](juce::Point<float> at,juce::Point<float> down){return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(),at,juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier),0,0,0,0,0,&roll,&roll,juce::Time::getCurrentTime(),down,juce::Time::getCurrentTime(),1,at!=down);};
    juce::Array<juce::var> scenarios;
    for(const auto* kind:{"note-move","note-edge-left","note-edge-right"})
    {
        const juce::String gesture(kind);
        const bool edge=gesture!="note-move";const bool leftEdge=gesture=="note-edge-left";
        model.resetDocument(base);refresh();
        roll.setFocusedTrack(trackId);roll.setFocusedClip(parentId);
        roll.setPitchScope(PianoRollComponent::PitchScope::currentTrack);
        roll.setTool(PianoRollComponent::Tool::note);
        roll.setSelectedNoteIds({noteId});
        setView(origin,nominal);check(gesture+"_initial_paint",paint());
        const auto leftX=roll.diagnosticEdgeX(origin),rightX=roll.diagnosticEdgeX(origin+duration);
        const auto rowY=roll.diagnosticYForMidi(nominal);
        const juce::Point<float> down=edge?juce::Point<float>(leftEdge?leftX+2.f:rightX-2.f,rowY)
            :juce::Point<float>((leftX+rightX)*.5f,rowY);
        const auto revision=model.revisionNumber();
        const auto beforeSHA=ProjectModel::canonicalStateFingerprint(model.snapshot());
        roll.mouseDown(mouse(down,down));
        juce::Array<juce::var> samples;std::vector<double> frames,phases,previewFrames;
        juce::Point<float> last=down;bool previewActive=false;
        for(int i=1;i<=(frameCount>0?frameCount:(plainPaint?6:2));++i)
        {
            // Past the 6 px drag threshold on the first step: a shorter step is
            // deliberately ignored and would paint no preview frame at all.
            const auto travel=edge?(leftEdge?-(1.5f*i+9.f):(2.f*i+9.f)):(3.f*i+6.f);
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
            sample->setProperty("coupledMs",diagnostic.dragCoupledMs);
            sample->setProperty("linesMs",diagnostic.dragLinesMs);
            sample->setProperty("notePlansMs",diagnostic.dragNotePlanMs);
            sample->setProperty("constrainMs",diagnostic.dragConstrainMs);
            sample->setProperty("applyMs",diagnostic.dragApplyMs);
            sample->setProperty("replacedClips",juce::int64(diagnostic.dragReplacedClips));
            sample->setProperty("copiedTracks",juce::int64(diagnostic.dragCopiedTracks));
            sample->setProperty("baselineCopies",juce::int64(diagnostic.dragBaselineCopies));
            sample->setProperty("baselineReuses",juce::int64(diagnostic.dragBaselineReuses));
            samples.add(juce::var(sample));
            phases.push_back(diagnostic.dragPreviewMs);previewFrames.push_back(diagnostic.cpuMs);
            frames.push_back(dragMs+paintMs);
            previewActive=previewActive||diagnostic.dragPreview;
            std::cout<<"  frame "<<gesture<<" "<<i<<" drag="<<dragMs<<" paint="<<paintMs
                <<" paintCpu="<<diagnostic.cpuMs<<" preview="<<diagnostic.dragPreviewMs
                <<" copy="<<diagnostic.dragCopyMs<<" plan="<<diagnostic.dragPlanMs
                <<" seams="<<diagnostic.dragSeamMs<<" expand="<<diagnostic.dragExpandMs
                <<" coupled="<<diagnostic.dragCoupledMs<<" lines="<<diagnostic.dragLinesMs
                <<" notePlans="<<diagnostic.dragNotePlanMs<<" constrain="<<diagnostic.dragConstrainMs
                <<" apply="<<diagnostic.dragApplyMs
                <<" hashes="<<diagnostic.dragClipHashes.size()<<std::endl;
            check(gesture+"_preview_revision_and_paint_"+juce::String(i),painted&&model.revisionNumber()==revision);
        }
        // Allow the latest-only worker to publish the actual last request.
        roll.diagnosticDragProbe=std::pair{noteId,origin+duration*.5};
       #if JUCE_WINDOWS
        const auto deadline=now()+10000.;
        while(roll.diagnosticTimingPending()&&now()<deadline){MSG msg{};if(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)){TranslateMessage(&msg);DispatchMessageW(&msg);}else MsgWaitForMultipleObjectsEx(0,nullptr,5,QS_ALLINPUT,MWMO_INPUTAVAILABLE);}
       #endif
        check(gesture+"_latest_request_resolved",!roll.diagnosticTimingPending()&&paint()&&roll.diagnosticPaint().dragPreview);
        previewActive|=roll.diagnosticPaint().dragPreview;
        const auto previewClocks=roll.diagnosticPaint().dragNoteClocks;
        if(!plainPaint){roll.setDiagnosticVisiblePitchReference(true);
            check(gesture+"_identity_paint",paint()&&previewClocks==roll.diagnosticPaint().dragNoteClocks);
            check(gesture+"_full_clock_pitch_reference",roll.diagnosticPaint().visibleReferenceMatches);
            roll.setDiagnosticVisiblePitchReference(false);}
        const auto previewHashes=roll.diagnosticPaint().dragClipHashes;
        const auto previewPitch=roll.diagnosticPaint().dragPitch;
        roll.diagnosticDragProbe.reset();
        const auto commitStart=now();roll.mouseUp(mouse(last,down));const auto commitMs=now()-commitStart;
        refresh();
        const auto committed=model.snapshot();
       #if JUCE_WINDOWS
        const auto committedPitch=roll.diagnosticPitchLineAt(noteId,origin+duration*.5);
        check(gesture+"_published_pitch_visible_after_release",previewPitch&&committedPitch&&std::abs(*previewPitch-*committedPitch)<.001f);
       #endif
        double committedStart=-1,committedDuration=0;
        std::map<juce::String,std::array<double,2>> committedClocks;
        const TrackData* committedTrack=nullptr;const ClipData* committedClip=nullptr;
        for(const auto& lane:committed.tracks)for(const auto& clip:lane.clips)
        {
            for(const auto& note:clip.notes)committedClocks[note.id]={clip.startSeconds+note.startSeconds,note.durationSeconds};
            if(clip.id==parentId){committedTrack=&lane;committedClip=&clip;}
        }
        for(const auto& entry:committedClocks)
            if(entry.first==noteId){committedStart=entry.second[0];committedDuration=entry.second[1];}
        // The preview clock must be the committed clock, note for note.
        std::size_t compared=0,clockMismatches=0;
        for(const auto& entry:previewClocks)
        {
            const auto found=committedClocks.find(entry.first);
            if(found==committedClocks.end()){++clockMismatches;continue;}
            ++compared;
            if(std::abs(found->second[0]-entry.second[0])>1.e-9||std::abs(found->second[1]-entry.second[1])>1.e-9)++clockMismatches;
        }
        // The waveform identity the drag drew must be the committed clip's.
        std::size_t hashCompared=0,hashMismatches=0,hashResolved=0;
        if(committedTrack&&committedClip)
        {
            const auto committedHash=AudioEngine::nativeClipWaveformHash(*committedClip,*committedTrack,&committed.nativeVirtualGroups);
            for(const auto& entry:previewHashes)
                if(entry.first==parentId){++hashCompared;++hashResolved;if(entry.second!=committedHash)++hashMismatches;}
            if(hashCompared==0){++hashMismatches;}
        }
        else ++hashMismatches;
        log+=gesture+"_preview_vs_commit: notes_compared="+juce::String(int(compared))
            +" clock_mismatches="+juce::String(int(clockMismatches))
            +" hash_checked="+juce::String(int(hashResolved))+" hash_mismatches="+juce::String(int(hashMismatches))
            +" committed_start="+juce::String(committedStart,6)+" duration="+juce::String(committedDuration,6)
            +" revBefore="+juce::String(revision)+" revAfter="+juce::String(model.revisionNumber())+"\n";
        check(gesture+"_preview_was_active",previewActive);
        check(gesture+"_preview_clock_equals_committed_clock",compared>0&&clockMismatches==0);
        // Without waveform drawing the preview resolves no identity at all; the
        // check only means something when the measured waveform is on.
        if(!plainPaint)check(gesture+"_preview_waveform_identity_equals_committed",hashMismatches==0);
        check(gesture+"_one_gesture_one_transaction",model.revisionNumber()==revision+1);
        model.undo();refresh();
        check(gesture+"_single_undo_restores_exact_project",ProjectModel::canonicalStateFingerprint(model.snapshot())==beforeSHA);
        std::sort(frames.begin(),frames.end());
        std::sort(previewFrames.begin(),previewFrames.end());
        std::sort(phases.begin(),phases.end());
        const auto pct=[&](const std::vector<double>& sorted,double q)
        {return sorted[std::min(sorted.size()-1,std::size_t(std::ceil(sorted.size()*q)-1))];};
        const auto p50=pct(frames,.5),p95=pct(frames,.95),pMax=frames.back();
        const auto previewP50=pct(phases,.5),previewP95=pct(phases,.95);
        juce::DynamicObject::Ptr row(new juce::DynamicObject());
        row->setProperty("kind",gesture);row->setProperty("frames",juce::var(samples));
        row->setProperty("frameP50Ms",p50);row->setProperty("frameP95Ms",p95);row->setProperty("frameMaxMs",pMax);
        row->setProperty("paintCpuP50Ms",pct(previewFrames,.5));row->setProperty("paintCpuP95Ms",pct(previewFrames,.95));
        row->setProperty("previewP50Ms",previewP50);row->setProperty("previewP95Ms",previewP95);
        row->setProperty("mouseUpCommitMs",commitMs);
        row->setProperty("noteStartSeconds",origin);row->setProperty("noteDurationSeconds",duration);
        row->setProperty("committedStartSeconds",committedStart);row->setProperty("committedDurationSeconds",committedDuration);
        row->setProperty("previewNotesCompared",juce::int64(compared));row->setProperty("previewClockMismatches",juce::int64(clockMismatches));
        row->setProperty("previewHashesCompared",juce::int64(hashResolved));row->setProperty("previewHashMismatches",juce::int64(hashMismatches));
        scenarios.add(juce::var(row));
        std::cout<<gesture<<" frame_p50="<<p50<<" frame_p95="<<p95<<" frame_max="<<pMax
            <<" preview_p50="<<previewP50<<" preview_p95="<<previewP95<<" commit="<<commitMs<<std::endl;
    }
    check("input_file_bytes_unchanged",juce::SHA256(input).toHexString()==inputSHA);
    juce::DynamicObject::Ptr report(new juce::DynamicObject());
    report->setProperty("passed",ok);report->setProperty("input",input.getFullPathName());
    report->setProperty("tracks",int(base.tracks.size()));report->setProperty("notes",int(notes));
    report->setProperty("virtualGroups",int(groups));
    report->setProperty("renderingEngine",engineName());
    report->setProperty("scope",nativePeer?"OS-window repaint request to completed peer paint dispatch; CPU handler timing":"offscreen SoftwareImageType correctness oracle, not GPU timing");
    report->setProperty("scenarios",juce::var(scenarios));
    const bool saved=output.getChildFile("note-drag-profile.json").replaceWithText(juce::JSON::toString(juce::var(report),false))
        &&output.getChildFile("verification.txt").replaceWithText(log);
    return ok&&saved;
}
}
