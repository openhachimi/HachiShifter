#pragma once
#include <juce_cryptography/juce_cryptography.h>
namespace hachi
{
inline bool MainComponent::diagnosticNativePitchEditingUi(const juce::File& input,const juce::File& output)
{
    if(output.createDirectory().failed())return false;
    bool ok=true;juce::String log,error;
    const auto check=[&](const juce::String& name,bool pass){ok&=pass;log+=name+"="+(pass?"PASS":"FAIL")+"\n";std::cout<<name<<"="<<pass<<std::endl;};
    check("isolated_settings_required",juce::SystemStats::getEnvironmentVariable("HACHI_TEST_SETTINGS_DIR",{}).isNotEmpty());
   #if !JUCE_WINDOWS
    check("native_event_loop_harness_not_implemented_here",false);return false;
   #else
    if(!ok)return false;
    const auto now=[]{return juce::Time::getMillisecondCounterHiRes();};const auto inputHash=juce::SHA256(input).toHexString();
    stopTimer();audio.stop();audio.devices().closeAudioDevice();pianoRoll.setReadsVoicebankInBackground(false);
    check("real_Main_load",loadProjectFile(input,false,false));if(!ok)return false;
    project.dispatchPendingMessages();auto base=project.snapshot();
    // The tested path uses the user's requested native MLD5 backend, not NSF.
    for(auto& track:base.tracks)if(trackShowsAllNativeRegions(track))track.pitchAlgorithm=PitchAlgorithm::mld5;
    project.resetDocument(base);project.dispatchPendingMessages();
    juce::String trackId,parentId,noteId;double origin=0,duration=0;float nominal=60;
    for(const auto& t:base.tracks)if(trackShowsAllNativeRegions(t))for(const auto& c:t.clips)for(const auto& n:c.notes)
        if(noteId.isEmpty()&&n.label=="ba"&&n.durationSeconds>.4&&n.pronunciationKind==PronunciationKind::normal)
        {trackId=t.id;parentId=c.id;noteId=n.id;origin=c.startSeconds+n.startSeconds;duration=n.durationSeconds;nominal=n.midiNote;}
    check("real_editable_ba",noteId.isNotEmpty());if(!ok)return false;
    struct Window final:juce::DocumentWindow
    {Window():DocumentWindow("HachiShifter Main pitch-edit verification",juce::Colour(0xff252525),closeButton){}void closeButtonPressed()override{setVisible(false);}} window;
    window.setUsingNativeTitleBar(true);window.setContentNonOwned(this,false);window.centreWithSize(1400,900);applyRenderingPreference();window.setVisible(true);
    pianoRoll.setPaintDiagnosticEnabled(true);
    const bool realUiTimer=juce::SystemStats::getEnvironmentVariable("HACHI_PITCH_MAIN_UI_TIMER",{})=="1";
    if(realUiTimer)startTimerHz(30);
    const auto pump=[&](){MSG m{};int count=0;while(count++<64&&PeekMessageW(&m,nullptr,0,0,PM_REMOVE)){if(m.message==WM_QUIT)return false;TranslateMessage(&m);DispatchMessageW(&m);}return true;};
    const auto waitPrepared=[&](){const auto deadline=now()+30000.;while(audio.preparationPending()&&now()<deadline){if(!pump())return false;MsgWaitForMultipleObjectsEx(0,nullptr,2,QS_ALLINPUT,MWMO_INPUTAVAILABLE);}return !audio.preparationPending();};
    check("initial_background_audio_prepared",waitPrepared());
    const auto paint=[&](){const auto before=pianoRoll.diagnosticPaint().count;const auto deadline=now()+15000.;pianoRoll.repaint();while(pianoRoll.diagnosticPaint().count==before&&now()<deadline&&window.isVisible()){if(!pump())return false;if(pianoRoll.diagnosticPaint().count==before)MsgWaitForMultipleObjectsEx(0,nullptr,5,QS_ALLINPUT,MWMO_INPUTAVAILABLE);}return pianoRoll.diagnosticPaint().count>before;};
    const auto setView=[&](double time,float midi){pianoViewport.setViewPosition(std::max(0,pianoRoll.pixelForSeconds(time)-300),std::max(0,int(pianoRoll.diagnosticYForMidi(midi))-300));};
    const auto mouse=[&](juce::Point<float> at,juce::Point<float> down){return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(),at,juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier),0,0,0,0,0,&pianoRoll,&pianoRoll,juce::Time::getCurrentTime(),down,juce::Time::getCurrentTime(),1,at!=down);};
    const auto engineHashForNote=[&](const juce::String& id)->std::optional<std::uint64_t>
    {
        const auto current=project.snapshot();
        for(const auto& t:current.tracks)for(const auto& c:t.clips)for(const auto& n:c.notes)if(n.id==id)
            return audio.diagnosticLoadedNativeWaveformHash(c.parts.empty()?c.id:c.id+":"+n.clipPartId);
        return std::nullopt;
    };
    const auto engine=[&](){if(auto* peer=getPeer()){const auto names=peer->getAvailableRenderingEngines();const int i=peer->getCurrentRenderingEngine();if(i>=0&&i<names.size())return names[i];}return juce::String("no-peer");};
    check("real_Main_Direct2D",engine()=="Direct2D");
    juce::Array<juce::var> scenarios;
    for(const auto* kind:{"anchor","graph-anchor","track-line"})
    {
        project.resetDocument(base);project.dispatchPendingMessages();selectedTrackId=trackId;focusClip(parentId);pianoRoll.setSelectedNoteIds({noteId});
        if(juce::String(kind)=="track-line")lineButton.onClick();else pointButton.onClick();
        pianoRoll.setPixelsPerSecond(220);pianoRoll.setRowHeight(24);pianoRoll.setShowPitchLine(true);pianoRoll.setPitchScope(PianoRollComponent::PitchScope::currentTrack);
        // Native DPI/initial Main layout may adjust roll coordinates during the
        // first dispatched paint. Obtain hit coordinates AFTER that real layout.
        setView(origin,nominal);check(juce::String(kind)+"_layout_ready",paint());project.dispatchPendingMessages();
        juce::Point<float> down;double probe=origin+duration*.5;juce::String probeNote=noteId;bool found=false;
        if(juce::String(kind)=="anchor")
        {
            const auto points=pianoRoll.diagnosticOfferedPitchAnchors(noteId);
            for(std::size_t i=1;i+1<points.size();++i)if(points[i].timeSeconds>.05&&points[i].timeSeconds<duration-.05)
            {probe=origin+points[i].timeSeconds;down={pianoRoll.diagnosticEdgeX(probe),pianoRoll.diagnosticYForMidi(points[i].targetMidi)};found=true;break;}
        }
        else if(juce::String(kind)=="graph-anchor")
        {
            for(const auto& c:pianoRoll.diagnosticConnectionPitchCurves())if(!found&&c.active&&c.points.size()>2)
                if(const auto at=pianoRoll.diagnosticConnectionPitchPoint(c.connectionId,int(c.points.size()/2))){down=*at;probe=c.points[c.points.size()/2].timeSeconds;probeNote=c.leftNoteId;found=true;}
        }
        else{down={pianoRoll.diagnosticEdgeX(origin+duration*.25),pianoRoll.diagnosticYForMidi(nominal+1)};found=true;}
        check(juce::String(kind)+"_control",found);if(!found)continue;
        setView(juce::String(kind)=="graph-anchor"?probe:origin,nominal);check(juce::String(kind)+"_warm_paint",paint());project.dispatchPendingMessages();
        if(juce::String(kind)=="anchor")
        {
            auto image=pianoRoll.createComponentSnapshot(pianoViewport.getViewArea(),false,1.f);
            {juce::Graphics g(image);const auto at=down-pianoViewport.getViewArea().getPosition().toFloat();g.setColour(juce::Colours::red);g.drawLine(at.x-8,at.y,at.x+8,at.y,1.f);g.drawLine(at.x,at.y-8,at.x,at.y+8,1.f);}
            if(auto stream=output.getChildFile("anchor-target-software-oracle.png").createOutputStream())juce::PNGImageFormat().writeImageToStream(image,*stream);
        }
        check(juce::String(kind)+"_background_preparation_before_edit",waitPrepared());
        const auto before=ProjectModel::canonicalStateFingerprint(project.snapshot());const auto revision=project.revisionNumber();
        const auto beforeEngine=engineHashForNote(probeNote);const auto sourceLayout=audioInputDigest(project.snapshot());
        check(juce::String(kind)+"_real_engine_has_native_input",beforeEngine&&*beforeEngine!=0);
        const auto press=now();pianoRoll.mouseDown(mouse(down,down));const auto downMs=now()-press;
        std::cout<<kind<<" down="<<down.x<<","<<down.y<<" "<<pianoRoll.diagnosticPitchGestureState()<<std::endl;
        if(juce::String(kind)=="anchor")
        {
            check("anchor_real_handle_grabbed",pianoRoll.diagnosticDraggingAnchor());
            check("pitch_point_does_not_open_source_overlap_panel",pianoRoll.diagnosticOverlapSelectorTarget().isEmpty());
        }
        std::vector<double> frames;juce::Point<float> last=down;
        constexpr int frameSamples=60; // estimate p95, not the maximum of 12 samples
        for(int i=1;i<=frameSamples;++i)
        {
            last=juce::String(kind)=="track-line"?juce::Point<float>{pianoRoll.diagnosticEdgeX(origin+duration*(.25+.5*i/frameSamples)),pianoRoll.diagnosticYForMidi(nominal+1.f+.4f*i/frameSamples)}:down.translated(0,-12.f*i/frameSamples);
            const auto start=now();pianoRoll.mouseDrag(mouse(last,down));const bool painted=paint();frames.push_back(now()-start);
            // Diagnostic stdout flushing is not part of an editor frame.
            check(juce::String(kind)+"_paint_"+juce::String(i),painted);
            check(juce::String(kind)+"_no_preview_transactions_"+juce::String(i),project.revisionNumber()==revision);
        }
        const auto preview=pianoRoll.diagnosticPitchLineAt(probeNote,probe);
        const auto release=now();pianoRoll.mouseUp(mouse(last,down));const auto commitMs=now()-release;
        const auto notification=now();project.dispatchPendingMessages();const auto notificationMs=now()-notification;
        const auto preparationStart=now();check(juce::String(kind)+"_latest_edit_prepared_in_background",waitPrepared());const auto backgroundPrepareMs=now()-preparationStart;
        const auto afterEngine=engineHashForNote(probeNote);const auto committed=pianoRoll.diagnosticPitchLineAt(probeNote,probe);
        check(juce::String(kind)+"_one_transaction",project.revisionNumber()==revision+1);
        check(juce::String(kind)+"_preview_equals_commit",preview&&committed&&std::abs(*preview-*committed)<.001f);
        check(juce::String(kind)+"_actual_AudioEngine_input_changed",beforeEngine&&afterEngine&&*beforeEngine!=*afterEngine);
        if(juce::String(kind)=="anchor")check("own_pitch_edit_keeps_source_layout_digest",sourceLayout==audioInputDigest(project.snapshot()));
        check(juce::String(kind)+"_one_undo",project.undo());project.dispatchPendingMessages();
        check(juce::String(kind)+"_undo_restores_project",ProjectModel::canonicalStateFingerprint(project.snapshot())==before);
        check(juce::String(kind)+"_undo_audio_prepared_in_background",waitPrepared());
        check(juce::String(kind)+"_undo_restores_AudioEngine_input",engineHashForNote(probeNote)==beforeEngine);
        juce::Array<juce::var> frameMeasurements;for(const auto ms:frames)frameMeasurements.add(ms);
        std::sort(frames.begin(),frames.end());const auto p95=frames[std::min(frames.size()-1,std::size_t(std::ceil(frames.size()*.95)-1))];
        check(juce::String(kind)+"_continuous_preview_under_100ms",p95<100.);
        check(juce::String(kind)+"_mouseDown_under_1s",downMs<1000.);
        check(juce::String(kind)+"_commit_and_audio_sync_under_5s",commitMs+notificationMs<5000.);
        juce::DynamicObject::Ptr row(new juce::DynamicObject());row->setProperty("kind",kind);row->setProperty("mouseDownMs",downMs);row->setProperty("frameP95Ms",p95);row->setProperty("frameMaxMs",frames.back());row->setProperty("framesMs",juce::var(frameMeasurements));row->setProperty("commitMs",commitMs);row->setProperty("notificationAndEnqueueMs",notificationMs);row->setProperty("backgroundPrepareWaitMs",backgroundPrepareMs);scenarios.add(juce::var(row));
        std::cout<<"Main "<<kind<<" p95="<<p95<<" down="<<downMs<<" commit="<<commitMs<<" audio_notify="<<notificationMs<<std::endl;
    }
    check("read_only_input_unchanged",juce::SHA256(input).toHexString()==inputHash);audio.stop();
    juce::DynamicObject::Ptr report(new juce::DynamicObject());report->setProperty("passed",ok);report->setProperty("renderer",engine());report->setProperty("uiTimerRunning",realUiTimer);report->setProperty("scope",realUiTimer?"actual Main callbacks and 30Hz UI timer, native peer paints and MLD5 engine input; no audio output device or listening assertion":"isolated Main callbacks without its periodic timer, native peer paints and MLD5 input; no audio output device or listening assertion");report->setProperty("scenarios",juce::var(scenarios));
    window.clearContentComponent();
    return output.getChildFile("main-pitch-edit-profile.json").replaceWithText(juce::JSON::toString(juce::var(report),false))&&output.getChildFile("verification.txt").replaceWithText(log)&&ok;
   #endif
}
}
