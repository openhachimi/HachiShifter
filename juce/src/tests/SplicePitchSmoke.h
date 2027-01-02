#pragma once
#include "../MainComponent.h"
#include "../NativeTrimSource.h"
#include "../NativeF0Editor.h"
#include "../SpliceEditor.h"
#include "../NativeMaterialContinuity.h"
#include "../backend/AnalysisService.h"
#include "../backend/FcpeAnalyzer.h"
#include "../SettingsComponent.h"
#include "../ModelessWindows.h"
#include <iostream>
namespace hachi
{
// A recording dropped into the splice view must end up with its measured pitch,
// also when it is cut before the analysis arrives, and in older projects. With
// a song and recordings the real analysis models run; without, only the model.
inline bool MainComponent::diagnosticSplicePitch(const juce::File& output,const juce::File& song,const juce::StringArray& recordings)
{
    if(output.exists()||output.createDirectory().failed())return false;
    stopTimer();audio.stop();bool ok=true;juce::String error;
    const auto check=[&](const char* name,bool pass){ok&=pass;std::cout<<name<<'='<<pass<<std::endl;};
    const auto pump=[&]{
#if JUCE_WINDOWS
        MSG message{};for(int i=0;i<128&&PeekMessageW(&message,nullptr,0,0,PM_REMOVE);++i){TranslateMessage(&message);DispatchMessageW(&message);}
#endif
        juce::Thread::sleep(3);project.dispatchPendingMessages();};
    const auto wait=[&](const std::function<bool()>& ready,int ms){const auto end=juce::Time::getMillisecondCounterHiRes()+ms;while(!ready()&&juce::Time::getMillisecondCounterHiRes()<end)pump();return ready();};
    const auto tone=output.getChildFile("tone.wav");
    {
        juce::AudioBuffer<float> pcm(1,48000);for(int i=0;i<48000;++i)pcm.setSample(0,i,.2f*std::sin(float(juce::MathConstants<double>::twoPi*329.63*i/48000.)));
        juce::WavAudioFormat format;auto stream=tone.createOutputStream();std::unique_ptr<juce::AudioFormatWriter> writer(format.createWriterFor(stream.release(),48000,1,24,{},0));writer->writeFromAudioSampleBuffer(pcm,0,48000);
    }
    const auto block=[](const juce::File& f,const char* id,double at,double length){
        ClipData c;c.id=id;c.sourceFile=f;c.startSeconds=at;c.durationSeconds=c.sourceDurationSeconds=length;c.sourceTimeMap={{0,0},{length,length}};
        NoteData n;n.id=juce::String(id)+"-note";n.label=id;n.durationSeconds=length;n.midiNote=n.sourceMidiCenter=60;c.notes={n};return c;};
    {
        auto c=block(tone,"adjacent",1.,1.);
        auto left=c.notes.front();left.durationSeconds=.5;left.consonantSeconds=.1;
        left.utauPreutteranceOverrideEnabled=true;left.utauPreutteranceSeconds=.1;left.utauConsonantVelocity=100;
        left.contour={{0,0,0,true},{.2,10,10,true},{.5,0,0,true}};
        left.sourceF0=std::make_shared<const NativeF0Curve>(NativeF0Curve{NativeF0Mode::manual,false,{{0.,60},{.2,61},{1.,62}}});
        auto right=left;right.id="adjacent-second";right.startSeconds=.5;c.notes={left,right};
        TrackData lane;lane.id="adjacent-lane";lane.pitchAlgorithm=PitchAlgorithm::mld5;lane.clips={c};
        ProjectData doc;doc.tracks={lane};ProjectModel m;m.resetDocument(doc);
        const auto initial=m.contentFingerprint();
        const bool changed=m.setNotesUtauConsonantVelocity({right.id},200,&error);
        auto now=m.snapshot().tracks.front().clips.front();
        const auto a=nativeNoteVisualSpan(now.notes.front(),now),b=nativeNoteVisualSpan(now.notes.back(),now);
        check("adjacent_pinned_with_source_f0",changed&&std::abs(a.p-1.1)<1.e-7&&std::abs(b.p-1.6)<1.e-7
            &&std::abs(a.to-b.from)<1.e-7&&std::abs(b.to-2.)<1.e-7&&now.notes.front().sourceF0&&now.notes.back().sourceF0
            &&std::abs(now.notes.front().sourceF0->at(.1/now.notes.front().durationSeconds)-61)<.001
            &&std::abs(now.notes.back().sourceF0->at((b.p-b.from)/now.notes.back().durationSeconds)-61)<.001);
        // Repeat extraction on a generated tone with a user-corrected source
        // and an absolute target, including the FlatPitch write flags.
        for(auto& n:doc.tracks.front().clips.front().notes)
        {
            n.pitchUserAuthored=n.nativeIndependentPitch=true;
            n.utauAutoPitchTransition=false;
            for(auto& k:n.contour){k.hasManualTarget=true;k.manualTargetCents=150.f+float(k.timeSeconds*20.);}
        }
        for(bool astra:{true,false})
        {
            auto cfg=backend::AnalysisService::configFromProperties(preferences.get());
            cfg.useAstra=astra;cfg.preserveTarget=true;
            backend::AnalysisStatus status;
            const auto expected=AudioEngine::diagnosticNativeTargetMidi(doc,0,0);
            const auto source=doc.tracks.front().clips.front().notes.front().sourceF0;
            const bool measured=backend::AnalysisService::reanalyseProjectSourcePitch(doc,cfg,error,{},&status);
            const auto actual=AudioEngine::diagnosticNativeTargetMidi(doc,0,0);
            const auto& kept=doc.tracks.front().clips.front().notes.front();
            check(astra?"astra_keeps_corrected_source_and_target":"fcpe_keeps_corrected_source_and_target",
                measured&&status.activeBackend==(astra?"AstraF0":"FCPE")&&kept.sourceF0==source
                &&kept.pitchUserAuthored&&kept.nativeIndependentPitch&&expected.size()>=100&&actual.size()==expected.size()
                &&std::equal(expected.begin(),expected.end(),actual.begin(),[](float a,float b){return std::abs(a-b)<.0001f;}));
        }
        // Right-click outside the selection must not switch the prior selection.
        ProjectModel single;single.resetDocument(doc);
        I18n language;juce::String issue;
        PianoRollComponent panel(single,language);
        panel.nativeAnalysisConfig=[&]{return backend::AnalysisService::configFromProperties(preferences.get());};
        panel.onEditRejected=[&](const auto& message){issue=message;};
        panel.setFocusedTrack(lane.id);panel.setFocusedClip(c.id);panel.diagnosticRefresh();
        panel.setSelectedNoteIds({right.id});
        const auto before=single.contentFingerprint();
        const auto hit=[&](int which){
            issue.clear();
            const auto rev=single.revisionNumber();
            panel.applyNoteMenuChoice(left.id,which,0,{});
            const bool done=wait([&]{return issue.isNotEmpty()||single.revisionNumber()!=rev;},90000);
            if(issue.isNotEmpty())std::cout<<"detector error="<<issue<<std::endl;
            return done && issue.isEmpty();
        };
        const bool first=hit(nativeF0::astraItem);
        const auto switched=single.snapshot();const auto& pair=switched.tracks.front().clips.front();
        const auto& original=doc.tracks.front().clips.front();
        const auto oldPitch=AudioEngine::diagnosticNativeTargetMidi(doc,0,0);
        const auto newPitch=AudioEngine::diagnosticNativeTargetMidi(switched,0,0);
        check("detector_right_click_only",first && pair.notes.front().pitchDetector==NativePitchDetector::astraF0
            && pair.notes.back().pitchDetector==NativePitchDetector::fcpe
            && pair.notes.front().sourceF0==original.notes.front().sourceF0
            && pair.nativeSourcePitch==original.nativeSourcePitch && pair.notes.back().sourceMidiCenter==original.notes.back().sourceMidiCenter
            && pair.notes.back().contour.size()==original.notes.back().contour.size()
            && std::equal(oldPitch.begin(),oldPitch.end(),newPitch.begin(),newPitch.end(),
                [](float a,float b){return std::abs(a-b)<.0001f;}));
        const auto file=output.getChildFile("note-detector.hjpx");ProjectModel reopened;
        check("detector_persistent",single.save(file,error)&&reopened.load(file,error)&&[&]{
            const auto loaded=reopened.snapshot();const auto& notes=loaded.tracks.front().clips.front().notes;
            return notes.size()==2&&notes.front().pitchDetector==NativePitchDetector::astraF0
                &&notes.back().pitchDetector==NativePitchDetector::fcpe&&notes.front().sourceF0;
        }());
        check("detector_undo_redo",single.undo()&&single.contentFingerprint()==before&&single.redo());
        single.dispatchPendingMessages();panel.diagnosticRefresh();
        // The clicked note may already use the requested algorithm.
        panel.setSelectedNoteIds({left.id,right.id});
        const auto mixed=single.contentFingerprint();
        const bool grouped=hit(nativeF0::astraItem);
        const auto both=single.snapshot();
        const auto& batch=both.tracks.front().clips.front();
        check("detector_mixed_selection",grouped && batch.notes.front().pitchDetector==NativePitchDetector::astraF0
            &&batch.notes.back().pitchDetector==NativePitchDetector::astraF0
            &&batch.notes.back().sourceF0==original.notes.back().sourceF0 && batch.nativeSourcePitch==original.nativeSourcePitch);
        const auto astraState=single.contentFingerprint();
        check("detector_batch_undo_mixed",single.undo()&&single.contentFingerprint()==mixed
            &&single.redo()&&single.contentFingerprint()==astraState);
        single.dispatchPendingMessages();panel.diagnosticRefresh();
        panel.setSelectedNoteIds({left.id,right.id});
        const bool returned=hit(nativeF0::fcpeItem);
        const auto together=single.snapshot();
        const auto& updated=together.tracks.front().clips.front().notes;
        const auto batchTarget=AudioEngine::diagnosticNativeTargetMidi(together,0,0);
        check("detector_batch_both_targets",returned && updated.front().pitchDetector==NativePitchDetector::fcpe
            &&updated.back().pitchDetector==NativePitchDetector::fcpe
            &&updated.front().sourceF0==original.notes.front().sourceF0 && updated.back().sourceF0==original.notes.back().sourceF0
            &&std::equal(oldPitch.begin(),oldPitch.end(),batchTarget.begin(),batchTarget.end(),
                [](float a,float b){return std::abs(a-b)<.0001f;}));
        const auto fcpeState=single.contentFingerprint();
        const auto groupFile=output.getChildFile("group-detector.hjpx");
        check("detector_batch_persistent",single.save(groupFile,error)&&reopened.load(groupFile,error)&&[&]{
            const auto loaded=reopened.snapshot();const auto& notes=loaded.tracks.front().clips.front().notes;
            return notes.size()==2&&notes.front().pitchDetector==NativePitchDetector::fcpe
                &&notes.back().pitchDetector==NativePitchDetector::fcpe&&notes.front().sourceF0&&notes.back().sourceF0;
        }());
        check("detector_batch_single_undo",single.undo()&&single.contentFingerprint()==astraState
            &&single.redo()&&single.contentFingerprint()==fcpeState&&single.undo());
        single.dispatchPendingMessages();panel.diagnosticRefresh();
        panel.setSelectedNoteIds({left.id,right.id});
        panel.applyNoteMenuChoice(left.id,nativeF0::firstItem,0,{});
        auto raw=single.snapshot().tracks.front().clips.front().notes.front();
        check("reset_keeps_detector",!raw.sourceF0&&raw.pitchDetector==NativePitchDetector::astraF0
            &&single.snapshot().tracks.front().clips.front().notes.back().sourceF0);
        check("detector_return_fcpe",hit(nativeF0::fcpeItem)
            &&single.snapshot().tracks.front().clips.front().notes.front().pitchDetector==NativePitchDetector::fcpe);
        const auto unchanged=single.contentFingerprint();
        check("detector_stale_rejected",!single.applyNativePitchMeasurements({raw},single.documentIdentity(),single.revisionNumber()-1)
            &&unchanged==single.contentFingerprint());
        auto removed=raw;removed.id="removed";
        check("detector_batch_missing_rejected",!single.applyNativePitchMeasurements({raw,removed},
            single.documentIdentity(),single.revisionNumber()) && unchanged==single.contentFingerprint());
        auto across=doc;
        auto& otherClips=across.tracks.front().clips;
        auto other=otherClips.front();other.id="other-clip";other.startSeconds+=2.;
        other.notes.front().id="other-left";other.notes.back().id="other-right";otherClips.push_back(other);
        auto cfg=panel.nativeAnalysisConfig();cfg.useAstra=true;
        std::vector<NoteData> changes;size_t unvoiced=0;
        check("detector_disjoint_clips",backend::AnalysisService::reanalyseSelectedSourcePitch(across,lane.id,
            {left.id,"other-right"},cfg,changes,unvoiced,error) && !unvoiced && changes.size()==2
            &&std::all_of(changes.begin(),changes.end(),[&](const auto& n){
                return (n.id==left.id||n.id=="other-right")&&n.pitchDetector==NativePitchDetector::astraF0;}));
        cfg.useAstra=false;
        check("detector_batch_noop",backend::AnalysisService::reanalyseSelectedSourcePitch(across,lane.id,
            {left.id,"other-right"},cfg,changes,unvoiced,error)&&changes.empty()&&!unvoiced);
        check("adjacent_pin_undo",m.undo()&&initial==m.contentFingerprint());
    }
    // Facts: E4 for .1-.5 s, G4 for .5-.9 s, silence outside.
    {
        auto c=block(tone,"beat",1.,1.);auto& n=c.notes.front();n.utauPreutteranceOverrideEnabled=true;n.utauPreutteranceSeconds=n.consonantSeconds=.16;
        n.utauConsonantVelocity=100;n.midiNote=71;n.contour={{0,0,0,true},{.5,75,50,true},{1,0,0,true}};
        TrackData lane;lane.id="beat-track";lane.pitchAlgorithm=PitchAlgorithm::mld5;lane.clips={c};ProjectData doc;doc.tracks={lane};ProjectModel m;m.resetDocument(doc);
        const auto pinned=[&]{auto now=m.snapshot().tracks.front().clips.front();auto span=nativeNoteVisualSpan(now.notes.front(),now);std::cout<<"P="<<span.p<<" start="<<span.from<<std::endl;return std::abs(span.p-1.16)<1.e-7&&std::abs(span.to-2.)<1.e-7;};
        check("speed_keeps_P",m.setNotesUtauConsonantVelocity({n.id},200,&error)&&pinned()&&std::abs(m.snapshot().tracks.front().clips.front().startSeconds-1.08)<1.e-7);
        check("speed_undo",m.undo()&&pinned());
        {
            auto vowel=doc;vowel.tracks.front().clips.front().notes.front().consonantSeconds=0.;
            m.resetDocument(vowel);
            check("vowel_explicit_P_kept_after_cut",m.setNotesUtauConsonantVelocity({n.id},150,&error)&&pinned()
                &&m.snapshot().tracks.front().clips.front().notes.front().consonantSeconds==0.
                &&m.undo()&&pinned());
            m.resetDocument(doc);
        }
        SampleRegionSetting row;row.materialRegionId="beat-row";row.materialAudioId="take";row.name="a";row.regionEndSeconds=1.;row.simplifiedConsonant=true;row.alignmentSeconds=row.fixedDurationSeconds=.24;
        ProjectModel::WrenchPlacement binding;binding.notes[row.materialRegionId]=n.id;
        check("wrench_keeps_P",m.applyWrenchRegions(c.id,m.documentIdentity(),m.revisionNumber(),tone,juce::SHA256(tone).toHexString(),{row},false,error,true,&binding)&&pinned());
        m.resetDocument(doc);I18n lang;PianoRollComponent roll(m,lang);roll.setSize(1800,5000);
        roll.setFocusedTrack(lane.id);roll.setFocusedClip(c.id);roll.setPixelsPerSecond(400);roll.setRowHeight(32);
        roll.setTool(PianoRollComponent::Tool::note);roll.setSelectedNoteIds({n.id});roll.setPaintDiagnosticEnabled(true);roll.diagnosticRefresh();
        const auto down=roll.diagnosticHitBounds(0).getCentre();
        const auto mouse=[&](float dx){return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(),down.translated(dx,0),juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier|juce::ModifierKeys::altModifier),0,0,0,0,0,&roll,&roll,juce::Time::getCurrentTime(),down,juce::Time::getCurrentTime(),1,dx!=0);};
        const auto paint=[&]{auto image=roll.createComponentSnapshot({0,int(down.y)-80,1600,180});return image.isValid()&&roll.diagnosticPaint().dragPreview;};
        roll.mouseDown(mouse(0));roll.mouseDrag(mouse(60));
        const auto settle=[&]{return wait([&]{return !roll.diagnosticTimingPending();},5000)&&paint();};
        bool stable=settle();
        for(float x:{90.f,130.f,170.f,210.f}){
            roll.mouseDrag(mouse(x));stable&=paint()&&settle();
            const auto& positions=roll.diagnosticPaint().dragNoteClocks;
            stable&=!positions.empty()&&positions.front().second[0]>1.1;
        }
        roll.mouseUp(mouse(210));check("drag_keeps_previous_projection_until_ready",stable);
        // Optional interactive QA. Use an isolated native window and dispatch
        // component events only; never send global input to the user's editor.
        if(juce::SystemStats::getEnvironmentVariable("HACHI_QA_NATIVE_DRAG",{})=="1")
        {
            m.resetDocument(doc);m.dispatchPendingMessages();roll.diagnosticRefresh();
            roll.setSelectedNoteIds({n.id});const auto before=m.contentFingerprint();
            juce::Viewport view;view.setViewedComponent(&roll,false);view.setSize(1060,320);
            ModelessWindows windows;juce::DialogWindow::LaunchOptions options;
            options.dialogTitle="HachiShifter QA";options.useNativeTitleBar=true;
            options.content.setNonOwned(&view);auto* window=windows.show(options,"drag");
            view.setViewPosition(290,int(down.y)-150);pump();
            check("native_peer_and_visible_note",roll.getPeer()&&roll.isShowing()&&view.getViewArea().contains(down.roundToInt()));
            const auto actualPaint=[&]{
                const auto last=roll.diagnosticPaint().count;roll.repaint();
                return wait([&]{return roll.diagnosticPaint().count>last;},3000);
            };
            roll.mouseDown(mouse(0));roll.mouseDrag(mouse(60));
            bool continuous=wait([&]{return !roll.diagnosticTimingPending();},5000)&&actualPaint();
            int verified=0;float lastX=60;
            for(int i=0;i<128&&continuous;++i){
                // Keep this drag entirely away from the origin, with several
                // changes of direction and multiple superseded events per paint.
                for(int j=0;j<3;++j){lastX=80.f+float(std::abs((3*i+j)%160-80))*3.f;roll.mouseDrag(mouse(lastX));}
                continuous=actualPaint();const auto& frame=roll.diagnosticPaint();
                continuous=continuous&&frame.dragPreview&&frame.dragNoteClocks.size()==1&&frame.dragNoteClocks.front().first==n.id
                    &&frame.dragNoteClocks.front().second[0]>=1.1499&&frame.dragNoteClocks.front().second[0]<=1.8001;
                if(continuous)++verified;
            }
            std::cout<<"native_drag_verified="<<verified<<std::endl;
            check("native_drag_no_origin_frame",continuous&&verified==128&&before==m.contentFingerprint());
            roll.mouseUp(mouse(lastX));m.dispatchPendingMessages();
            const auto committed=m.snapshot().tracks.front().clips.front();
            check("native_drag_release_latest",std::abs(committed.startSeconds+committed.notes.front().startSeconds-1.-lastX/400.)<1.e-6);
            check("native_drag_undo_once",m.undo()&&m.contentFingerprint()==before&&!m.canUndo());
            const auto original=window->getScreenBounds();window->setTopLeftPosition(-15000,-15000);pump();
            const auto& displays=juce::Desktop::getInstance().getDisplays();
            const auto reachable=[&]{const auto bounds=window->getScreenBounds();
                const auto title=bounds.withHeight(12).translated(0,-12);
                for(const auto& screen:displays.displays)if(screen.userArea.getIntersection(title).getWidth()>=100)return true;
                return false;};
            check("native_offscreen_fixture",!reachable());
            check("native_reopen_reveals_title",windows.showExisting("drag")&&wait(reachable,2000));
            const auto visible=window->getScreenBounds();
            check("native_reachable_not_recentred",windows.showExisting("drag")&&window->getScreenBounds()==visible&&!original.isEmpty());
            window->setMinimised(true);const bool minimised=wait([&]{return window->isMinimised();},2000);
            check("native_restore_minimised",minimised&&windows.showExisting("drag")&&wait([&]{return !window->isMinimised()&&reachable();},3000));
            windows.clear();view.setViewedComponent(nullptr,false);
        }
        const auto cfg=backend::AnalysisService::configFromProperties(preferences.get());
        if(backend::AnalysisService::status(cfg).fcpeModelPath.getFileName()=="astraf0.onnx"){
            auto frames=backend::FcpeAnalyzer::analyse(tone,backend::AnalysisService::status(cfg).fcpeModelPath,{},error);
            check("astra_tone",cfg.useAstra&&frames.size()==101&&frames[50].voiced&&std::abs(frames[50].midi-64.f)<.25f);
        }
    }
    std::vector<NoteData> facts;
    for(const auto [from,midi]:{std::pair{.1,64.f},{.5,67.f}}){NoteData n;n.startSeconds=from;n.durationSeconds=.4;n.midiNote=n.sourceMidiCenter=midi;
        for(double t=0;t<=.4;t+=.005){PitchPoint p;p.timeSeconds=t;p.voiced=true;p.relativeCents=p.withoutVibratoCents=float(10*std::sin(t*40));n.contour.push_back(p);}facts.push_back(n);}
    const auto sounding=[](const NoteData& n,double t){for(size_t i=1;i<n.contour.size();++i)if(n.contour[i].timeSeconds>=t)return n.sourceMidiCenter+n.contour[i].relativeCents/100.f;return -1.f;};
    {
        ProjectModel m;ProjectData data;TrackData lane;lane.id="lane";lane.pitchAlgorithm=PitchAlgorithm::mld5;data.tracks={lane};m.resetDocument(data);
        check("insert",m.insertSpliceClips("lane",{block(tone,"whole",0,1),block(tone,"cut",2,1),block(tone,"tuned",4,1)},error));
        check("cut_before_analysis",m.splitSpliceClip("lane","cut",2.5,error));
        m.updateNotePitchCentres({"tuned-note"},[](const TrackData&,const NoteData&)->std::optional<float>{return 70.f;});
        const auto undoable=m.canUndo();const auto sha=juce::SHA256(tone).toHexString();
        check("facts_attached",m.setNativeTrimSourceAnalysis(tone,facts,sha,m.documentIdentity()));
        const auto view=m.snapshot();int blocks=0;
        for(const auto& c:view.tracks[0].clips){const auto& n=c.notes[0];blocks+=int(c.notes.size());
            std::cout<<c.id<<" midi="<<n.midiNote<<" centre="<<n.sourceMidiCenter<<" points="<<n.contour.size()<<std::endl;
            if(c.id=="whole")check("whole_measured",n.sourcePitchMeasured&&n.midiNote==n.sourceMidiCenter&&n.sourceMidiCenter>63.5f&&n.sourceMidiCenter<67.5f&&n.contour.size()>100&&std::abs(sounding(n,.3)-64.f)<.2f&&std::abs(sounding(n,.7)-67.f)<.2f&&!n.contour.front().voiced);
            else if(c.id=="tuned")check("chosen_pitch_kept",n.midiNote==70.f&&n.sourceMidiCenter>63.5f&&n.sourceMidiCenter<67.5f);
            else if(c.id=="cut")check("left_piece_own_centre",std::abs(n.sourceMidiCenter-64.f)<.2f&&n.contour.size()>50);
            else check("right_piece_own_centre",std::abs(n.sourceMidiCenter-67.f)<.2f&&std::abs(n.midiNote-67.f)<.2f);}
        check("blocks_stay_whole",blocks==4&&m.canUndo()==undoable);
        for(const auto& c:view.tracks[0].clips)check("nothing_left_to_measure",!hasSplicePlaceholder(c));
        // The state older builds saved: real reference, C4 as the centre.
        auto old=view;for(auto& c:old.tracks[0].clips)if(c.id=="tuned"){auto& n=c.notes[0];n.sourceMidiCenter=60;n.contour.resize(2);n.contour[0].relativeCents=400;n.contour[1].timeSeconds=1.;}
        ProjectModel stale,fresh;stale.resetDocument(old);const auto file=output.getChildFile("old.hjpx");
        check("old_project_repaired",stale.save(file,error)&&fresh.load(file,error)&&[&]{const auto again=fresh.snapshot();for(const auto& c:again.tracks[0].clips)if(c.id=="tuned")return c.notes[0].midiNote==70.f&&std::abs(c.notes[0].sourceMidiCenter-(view.tracks[0].clips.back().notes[0].sourceMidiCenter))<.01f&&c.notes[0].contour.size()>100;return false;}());
    }
    // Stretched while the analysis was still running, then resized afterwards.
    for(const double stretch:{.025,-.05,.3})
    {
        ProjectModel m;ProjectData data;TrackData lane;lane.id="lane";lane.pitchAlgorithm=PitchAlgorithm::mld5;data.tracks={lane};m.resetDocument(data);
        const auto sha=juce::SHA256(tone).toHexString();
        const bool ready=m.insertSpliceClips("lane",{block(tone,"early",0,1)},error)&&m.editSpliceNote("lane","early-note",0.,1.+stretch,1.,0.,0.,m.revisionNumber(),error)&&m.setNativeTrimSourceAnalysis(tone,facts,sha,m.documentIdentity());
        const auto measured=m.snapshot().tracks[0].clips[0].notes[0];
        const bool back=m.resizeNativeNoteEdge("early-note",-stretch,false);const auto n=m.snapshot().tracks[0].clips[0].notes[0];
        std::cout<<"stretch "<<stretch<<" ready="<<ready<<" centre="<<measured.sourceMidiCenter<<" back="<<back<<" length="<<n.durationSeconds<<" "<<error<<std::endl;
        check("resize_after_late_analysis",ready&&back&&std::abs(n.durationSeconds-1.)<1.e-6);
        check("stretch_after_late_analysis",m.editSpliceNote("lane","early-note",0.,1.2,1.,0.,0.,m.revisionNumber(),error)&&std::abs(m.snapshot().tracks[0].clips[0].notes[0].durationSeconds-1.2)<1.e-6);
    }
    // A measured sample beside one which is not measured (yet): still editable.
    for(const double gap:{-.001,0.,.2})for(const bool leftMeasured:{false,true})
    {
        const auto twin=output.getChildFile("twin.wav");if(!twin.existsAsFile())tone.copyFileTo(twin);
        ProjectModel m;ProjectData data;TrackData lane;lane.id="lane";lane.pitchAlgorithm=PitchAlgorithm::mld5;
        auto one=block(tone,"one",.5,1.),two=block(twin,"two",1.5+gap,1.);for(auto* c:{&one,&two}){c->spliceImported=true;c->audioDurationSeconds=1.;}
        lane.clips={one,two};data.tracks={lane};m.resetDocument(data);
        const auto file=leftMeasured?tone:twin;const juce::String id=leftMeasured?"one-note":"two-note";
        bool fine=m.editSpliceNote("lane",id,leftMeasured?.5:1.5+gap,leftMeasured?.9:1.1,1.,0.,0.,m.revisionNumber(),error);
        fine&=m.setNativeTrimSourceAnalysis(file,facts,juce::SHA256(file).toHexString(),m.documentIdentity());
        const bool shorter=m.resizeNativeNoteEdge(id,-.05,false),longer=m.resizeNativeNoteEdge(id,.02,false);
        std::cout<<"mixed gap="<<gap<<" left="<<leftMeasured<<" ready="<<fine<<" shorter="<<shorter<<" longer="<<longer<<" "<<error<<std::endl;
        check("resize_beside_unmeasured",fine&&shorter&&longer);
        if(leftMeasured&&gap>=0.) // growing stops at the neighbour
        {
            (void)m.resizeNativeNoteEdge(id,1.,false);const auto now=m.snapshot();double end=0.,next=0.;
            for(const auto& c:now.tracks[0].clips)(c.notes[0].id==id?end:next)=c.startSeconds+(c.notes[0].id==id?c.notes[0].durationSeconds:0.);
            std::cout<<"obstacle end="<<end<<" next="<<next<<std::endl;check("neighbour_still_limits",end<=next+1.e-6&&end>next-.02);
        }
    }
    // The offer to register recordings is not a running task.
    {
        ProjectData data;TrackData lane;lane.id="lane";lane.pitchAlgorithm=PitchAlgorithm::mld5;auto c=block(tone,"offer",1,1);c.notes[0].sourcePitchMeasured=true;c.notes[0].sourceMidiCenter=c.notes[0].midiNote=64;
        lane.clips={c};data.tracks={lane};project.resetDocument(data);pump();selectedTrackId="lane";selectedClipId="offer";selectedNoteId="offer-note";pianoRoll.setFocusedTrack("lane");pianoRoll.setSelectedNoteIds({"offer-note"});
        offerMaterialFolderForImport(project.snapshot(),false);
        check("offer_shown",wait([&]{return registrationInfoBar.isVisible();},8000)&&projectRegistrationOperation!=nullptr);
        check("offer_is_not_busy",!projectRegistrationBusy());
        wrenchButton.onClick();check("wrench_during_offer",pianoRoll.registrationViewActive());
        if(const auto session=pianoRoll.registrationSession()){const bool named=session->nameSelection({session->rows().front().materialRegionId},"ka",error);pianoRoll.registrationEdited(named,error);
            check("annotate_during_offer",named&&project.snapshot().tracks[0].clips[0].notes[0].label=="ka");std::cout<<"status "<<statusLabel.getText()<<std::endl;}
        if(pianoRoll.registrationViewActive())finishRegistrationExit();cancelProjectMaterialRegistration();
    }
    if(preferences)for(const auto& [key,name]:{std::pair{"algorithm.gamePath","HACHISHIFTER_GAME_MODEL_DIR"},{"algorithm.fcpePath","HACHISHIFTER_FCPE_ONNX"}})
        if(const auto path=juce::SystemStats::getEnvironmentVariable(name,{});path.isNotEmpty())preferences->setValue(key,path);
    if(!recordings.isEmpty())
    {
        ProjectData data;TrackData lane;lane.id="lane";lane.pitchAlgorithm=PitchAlgorithm::mld5;data.tracks={lane};project.resetDocument(data);pump();selectedTrackId="lane";setSize(1400,860);resized();
        spliceViewButton.onClick();pump();check("splice_open",spliceView&&spliceEditor);
        spliceEditor->setSize(1300,500);spliceEditor->filesDropped(recordings,400,150);
        check("recordings_dropped",project.snapshot().tracks[0].clips.size()==size_t(recordings.size()));
        const auto measured=[&]{const auto now=project.snapshot();for(const auto& c:now.tracks[0].clips)if(hasSplicePlaceholder(c))return false;return pendingNativeAnalyses==0;};
        check("drop_starts_analysis",wait([&]{return pendingNativeAnalyses>0;},4000));
        check("drop_measured",wait(measured,120000));
        for(const auto now=project.snapshot();const auto& c:now.tracks[0].clips)
        {
            const auto& n=c.notes[0];int voiced=0;for(const auto& p:n.contour)voiced+=p.voiced;
            std::cout<<"real "<<c.sourceFile.getFileName()<<" notes="<<c.notes.size()<<" midi="<<n.midiNote<<" centre="<<n.sourceMidiCenter<<" points="<<n.contour.size()<<" voiced="<<voiced<<" backend="<<lastNativeAnalysisBackend<<std::endl;
            check("real_pitch",c.notes.size()==1&&n.sourcePitchMeasured&&voiced>20&&n.sourceMidiCenter!=60.f&&n.midiNote==n.sourceMidiCenter);
            juce::String track;for(const auto& p:n.contour)track<<juce::String(p.timeSeconds,4)<<","<<(p.voiced?juce::String(n.sourceMidiCenter+p.relativeCents/100.f,3):juce::String("nan"))<<"\n";
            output.getChildFile(c.sourceFile.getFileNameWithoutExtension()+".csv").replaceWithText(track);
        }
        if(auto image=createComponentSnapshot(getLocalBounds()).convertedToFormat(juce::Image::RGB);image.isValid())if(auto stream=output.getChildFile("dropped.png").createOutputStream())juce::PNGImageFormat().writeImageToStream(image,*stream);
        setSpliceView(false);
    }
    if(song.existsAsFile())
    {
        check("song_loads",project.load(song,error));pump();project.dispatchPendingMessages();
        const auto ready=[&]{const auto now=project.snapshot();for(const auto& t:now.tracks)for(const auto& c:t.clips)if(hasSplicePlaceholder(c))return false;return pendingNativeAnalyses==0;};
        if(!ready())scheduleNativeTrimSourceAnalysis(project.snapshot());
        check("song_all_measured",wait(ready,120000));
        const auto prior=project.contentFingerprint();showSettings(2);pump();
        auto* window=settingsWindows.findVisible<SettingsComponent>();
        std::function<juce::ComboBox*(juce::Component*)> findPicker=[&](auto* c)->juce::ComboBox*{
            if(c->getComponentID()=="settings-f0")return dynamic_cast<juce::ComboBox*>(c);
            for(auto* child:c->getChildren())if(auto* found=findPicker(child))return found;
            return nullptr;};
        auto* picker=window?findPicker(window):nullptr;
        check("settings_one_astra_default",picker&&picker->getNumItems()==2&&picker->getText()=="AstraF0");
        if(picker){
            auto choose=[&](int id,int answer){picker->setSelectedId(id,juce::sendNotificationSync);pump();
                auto* dialog=juce::Component::getCurrentlyModalComponent();if(!dialog||dialog->getComponentID()!="reanalyse-f0")return false;
                dialog->exitModalState(answer);pump();return true;};
            check("decline_keeps_project",choose(2,0)&&!backend::AnalysisService::configFromProperties(preferences.get()).useAstra&&prior==project.contentFingerprint());
            check("accept_remeasures",choose(1,1)&&wait([&]{return lastNativeAnalysisBackend=="AstraF0"&&!pendingNativeAnalyses;},90000));
            ProjectModel cold;const auto file=output.getChildFile("switch.hjpx");
            check("switch_reopens",project.save(file,error)&&cold.load(file,error)&&cold.snapshot().tracks.size()==project.snapshot().tracks.size());
            check("switch_one_undo",project.undo()&&project.contentFingerprint()==prior);pump();
        }
        settingsWindows.clear();
        {
            const auto seed=project.snapshot();int changed=0,refused=0;double drift=0;
            ProjectModel trial;trial.resetDocument(seed);
            for(const auto& lane:seed.tracks)if(trackShowsAllNativeRegions(lane)&&!lane.accompaniment&&!lane.referenceOnly)
                for(const auto& clip:lane.clips)if(clip.parts.empty())for(const auto& note:clip.notes){
                    const auto old=nativeNoteVisualSpan(note,clip);
                    if(note.nativeUnpitched||old.p-old.from<.005||old.to-old.p<.005)continue;
                    if(!trial.setNotesUtauConsonantVelocity({note.id},note.utauConsonantVelocity==150?125:150,&error)){++refused;std::cout<<"pin refused: "<<note.id<<" "<<error<<std::endl;continue;}
                    ++changed;
                    for(const auto after=trial.readSnapshot();const auto& t:after->tracks)if(t.id==lane.id)for(const auto& c:t.clips)if(c.id==clip.id)for(const auto& n:c.notes)if(n.id==note.id)
                        drift=std::max(drift,std::abs(old.p-nativeNoteVisualSpan(n,c).p));
                    trial.undo();
                }
            std::cout<<"real P edits="<<changed<<" refused="<<refused<<" drift="<<drift<<std::endl;check("project_P_locked",changed>0&&drift<1.e-6);
        }
        auto updated=project.snapshot();const auto original=updated;
        for(bool astra:{true,false}){
            auto cfg=backend::AnalysisService::configFromProperties(preferences.get());cfg.useAstra=astra;cfg.preserveTarget=true;
            backend::AnalysisStatus used;const bool done=backend::AnalysisService::reanalyseProjectSourcePitch(updated,cfg,error,{},&used);
            double worst=0,projected=0;int count=0,changed=0,samples=0;
            for(size_t ti=0;ti<original.tracks.size();++ti){const auto& t=original.tracks[ti];if(!trackShowsAllNativeRegions(t)||t.referenceOnly||t.accompaniment||t.scoreReferenceOnly)continue;
                const auto lineA=AudioEngine::projectTrackNotePitch(t,original.nativeConnections);
                const auto lineB=AudioEngine::projectTrackNotePitch(updated.tracks[ti],updated.nativeConnections);
                for(const auto& a:lineA)if(a.continuousLocalCents){
                    auto it=std::find_if(lineB.begin(),lineB.end(),[&](auto& b){return b.noteId==a.noteId;});
                    if(it==lineB.end()||!it->continuousLocalCents){projected=999;continue;}
                    for(double x=0;x<a.durationSeconds;x+=.002){++samples;projected=std::max(projected,double(std::abs(a.continuousLocalCents(x)-it->continuousLocalCents(x)))/100.);}
                }
                for(size_t ci=0;ci<t.clips.size();++ci)for(size_t ni=0;ni<t.clips[ci].notes.size();++ni){
                    const auto& x=t.clips[ci].notes[ni];const auto& y=updated.tracks[ti].clips[ci].notes[ni];if(x.nativeUnpitched)continue;
                    ++count;changed+=x.sourceMidiCenter!=y.sourceMidiCenter;auto a=ownPitchPoints(x),b=ownPitchPoints(y);
                    if(x.midiNote!=y.midiNote||x.startSeconds!=y.startSeconds||x.durationSeconds!=y.durationSeconds)worst=999;
                    for(double u=0;u<x.durationSeconds;u+=.002)worst=std::max(worst,double(std::abs(evaluatePitchCurve(a,u)-evaluatePitchCurve(b,u))));
                }}
            std::cout<<"detector="<<used.activeBackend<<" notes="<<count<<" changed="<<changed<<" maxMidi="<<worst<<" error="<<error<<std::endl;
            check("switch_keeps_tuning",done&&count&&changed&&worst<.001&&used.activeBackend==(astra?"AstraF0":"FCPE"));
            std::cout<<"projected samples="<<samples<<" maxMidi="<<projected<<std::endl;
            check("switch_keeps_projected_pitch",samples>0&&projected<.001);
        }
        for(const auto now=project.snapshot();const auto& t:now.tracks)for(const auto& c:t.clips)if(c.spliceImported)for(const auto& n:c.notes)
        {int voiced=0;for(const auto& p:n.contour)voiced+=p.voiced;std::cout<<"song "<<n.label<<" midi="<<n.midiNote<<" centre="<<n.sourceMidiCenter<<" points="<<n.contour.size()<<" voiced="<<voiced<<std::endl;}
    }
    return ok;
}
}
