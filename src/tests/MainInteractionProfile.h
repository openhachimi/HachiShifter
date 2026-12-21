#pragma once
#include <juce_core/juce_core.h>
#include <iostream>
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
// End-to-end message-thread cost of the actual GUI paths a user hits: opening a
// real project, selecting notes one after another, one undoable edit and its
// undo. Only wall-clock on the message thread is recorded; no NN, export or
// audio device is requested and the project file is never written.
// Out-of-line (not inline): this header is included by exactly one translation
// unit, MainComponent.cpp, and Main.cpp only needs the declared member.
bool MainComponent::diagnosticInteractionProfile(const juce::File& projectFile,const juce::File& output)
{
    if(output.createDirectory().failed())return false;
    juce::String log;const auto note=[&](const juce::String& line){log+=line+"\n";std::cout<<line<<std::endl;};
#if !JUCE_WINDOWS
    note("windows_message_pump_required=0");return false;
#else
    stopTimer();audio.stop();audio.devices().closeAudioDevice();pianoRoll.setReadsVoicebankInBackground(false);setSize(1400,900);
    pianoRoll.setPaintDiagnosticEnabled(true);
    if(juce::SystemStats::getEnvironmentVariable("HACHI_PROFILE_ACTUAL_WAVE",{})=="1")
    {viewOptions.nativeRenderedWaveform=true;applyViewOptions();}
    const auto now=[]{return juce::Time::getMillisecondCounterHiRes();};
    // Drain everything the GUI would process before the user could act again.
    struct DrainStats { double maxWindowMs=0., maxModelMs=0.; unsigned messages=0; bool idle=false; juce::String slow; };
    const auto drain=[&](DrainStats* stats=nullptr)
    {
        for(int round=0;round<64;++round)
        {
            MSG m{};bool any=false;
            for(int i=0;i<256&&PeekMessageW(&m,nullptr,0,0,PM_REMOVE);++i)
            {
                any=true;
                if(m.message==WM_QUIT){PostQuitMessage(int(m.wParam));return;}
                const auto begin=stats?now():0.;
                const auto paintCount=pianoRoll.diagnosticPaint().count;
                const auto thumbnailStart=pianoRoll.diagnosticThumbnailCallbackMs;
                TranslateMessage(&m);DispatchMessageW(&m);
                if(stats)
                {
                    const auto elapsed=now()-begin;
                    ++stats->messages;stats->maxWindowMs=std::max(stats->maxWindowMs,elapsed);
                    if(elapsed>=50.)
                    {
                        const auto& paint=pianoRoll.diagnosticPaint();
                        stats->slow += "msg="+juce::String(int(m.message))+" elapsed_ms="+juce::String(elapsed,2)
                            +" roll_paints="+juce::String(juce::int64(paint.count-paintCount))
                            +" thumbnail_callback_ms="+juce::String(pianoRoll.diagnosticThumbnailCallbackMs-thumbnailStart,2);
                        if(paint.count!=paintCount)
                            stats->slow += " roll_cpu_ms="+juce::String(paint.cpuMs,2)
                                +" shared_ms="+juce::String(paint.sharedResolveMs,2)
                                +" sample_ms="+juce::String(paint.midiSamplingMs,2)
                                +" clip="+paint.clip.toString();
                        stats->slow += "\n";
                    }
                }
            }
            const auto begin=stats?now():0.;
            project.dispatchPendingMessages();
            if(stats)stats->maxModelMs=std::max(stats->maxModelMs,now()-begin);
            if(!any&&!PeekMessageW(&m,nullptr,0,0,PM_NOREMOVE)){if(stats)stats->idle=true;break;}
        }
    };
    juce::var report(new juce::DynamicObject());auto* fields=report.getDynamicObject();
    fields->setProperty("project",projectFile.getFullPathName());
    const auto openStart=now();
    bool loaded=false;double loadReturned=0.;
    if(juce::SystemStats::getEnvironmentVariable("HACHI_PROFILE_ASYNC_OPEN",{})=="1")
    {
        const auto before=project.documentIdentity();
        loadProjectFileAsync(projectFile);
        loadReturned=now()-openStart;
        double longestDispatch=0.;int dispatched=0;
        const auto deadline=now()+120000.;
        bool quit=false;
        while(!quit&&now()<deadline)
        {
            MSG message{};
            if(PeekMessageW(&message,nullptr,0,0,PM_REMOVE))
            {
                if(message.message==WM_QUIT){PostQuitMessage(int(message.wParam));quit=true;break;}
                const auto begin=now();TranslateMessage(&message);DispatchMessageW(&message);
                longestDispatch=std::max(longestDispatch,now()-begin);++dispatched;
                continue;
            }
            // The open callback and its queued notifications have reached an
            // idle point; no synthetic refresh or synchronous load is needed.
            if(project.documentIdentity()!=before&&currentProjectFile==projectFile){loaded=true;break;}
            MsgWaitForMultipleObjectsEx(0,nullptr,5,QS_ALLINPUT,MWMO_INPUTAVAILABLE);
        }
        fields->setProperty("async_open",true);
        fields->setProperty("open_longest_message_ms",longestDispatch);
        fields->setProperty("open_messages_dispatched",dispatched);
        note("async_open_messages="+juce::String(dispatched)+" longest_message_ms="+juce::String(longestDispatch,1));
    }
    else
    {
        loaded=loadProjectFile(projectFile,false,false);loadReturned=now()-openStart;drain();
    }
    const auto openTotal=now()-openStart;
    fields->setProperty("loaded",loaded);fields->setProperty("open_load_returned_ms",loadReturned);fields->setProperty("open_total_ms",openTotal);
    note("open_load_returned_ms="+juce::String(loadReturned,1)+" open_total_ms="+juce::String(openTotal,1));
    if(!loaded){output.getChildFile("interaction-profile.txt").replaceWithText(log);return false;}
    if(juce::SystemStats::getEnvironmentVariable("HACHI_PROFILE_ACTUAL_WAVE",{})=="1")
    {
        // Switch snapshots while the message pump is deliberately held. A
        // completion already posted before invalidation must also be dropped.
        WaveformIdentityQueue queue;
        TrackData lane;lane.id="wave-epoch";
        for(int i=0;i<12;++i){auto& c=lane.clips.emplace_back();c.id="clip-"+juce::String(i);c.startSeconds=i;c.durationSeconds=.8;
            auto& n=c.notes.emplace_back();n.id="note-"+juce::String(i);n.durationSeconds=.8;n.midiNote=60;n.pitchControlPoints={{0,60},{.8,62}};}
        auto old=AudioEngine::nativeClipWaveformHash(lane.clips.front(),lane,nullptr);
        int stale=0,latest=0;bool exact=false;
        for(int i=0;i<8;++i){queue.calculate(lane,{},false,[&](auto){++stale;});queue.invalidate();}
        lane.clips.front().notes.front().pitchControlPoints.back().targetMidi=67;
        const auto current=AudioEngine::nativeClipWaveformHash(lane.clips.front(),lane,nullptr);
        queue.calculate(lane,{},false,[&](auto items){++latest;exact=items.size()==12&&items.front().hash==current&&current!=old;});
        const auto deadline=now()+5000.;while(latest==0&&now()<deadline){drain();MsgWaitForMultipleObjectsEx(0,nullptr,3,QS_ALLINPUT,MWMO_INPUTAVAILABLE);}
        drain();note("waveform_epoch stale="+juce::String(stale)+" latest="+juce::String(latest)+" exact="+juce::String(int(exact)));
        if(stale!=0||latest!=1||!exact)return false;
    }
    if(juce::SystemStats::getEnvironmentVariable("HACHI_PROFILE_MATERIAL_PICKER",{})=="1")
    {
        // Cold real-application regression: use the copied user preferences and
        // registered roots, NOT materialCatalogRootsForTest or a pre-indexed bank.
        // The input project is loaded read-only; no source/editor writer is used.
        // MainComponent is already hosted by the application window when this
        // profile runs. Do NOT reparent it into a second DocumentWindow: that
        // hides the existing host, triggers componentVisibilityChanged on the
        // CallOutBox and falsely cancels the picker at phase=indexing. Use a
        // visible peerless host only for the CallOutBox geometry.
        juce::Component pickerHost;pickerHost.setSize(1400,900);pickerHost.setVisible(true);materialPopupParentForTest=&pickerHost;
        audio.devices().closeAudioDevice();startTimerHz(30);
        const auto snapshot=project.snapshot();juce::String target,ownerTrack,ownerClip;
        const auto preferred=juce::SystemStats::getEnvironmentVariable("HACHI_PICKER_QUERY","ba");
        for(int pass=0;pass<2&&target.isEmpty();++pass)
            for(const auto& t:snapshot.tracks)if(trackShowsAllNativeRegions(t)&&t.pitchAlgorithm!=PitchAlgorithm::utau)
                for(const auto& c:t.clips)for(const auto& n:c.notes)
                    if(target.isEmpty()&&n.pronunciationKind==PronunciationKind::normal&&!n.nativeUnpitched
                        &&(pass!=0||n.label==preferred))
                    {target=n.id;ownerTrack=t.id;ownerClip=c.id;}
        bool success=target.isNotEmpty();
        if(success)
        {
            selectedTrackId=ownerTrack;selectedNoteId=target;pianoRoll.setFocusedTrack(ownerTrack);pianoRoll.setFocusedClip(ownerClip);
            pianoRoll.setSelectedNoteIds({target});drain();
            for(int pass=0;pass<3&&success;++pass)
            {
                const auto begin=now();showMaterialPronunciationInput(MaterialInputAction::replace,target);
                note("picker_open_ms="+juce::String(now()-begin,3)+" pass="+juce::String(pass));
                double lastLog=0;
                while(materialInputSession&&!diagnosticMaterialPickerReady()&&now()-begin<65000.)
                {
                    MSG message{};for(int i=0;i<64&&PeekMessageW(&message,nullptr,0,0,PM_REMOVE);++i)
                    {if(message.message==WM_QUIT){success=false;break;}TranslateMessage(&message);DispatchMessageW(&message);}
                    project.dispatchPendingMessages();
                    if(now()-lastLog>1000.)
                    {lastLog=now();note(diagnosticMaterialCycleSnapshot()+" evidence="+juce::JSON::toString(diagnosticMaterialPickerQueryEvidence(),true));output.getChildFile("material-loading.txt").replaceWithText(log);}
                    if(!success||!materialInputSession||!materialInputSession->lookupError.isEmpty())break;
                    juce::Thread::sleep(2);
                }
                auto* picker=diagnosticMaterialPicker();
                const auto count=picker?picker->diagnosticTotalCandidateCount():0;
                success=success&&diagnosticMaterialPickerReady()&&count>0;
                note("picker_ready="+juce::String(success?1:0)+" candidates="+juce::String(juce::int64(count))+" elapsed_ms="+juce::String(now()-begin,3));
                if(success&&picker&&pass==0&&juce::SystemStats::getEnvironmentVariable("HACHI_VERIFY_PICKER_F0",{})=="1")
                {
                    const auto first=picker->diagnosticCandidate(0);const auto pitchStart=now();
                    picker->createComponentSnapshot(picker->getLocalBounds(),true,1.f,juce::SoftwareImageType{});
                    while(first&&!picker->diagnosticSourcePitch(*first)&&now()-pitchStart<30000.)
                    {
                        MSG m{};for(int i=0;i<64&&PeekMessageW(&m,nullptr,0,0,PM_REMOVE);++i){TranslateMessage(&m);DispatchMessageW(&m);}
                        juce::Thread::sleep(2);
                    }
                    const auto f0=first?picker->diagnosticSourcePitch(*first):nullptr;float low=128,high=-1;int frames=0;
                    if(first&&f0)for(const auto& p:*f0)if(p.voiced&&p.sourceSeconds>=first->startSeconds&&p.sourceSeconds<=first->endSeconds){low=std::min(low,p.midi);high=std::max(high,p.midi);++frames;}
                    const bool realCurve=frames>2&&high-low>.01f;success&=realCurve;
                    note("registered_visible_F0="+juce::String(realCurve?1:0)+" frames="+juce::String(frames)+" range_semitones="+juce::String(high-low,6)+" load_ms="+juce::String(now()-pitchStart,2));
                    // Let every actually painted row receive its asynchronous
                    // contour, with no selection/hover/click to force repaint.
                    const auto allStarted=now();bool all=false;
                    while(!all&&now()-allStarted<15000.)
                    {
                        all=true;for(int row=0;row<std::min(6,picker->diagnosticCandidateCount());++row)
                            if(const auto c=picker->diagnosticCandidate(row);c&&!picker->diagnosticSourcePitch(*c))all=false;
                        if(!all){MSG m{};for(int i=0;i<64&&PeekMessageW(&m,nullptr,0,0,PM_REMOVE);++i){TranslateMessage(&m);DispatchMessageW(&m);}juce::Thread::sleep(2);}
                    }
                    note("six_visible_rows_loaded_without_click="+juce::String(all?1:0));success&=all;
                    const auto image=picker->createComponentSnapshot(picker->getLocalBounds(),true,1.f,juce::SoftwareImageType{});
                    auto stream=output.getChildFile("real-picker-measured-f0.png").createOutputStream();juce::PNGImageFormat png;if(stream)png.writeImageToStream(image,*stream);
                }
                note(diagnosticMaterialCycleSnapshot());dismissMaterialPronunciationInput();
            }
        }
        stopTimer();materialPopupParentForTest=nullptr;
        output.getChildFile("material-loading.txt").replaceWithText(log);return success;
    }
    const auto data=project.snapshot();std::vector<juce::String> ids;juce::String trackId;
    for(const auto& track:data.tracks){if(!track.compose||track.accompaniment)continue;for(const auto& clip:track.clips)for(const auto& n:clip.notes)if(n.pronunciationKind==PronunciationKind::normal&&!n.nativeUnpitched)ids.push_back(n.id);if(!ids.empty()){trackId=track.id;break;}}
    fields->setProperty("notes",int(ids.size()));fields->setProperty("tracks",int(data.tracks.size()));
    selectedTrackId=trackId;pianoRoll.setFocusedTrack(trackId);drain();
    // Separate background work arriving after the first idle point from work
    // actually triggered by selection. The default profile remains immediate.
    const int preselectMs = juce::jlimit(0, 12000,
        juce::SystemStats::getEnvironmentVariable("HACHI_PROFILE_PRESELECT_MS", {}).getIntValue());
    if (preselectMs > 0)
    {
        const auto start = now();
        DrainStats work;
        while (now() - start < preselectMs)
        {
            drain(&work);
            MsgWaitForMultipleObjectsEx(0,nullptr,10,QS_ALLINPUT,MWMO_INPUTAVAILABLE);
        }
        note("preselection_pump_ms="+juce::String(now()-start,2)
            +" max_window_ms="+juce::String(work.maxWindowMs,2)
            +" messages="+juce::String(int(work.messages)));
        if(work.slow.isNotEmpty()) note(work.slow.trimEnd());
    }
    bool verified = !ids.empty();
    juce::Array<juce::var> selects;const std::size_t samples=std::min<std::size_t>(12,ids.size());double selectTotal=0,selectMax=0;
    for(std::size_t i=0;i<samples;++i)
    {
        const auto& id=ids[samples?i*ids.size()/samples:0];const auto start=now();
        pianoRoll.setSelectedNoteIds({id});
        const auto direct=now()-start;
        DrainStats work;drain(&work);
        const auto ms=now()-start;selects.add(ms);selectTotal+=ms;selectMax=std::max(selectMax,ms);
        note("selection_"+juce::String(int(i))+" sync_ms="+juce::String(direct,2)
            +" drain_ms="+juce::String(ms-direct,2)+" max_window_ms="+juce::String(work.maxWindowMs,2)
            +" max_model_ms="+juce::String(work.maxModelMs,2)+" messages="+juce::String(int(work.messages))
            +" idle="+juce::String(work.idle?1:0));
        if(work.slow.isNotEmpty()) note(work.slow.trimEnd());
        verified &= work.idle;
        verified &= selectedNoteId == id && pianoRoll.selectedNoteIds() == std::vector<juce::String>{id};
    }
    fields->setProperty("select_ms",selects);fields->setProperty("select_mean_ms",samples?selectTotal/double(samples):0.);fields->setProperty("select_max_ms",selectMax);
    note("select_mean_ms="+juce::String(samples?selectTotal/double(samples):0.,1)+" select_max_ms="+juce::String(selectMax,1));
    // Re-selecting the same note: nothing in the project changed.
    double reselect=0;
    if(!ids.empty())
    {
        const auto same = pianoRoll.selectedNoteIds();
        const auto start=now();pianoRoll.setSelectedNoteIds(same);drain();reselect=now()-start;
        verified &= pianoRoll.selectedNoteIds() == same;
    }
    fields->setProperty("reselect_same_ms",reselect);note("reselect_same_ms="+juce::String(reselect,1));
    // One ordinary undoable edit through the Model and its undo, as a drag would.
    double editMs=0,undoMs=0;juce::String error;
    if(!ids.empty())
    {
        const auto& id=ids[ids.size()/2];const auto before=project.contentFingerprint();
        const auto revision=project.revisionNumber();
        const auto logMutation=[&](juce::String name,double mutationMs,const DrainStats& work)
        {
            fields->setProperty(name+"_mutation_ms",mutationMs);
            fields->setProperty(name+"_max_window_ms",work.maxWindowMs);
            fields->setProperty(name+"_max_model_ms",work.maxModelMs);
            note(name+" mutation_ms="+juce::String(mutationMs,2)
                +" max_window_ms="+juce::String(work.maxWindowMs,2)
                +" max_model_ms="+juce::String(work.maxModelMs,2)
                +" messages="+juce::String(int(work.messages))+" idle="+juce::String(work.idle?1:0));
            if(work.slow.isNotEmpty()) note(work.slow.trimEnd());
            verified &= work.idle;
        };
        const auto start=now();project.setNoteGain(id,.5f);const auto editMutation=now()-start;
        DrainStats editWork;drain(&editWork);editMs=now()-start;
        const bool committed=project.revisionNumber()==revision+1;
        const auto undoStart=now();const bool undone=committed&&project.undo();const auto undoMutation=now()-undoStart;
        DrainStats undoWork;drain(&undoWork);undoMs=now()-undoStart;
        logMutation("edit",editMutation,editWork);
        logMutation("undo",undoMutation,undoWork);
        const bool restored=undone&&project.contentFingerprint()==before;
        fields->setProperty("edit_restored",restored);verified &= restored;
    }
    fields->setProperty("edit_ms",editMs);fields->setProperty("undo_ms",undoMs);note("edit_ms="+juce::String(editMs,1)+" undo_ms="+juce::String(undoMs,1));
    fields->setProperty("project_revision",juce::String(std::to_string(project.revisionNumber())));
    if (juce::SystemStats::getEnvironmentVariable("HACHI_PROFILE_WAIT_TIMELINE_WAVEFORMS", {}) == "1")
    {
        const auto start=now();
        const auto pending=timeline.diagnosticPendingWaveforms();
        while(timeline.diagnosticPendingWaveforms()>0 && now()-start<15000.)
        {
            drain();
            MsgWaitForMultipleObjectsEx(0,nullptr,10,QS_ALLINPUT,MWMO_INPUTAVAILABLE);
        }
        const auto remaining=timeline.diagnosticPendingWaveforms();
        const auto started=timeline.diagnosticStartedWaveforms();
        note("timeline_sources pending_at_start="+juce::String(juce::int64(pending))
            +" remaining="+juce::String(juce::int64(remaining))+" initialized="+juce::String(juce::int64(started)));
        verified &= remaining==0 && started>0;
    }
    if(!ids.empty()&&juce::SystemStats::getEnvironmentVariable("HACHI_PROFILE_SAVE_COPY",{})=="1")
    {
        const auto copy=output.getChildFile("profile-"+juce::Uuid().toString()+".hjpx");
        const auto before=project.contentFingerprint();const auto revision=project.revisionNumber();
        auto completion=std::make_shared<int>(-1);
        const auto start=now();saveProjectAsync(copy,[completion](bool ok){*completion=int(ok);});
        const auto dispatch=now()-start;
        project.setNoteGain(ids[ids.size()/2],.42f);drain();
        DrainStats wait;
        while(*completion<0&&now()-start<90000.){drain(&wait);MsgWaitForMultipleObjectsEx(0,nullptr,5,QS_ALLINPUT,MWMO_INPUTAVAILABLE);}
        const auto elapsed=now()-start;
        ProjectModel saved;juce::String issue;
        const bool safe=*completion==0&&savedProjectRevision==revision&&project.revisionNumber()!=revision
            &&currentProjectFile==copy&&saved.load(copy,issue)&&saved.contentFingerprint()==before;
        note("async_save_dispatch_ms="+juce::String(dispatch,2)+" total_ms="+juce::String(elapsed,2)+" max_message_ms="+juce::String(wait.maxWindowMs,2)+" dirty_and_copy_verified="+juce::String(int(safe))+" "+issue);
        verified&=safe;
    }
    fields->setProperty("interaction_verified",verified);
    const auto jsonSaved=output.getChildFile("interaction-profile.json").replaceWithText(juce::JSON::toString(report)+"\n");
    const auto textSaved=output.getChildFile("interaction-profile.txt").replaceWithText(log);
    audio.stop();return verified && jsonSaved && textSaved;
#endif
}
}
