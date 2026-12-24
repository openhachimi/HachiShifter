#pragma once
#include "../CommunityDatasetIO.h"
#include "../OttoMaterialIO.h"
#include <juce_cryptography/juce_cryptography.h>
namespace hachi
{
inline bool MainComponent::diagnosticMaterialCycleUi(const juce::File& output)
{
    const auto root=output.getChildFile("wheel-material-"+juce::Uuid().toString());root.getChildFile("wavs").createDirectory();bool ok=true;juce::String log,error;
    const auto check=[&](const char* name,bool pass){ok&=pass;log+=juce::String(pass?"PASS ":"FAIL ")+name+"\n";std::cout<<name<<"="<<pass<<std::endl;};
    const auto done=[&]{dismissMaterialPronunciationInput();materialPopupParentForTest=nullptr;return root.getChildFile("wheel-material-ui.txt").replaceWithText(log)&&ok;};
    check("isolated_settings_required",preferences&&juce::SystemStats::getEnvironmentVariable("HACHI_TEST_SETTINGS_DIR",{}).isNotEmpty());
#if !JUCE_WINDOWS
    check("bounded_windows_message_pump_required",false);return done();
#else
    if(!ok)return done();stopTimer();audio.stop();pianoRoll.setReadsVoicebankInBackground(false);setSize(1320,850);
    const auto pump=[&]{MSG m{};int count=0;while(count++<64&&PeekMessageW(&m,nullptr,0,0,PM_REMOVE)){if(m.message==WM_QUIT)return false;TranslateMessage(&m);DispatchMessageW(&m);}project.dispatchPendingMessages();return true;};
    const auto wait=[&](const std::function<bool()>& ready,int timeoutMs=15000){const auto end=juce::Time::getMillisecondCounterHiRes()+timeoutMs;while(!ready()&&juce::Time::getMillisecondCounterHiRes()<end){if(!pump())return false;juce::Thread::sleep(2);}pump();return ready();};
    const auto wave=[&](const char* name,double hz)
    {auto file=root.getChildFile(juce::String("wavs/")+name+".wav");auto stream=file.createOutputStream();juce::WavAudioFormat format;std::unique_ptr<juce::AudioFormatWriter> w(stream?format.createWriterFor(stream.release(),44100,1,16,{},0):nullptr);juce::AudioBuffer<float> pcm(1,44100);
        const auto depth=juce::String(name)=="long"?35.:juce::String(name)=="middle"?-65.:5.;double phase=0;
        for(int i=0;i<44100;++i){const auto cents=depth*std::sin(juce::MathConstants<double>::twoPi*.8*i/44100.);phase+=juce::MathConstants<double>::twoPi*hz*std::exp2(cents/1200.)/44100.;pcm.setSample(0,i,float(.1*std::sin(phase)));}
        return w&&w->writeFromAudioSampleBuffer(pcm,0,44100);};
    check("self_owned_distinct_known_signal_sources",wave("tiny",220)&&wave("long",246.94165)&&wave("middle",261.62557));
    const auto dictionary=root.getChildFile("dictionary.json"),csv=root.getChildFile("transcriptions.csv");
    dictionary.replaceWithText(R"({"syllables":{"ka":["k","a"]},"vowels":["a"],"consonants":["k"],"special":["SP","AP","EP","GS","cl"]})");
    csv.replaceWithText("name,ph_seq,ph_dur,ph_num,note_seq,note_dur,note_slur\ntiny,k a SP,0.1 0.0357 0.8643,2 1,A3 A3 A3,0.1 0.0357 0.8643,0 0 0\nlong,k a SP,0.1 0.7 0.2,2 1,B3 B3 B3,0.1 0.7 0.2,0 0 0\nmiddle,k a SP,0.1 0.35 0.55,2 1,C4 C4 C4,0.1 0.35 0.55,0 0 0\n");
    CommunityDatasetIO::Dataset ds;CommunityDatasetIO::Dictionary dict;CommunityDatasetIO::Plan import;CommunityDatasetIO::Report ir;CommunityDatasetIO::Options io;io.confirmNucleusAsAlignmentAndConsonant=true;io.specials=CommunityDatasetIO::Specials::preserveDeclaredEvents;
    const bool published=CommunityDatasetIO::read(root,ds,ir)&&CommunityDatasetIO::readDictionary(dictionary,dict,ir)&&CommunityDatasetIO::planImport(ds,dict,{},io,import,ir)&&CommunityDatasetIO::publish(import,ir);
    check("real_native_import_authority",published);if(!published)return done();
    auto catalogue=MaterialPronunciationCatalog::index({{root,UtauMode::classic}});check("catalogue_native_rows",catalogue.ok()&&catalogue.entries.size()>=3);if(!ok)return done();
    ProjectData seed;TrackData track;track.id="wheel-track";track.trackType=TrackType::hachi;track.pitchAlgorithm=PitchAlgorithm::world;track.nativeNsfAudio=true;ClipData clip;clip.id="score";clip.sourceFile=root.getChildFile("input.ustx");clip.startSeconds=.25;clip.durationSeconds=.75;NoteData note;note.id="wheel-note";note.label="ka";note.durationSeconds=.75;note.midiNote=72;note.sourceMidiCenter=72;note.nativeScoreMaterialAligned=true;note.contour={{0,0,0,true},{.75,0,0,true}};clip.notes={note};track.clips={clip};seed.tracks={track};project.resetDocument(seed);selectedTrackId=track.id;selectedNoteId=note.id;pianoRoll.setFocusedTrack(track.id);pianoRoll.setFocusedClip(clip.id);
    // Prime the existing Model source-analysis cache using known synthetic sine
    // facts. No NN is requested or falsely reported as measured inference.
    for(const auto* name:{"long","middle","tiny"})
    {
        const auto found=std::find_if(catalogue.entries.begin(),catalogue.entries.end(),[&](const auto& e){return e.audio.getFileNameWithoutExtension()==name&&e.alias=="ka";});if(found==catalogue.entries.end()){check("exact_fixture_alias",false);return done();}
        MaterialPronunciationCatalog::Entry current;std::vector<SampleRegionSetting> rows;if(!MaterialPronunciationCatalog::resolve(*found,current,error,&rows)){check("fixture_resolve",false);return done();}
        ProjectModel::MaterialSourceChoice c{note.id,current.audio,std::make_shared<const std::vector<SampleRegionSetting>>(rows),current.audioId,current.regionId,current.alias,true};
        const auto report=project.replaceNotesMaterialSources({c},project.revisionNumber(),error);check("prime_source_binding",!report.rejected);if(report.rejected)return done();
        // Analytic F0 of the modulated sine fixture above (not NN output).
        const auto nameString=juce::String(name);const float centre=nameString=="long"?59.f:nameString=="middle"?60.f:57.f;
        const auto depth=nameString=="long"?35.:nameString=="middle"?-65.:5.;
        NoteData facts;facts.startSeconds=0;facts.durationSeconds=1;facts.midiNote=facts.sourceMidiCenter=centre;
        for(int i=0;i<=200;++i){const auto cents=float(depth*std::sin(juce::MathConstants<double>::twoPi*.8*i*.005));facts.contour.push_back({i*.005,cents,cents,true});}
        for(const auto& ticket:report.tickets)check("prime_guarded_synthetic_facts",project.completeMaterialSourceAnalysis(ticket,{facts},error));
    }
    // Finish the reset/priming track-interface notifications before a real
    // pointer gesture. They are UI dismissals, not source transactions.
    pump();pianoRoll.setFocusedTrack(track.id);pianoRoll.setFocusedClip(clip.id);
    pianoRoll.diagnosticRefresh();juce::Rectangle<float> hit;for(std::size_t i=0;i<pianoRoll.diagnosticHitCount();++i)if(pianoRoll.diagnosticHitNoteId(i)==note.id)hit=pianoRoll.diagnosticHitNominalBounds(i);
    int wheelCallbacks=0,lastStep=0;const auto realCycle=pianoRoll.onCycleMaterialSource;pianoRoll.onCycleMaterialSource=[&](const auto& id,int step){if(id==note.id){++wheelCallbacks;lastStep=step;}};
    const auto event=[&](juce::ModifierKeys modifiers,juce::Point<float> point){return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(),point,modifiers,0,0,0,0,0,&pianoRoll,&pianoRoll,juce::Time::getCurrentTime(),point,juce::Time::getCurrentTime(),0,false);};
    juce::MouseWheelDetails wheel{};wheel.deltaY=-.1f;
    check("Alt_wheel_real_hit_dispatches_single_note",!hit.isEmpty()&&pianoRoll.handleMaterialSampleWheel(event(juce::ModifierKeys(juce::ModifierKeys::altModifier),hit.getCentre()),wheel)&&wheelCallbacks==1&&lastStep==1);
    check("normal_zoom_scroll_gestures_not_stolen",!pianoRoll.handleMaterialSampleWheel(event({},hit.getCentre()),wheel)&&!pianoRoll.handleMaterialSampleWheel(event(juce::ModifierKeys(juce::ModifierKeys::ctrlModifier|juce::ModifierKeys::altModifier),hit.getCentre()),wheel));
    check("empty_area_wheel_not_stolen",!pianoRoll.handleMaterialSampleWheel(event(juce::ModifierKeys(juce::ModifierKeys::altModifier),{-500,-500}),wheel));
    pianoRoll.onCycleMaterialSource=realCycle;
    materialCatalogRootsForTest=std::vector<MaterialPronunciationCatalog::Root>{{root,UtauMode::classic}};materialRecommendationBuildCount=materialCycleCommitCount=0;dismissMaterialPronunciationInput();
    const auto beforeUiDismiss=project.contentFingerprint();
    cycleMaterialSource(note.id,1);finishMaterialPronunciationInput(true);
    check("pre_ready_accepted_UI_dismiss_is_not_a_Model_commit",materialCycleCommitCount==0&&project.contentFingerprint()==beforeUiDismiss&&!materialInputSession);
    materialRecommendationBuildCount=0;
    const auto sourceName=[&]{for(const auto& t:project.snapshot().tracks)for(const auto& c:t.clips)for(const auto& n:c.notes)if(n.id==note.id){for(const auto& p:c.parts)if(p.id==n.clipPartId)return p.sourceFile.getFileNameWithoutExtension();return c.sourceFile.getFileNameWithoutExtension();}return juce::String{};};
    const auto trace=[&](const char* phase){const auto line=juce::String(phase)+" source="+sourceName()+" builds="+juce::String(materialRecommendationBuildCount)+" commits="+juce::String(materialCycleCommitCount)+" fingerprint="+juce::String(project.contentFingerprint())+"\n";log+=line;std::cout<<line<<std::endl;};
    trace("before_first_cycle");
    cycleMaterialSource(note.id,1);const auto firstReady=wait([&]{return materialCycleCommitCount==1;});trace("after_first_cycle");check("first_wheel_commits_recommended_long_source",firstReady&&sourceName()=="long");
    check("first_wheel_does_not_show_picker_popup",materialPronunciationPopup.getComponent()==nullptr);
    cycleMaterialSource(note.id,1);const auto secondReady=wait([&]{return materialCycleCommitCount==2;});trace("after_second_cycle");check("second_wheel_continues_order_not_restart",secondReady&&sourceName()=="middle");
    check("own_revision_analysis_keeps_one_recommendation_snapshot",materialRecommendationBuildCount==1);
    trace("before_single_undo");const auto undone=project.undo();trace("after_single_undo");check("one_successful_cycle_one_model_undo",undone&&sourceName()=="long");
    dismissMaterialPronunciationInput();const auto queuedBefore=materialCycleCommitCount;
    trace("before_two_queued_notches");cycleMaterialSource(note.id,1);cycleMaterialSource(note.id,1);
    const auto queuedReady=wait([&]{return materialCycleCommitCount==queuedBefore+1;});trace("after_two_queued_notches");
    check("two_pre_ready_notches_one_real_commit_not_two_phantom_undos",queuedReady&&sourceName()=="tiny"&&materialCycleCommitCount==queuedBefore+1);
    const auto queuedUndo=project.undo();trace("after_queued_single_undo");check("queued_cycle_one_undo_restores_prior_source",queuedUndo&&sourceName()=="long");
    const auto before=sourceName();cycleMaterialSource(note.id,1);project.transposeNotes({note.id},1);wait([&]{return !materialInputSession;});
    check("stale_worker_cannot_replace_source",sourceName()==before);
    dismissMaterialPronunciationInput();materialCatalogRootsForTest=std::vector<MaterialPronunciationCatalog::Root>{};const auto fingerprint=project.contentFingerprint();cycleMaterialSource(note.id,1);wait([&]{return !materialInputSession;});
    check("no_registered_material_is_optional_no_modal_or_mutation",project.contentFingerprint()==fingerprint&&materialPronunciationPopup.getComponent()==nullptr);

    // Exercise the actual ranked picker callback, not just Model replacement.
    // A dropped replaceNotesMaterialSources call left the default report accepted,
    // so all Model-only smoke suites passed while the UI never changed a source.
    // Same peerless embedding seam as MainMaterialPickerScopeSmoke: functional
    // asynchronous tests must not depend on which desktop window has focus.
    // This exercises real widgets/callbacks, not physical foreground mouse input.
    juce::Component pickerHost;pickerHost.setSize(1320,850);pickerHost.setVisible(true);materialPopupParentForTest=&pickerHost;
    materialCatalogRootsForTest=std::vector<MaterialPronunciationCatalog::Root>{{root,UtauMode::classic}};
    project.setTrackPitchAlgorithm(track.id,PitchAlgorithm::mld5);pump();
    const auto selectedState=[&]()->std::optional<NoteData>{const auto data=project.snapshot();for(const auto& t:data.tracks)for(const auto& p:t.clips)for(const auto& n:p.notes)if(n.id==note.id)return n;return {};};
    const auto lineSamples=[&]{std::vector<float> values;for(int i=1;i<20;++i)if(const auto pitch=pianoRoll.diagnosticPitchLineAt(note.id,.25+.75*i/20.))values.push_back(*pitch);return values;};
    const auto pickRecording=[&](const char* name){
        dismissMaterialPronunciationInput();showMaterialPronunciationInput(MaterialInputAction::replace,note.id,"ka");
        if(!wait([&]{return diagnosticMaterialPickerReady()||!materialInputSession;}))return false;
        auto* picker=diagnosticMaterialPicker();if(!picker)return false;
        for(int i=0;i<picker->diagnosticCandidateCount();++i)if(const auto c=picker->diagnosticCandidate(i);c&&c->audio.getFileNameWithoutExtension()==name){
            picker->diagnosticSelect(i);picker->diagnosticCommit();
            const auto finished=wait([&]{return !materialInputSession;});
            check("known_source_click_completes",finished);
            return finished;
        }
        return false;
    };
    check("ranked_picker_baseline_uses_distinct_tiny_recording",pickRecording("tiny")&&sourceName()=="tiny");
    const auto beforePickerSource=sourceName();const auto beforePickerNote=selectedState();
    const auto beforePickerRevision=project.revisionNumber();
    const auto firstClick=pickRecording("long");const auto afterLong=selectedState();
    check("ranked_picker_click_applies_exact_selected_recording",firstClick&&sourceName()=="long"&&afterLong&&beforePickerNote&&afterLong->materialAudioId!=beforePickerNote->materialAudioId);
    check("ranked_picker_click_is_one_Model_transaction",project.revisionNumber()==beforePickerRevision+1);
    check("ranked_picker_click_clears_old_absolute_curve_and_maps_new_facts",afterLong&&afterLong->sourcePitchMeasured&&afterLong->nativeSourceTrendTranspose&&afterLong->pitchControlPoints.empty()&&!afterLong->nativePitchHandlesPlaced);
    const auto longLine=lineSamples();
    check("ranked_picker_first_current_audio_ready",wait([&]{return audio.hasCurrentRenderedAudio();}));
    const auto longWav=root.getChildFile("picker-long-mld5.wav");check("ranked_picker_first_live_audio_export",audio.exportWav(longWav,error));
    const auto secondClick=pickRecording("middle");const auto afterMiddle=selectedState();
    check("ranked_picker_second_click_changes_again_not_default_report",secondClick&&sourceName()=="middle"&&afterLong&&afterMiddle&&afterLong->materialAudioId!=afterMiddle->materialAudioId);
    check("ranked_picker_two_clicks_are_two_transactions",project.revisionNumber()==beforePickerRevision+2);
    const auto middleLine=lineSamples();float maximumPitchDelta=0;
    if(longLine.size()==middleLine.size())for(std::size_t i=0;i<longLine.size();++i)maximumPitchDelta=std::max(maximumPitchDelta,std::abs(longLine[i]-middleLine[i]));
    check("ranked_picker_visible_pitch_line_changes_with_new_source",longLine.size()==19&&middleLine.size()==19&&maximumPitchDelta>.05f);
    check("ranked_picker_second_current_audio_ready",wait([&]{return audio.hasCurrentRenderedAudio();}));
    const auto middleWav=root.getChildFile("picker-middle-mld5.wav");check("ranked_picker_second_live_audio_export",audio.exportWav(middleWav,error));
    check("ranked_picker_live_audio_bytes_change",longWav.getSize()>1000&&middleWav.getSize()>1000&&juce::SHA256(longWav).toHexString()!=juce::SHA256(middleWav).toHexString());
    check("ranked_picker_preserves_score_midi_duration_and_lyric",beforePickerNote&&afterMiddle&&beforePickerNote->midiNote==afterMiddle->midiNote&&beforePickerNote->durationSeconds==afterMiddle->durationSeconds&&beforePickerNote->startSeconds==afterMiddle->startSeconds&&beforePickerNote->label==afterMiddle->label);
    check("ranked_picker_undo_restores_first_recording",project.undo()&&sourceName()=="long");pump();
    check("ranked_picker_second_undo_restores_pre_picker_source",project.undo()&&sourceName()==beforePickerSource);pump();

    // Optional read-only input: repeat the same UI callback on a real CVVC score.
    // Only in-memory copies and output snapshots are changed; no input is saved.
    const juce::File realInput(juce::SystemStats::getEnvironmentVariable("HACHI_CYCLE_REAL_PROJECT",{}));
    const juce::File realRoot(juce::SystemStats::getEnvironmentVariable("HACHI_CYCLE_REAL_ROOT",{}));
    if(realInput.existsAsFile()&&realRoot.isDirectory())
    {
        dismissMaterialPronunciationInput();const auto inputSHA=juce::SHA256(realInput).toHexString();
        ProjectModel loaded;const bool read=loaded.load(realInput,error);check("real_CVVC_input_loads",read);
        if(read)
        {
            auto real=loaded.snapshot();juce::String target,trackId,parentId;std::set<juce::String> measuredFiles;
            for(auto& t:real.tracks){t.pitchAlgorithm=PitchAlgorithm::mld5;for(auto& p:t.clips){
                const auto take=[&](ClipData& owner){
                    // Older projects can contain absolute paths to the original
                    // bank. Use a relocated QA copy only when bytes match.
                    const auto candidate=realRoot.getChildFile("wavs").getChildFile(owner.sourceFile.getFileName());
                    if(owner.sourceFile!=candidate&&owner.sourceFile.existsAsFile()&&candidate.existsAsFile()
                        &&candidate.hasIdenticalContentTo(owner.sourceFile))owner.sourceFile=candidate;
                    if(owner.nativeSourcePitchComplete&&!owner.nativeSourcePitchPending&&owner.nativeSourcePitch&&owner.nativeSourcePitch->size()>1)measuredFiles.insert(owner.sourceFile.getFullPathName());};
                if(p.parts.empty())take(p);else for(auto& child:p.parts)take(child);
                for(const auto& n:p.notes)if(target.isEmpty()&&n.label=="ba"&&n.durationSeconds>.4){target=n.id;trackId=t.id;parentId=p.id;}
            }}
            check("real_CVVC_ba_and_measured_sources_exist",target.isNotEmpty()&&!measuredFiles.empty());
            if(target.isNotEmpty())
            {
                materialCatalogRootsForTest=std::vector<MaterialPronunciationCatalog::Root>{{realRoot,UtauMode::classic}};
                const auto realCatalogue=MaterialPronunciationCatalog::index({{realRoot,UtauMode::classic}});
                project.resetDocument(real);selectedTrackId=trackId;selectedNoteId=target;pianoRoll.setFocusedTrack(trackId);pianoRoll.setFocusedClip(parentId);pianoRoll.setSelectedNoteIds({target});pump();
                const auto current=[&]()->NoteData{const auto d=project.snapshot();for(const auto& t:d.tracks)for(const auto& p:t.clips)for(const auto& n:p.notes)if(n.id==target)return n;return {};};
                const auto absoluteStart=[&](){const auto d=project.snapshot();for(const auto& t:d.tracks)for(const auto& p:t.clips)for(const auto& n:p.notes)if(n.id==target)return p.startSeconds+n.startSeconds;return -1.;};
                const auto sourcePath=[&](){const auto d=project.snapshot();for(const auto& t:d.tracks)for(const auto& p:t.clips)for(const auto& n:p.notes)if(n.id==target){if(p.parts.empty())return p.sourceFile;for(const auto& child:p.parts)if(child.id==n.clipPartId)return child.sourceFile;}return juce::File{};};
                const auto line=[&](){std::vector<float> v;const auto d=project.snapshot();for(const auto& t:d.tracks)for(const auto& p:t.clips)for(const auto& n:p.notes)if(n.id==target)for(int i=1;i<20;++i)if(const auto y=pianoRoll.diagnosticPitchLineAt(target,p.startSeconds+n.startSeconds+n.durationSeconds*i/20.))v.push_back(*y);return v;};
                const bool authored=current().pitchUserAuthored;
                for(int pass=authored?-1:0;pass<2;++pass)
                {
                    if(authored&&pass==0){
                        // Exercise both contracts on the same phrase without
                        // touching the loaded file or the artist's saved edits.
                        auto unedited=real;
                        for(auto& t:unedited.tracks)for(auto& c:t.clips)for(auto& n:c.notes)if(n.id==target){
                            n.pitchUserAuthored=false;n.pitchControlPoints.clear();n.nativePitchHandlesPlaced=false;
                            n.pitchSupportAuthored=false;for(auto& p:n.contour)p.hasManualTarget=false;
                        }
                        project.resetDocument(std::move(unedited));selectedTrackId=trackId;selectedNoteId=target;
                        pianoRoll.setFocusedTrack(trackId);pianoRoll.setFocusedClip(parentId);pianoRoll.setSelectedNoteIds({target});pump();
                    }
                    const auto beforeNote=current();const auto beforeStart=absoluteStart();const auto beforeLine=line();const auto revisionBefore=project.revisionNumber();
                    showMaterialPronunciationInput(MaterialInputAction::replace,target,"ba");
                    const bool ready=wait([&]{return diagnosticMaterialPickerReady()||!materialInputSession;},120000);
                    auto* picker=diagnosticMaterialPicker();std::optional<MaterialPronunciationCandidate> chosen;
                    if(ready&&picker)for(int page=0;page<100&&!chosen;++page){
                        for(int row=0;row<picker->diagnosticCandidateCount();++row)if(const auto c=picker->diagnosticCandidate(row);c&&c->audioId!=beforeNote.materialAudioId&&measuredFiles.count(c->audio.getFullPathName())){
                            // Prefer complete-CV rows, not context-only vowel variants.
                            const auto entry=std::find_if(realCatalogue.entries.begin(),realCatalogue.entries.end(),[&](const auto& e){return e.audioId==c->audioId&&e.regionId==c->regionId;});
                            if(entry==realCatalogue.entries.end()||entry->row.alignmentSeconds<=entry->row.regionStartSeconds)continue;
                            chosen=*c;picker->diagnosticSelect(row);break;
                        }
                        if(!chosen){const auto pageBefore=picker->diagnosticPage();picker->diagnosticNextPage();if(picker->diagnosticPage()==pageBefore)break;}
                    }
                    if(!chosen)log+="real_picker_no_choice pass="+juce::String(pass)+" ready="+juce::String(ready?1:0)+" hasPicker="+juce::String(picker?1:0)+" currentLabel="+beforeNote.label+" measured="+juce::String(int(measuredFiles.size()))+"\n";
                    check("real_CVVC_different_complete_CV_candidate_exists",chosen.has_value());if(!chosen)break;
                    picker->diagnosticCommit();const bool finished=wait([&]{return !materialInputSession;},120000);
                    const auto committed=current();const auto commitRevision=project.revisionNumber();
                    const bool delivered=wait([&]{return pendingNativeAnalyses==0&&project.pendingMaterialSourceAnalyses().empty();},120000);
                    pump();pianoRoll.diagnosticRefresh();const auto afterNote=current();const auto afterLine=line();
                    log+="authored="+juce::String(int(beforeNote.pitchUserAuthored))+" aligned="+juce::String(int(beforeNote.nativeScoreMaterialAligned))+" delivery="+juce::String(int(delivered))+" trend="+juce::String(int(afterNote.nativeSourceTrendTranspose))+" measured="+juce::String(int(afterNote.sourcePitchMeasured))+" controls="+juce::String(int(afterNote.pitchControlPoints.size()))+" handles="+juce::String(int(afterNote.nativePitchHandlesPlaced))+" lines="+juce::String(int(beforeLine.size()))+"/"+juce::String(int(afterLine.size()))+"\n";
                    log+="real_picker_pass="+juce::String(pass)+" requested="+chosen->audioId+" actual="+afterNote.materialAudioId+" file="+sourcePath().getFullPathName()+"\n";
                    check("real_CVVC_picker_commits_exact_chosen_source",finished&&committed.materialAudioId==chosen->audioId&&committed.materialRegionId==chosen->regionId&&commitRevision==revisionBefore+1
                        &&delivered&&afterNote.materialAudioId==chosen->audioId&&afterNote.materialRegionId==chosen->regionId&&sourcePath()==chosen->audio);
                    float delta=0;if(beforeLine.size()==afterLine.size())for(std::size_t i=0;i<beforeLine.size();++i)delta=std::max(delta,std::abs(beforeLine[i]-afterLine[i]));
                    log+="pitch_difference_semitones="+juce::String(delta,8)+"\n";
                    if(pass<0){
                        check("real_CVVC_authored_target_retained",beforeNote.pitchUserAuthored&&afterNote.pitchUserAuthored
                            &&afterNote.nativePitchHandlesPlaced&&!afterNote.pitchControlPoints.empty()&&afterNote.sourcePitchMeasured);
                        check("real_CVVC_authored_line_preserved",beforeLine.size()==19&&afterLine.size()==19&&delta<=.001f);
                    }else{
                        check("real_CVVC_new_pitch_facts_replace_old_absolute_curve",afterNote.nativeSourceTrendTranspose&&afterNote.pitchControlPoints.empty()&&!afterNote.nativePitchHandlesPlaced&&afterNote.sourcePitchMeasured);
                        check("real_CVVC_displayed_pitch_changes",beforeLine.size()==19&&afterLine.size()==19&&delta>.001f);
                    }
                    log+="real_score beforeMidi="+juce::String(beforeNote.midiNote,9)+" afterMidi="+juce::String(afterNote.midiNote,9)+" beforeStart="+juce::String(beforeStart,12)+" afterStart="+juce::String(absoluteStart(),12)+" beforeDuration="+juce::String(beforeNote.durationSeconds,12)+" afterDuration="+juce::String(afterNote.durationSeconds,12)+" beforeLabel="+beforeNote.label+" afterLabel="+afterNote.label+"\n";
                    check("real_CVVC_score_identity_unchanged",afterNote.midiNote==beforeNote.midiNote&&std::abs(afterNote.durationSeconds-beforeNote.durationSeconds)<1.e-8&&std::abs(absoluteStart()-beforeStart)<1.e-8&&afterNote.label==beforeNote.label);
                    check("real_CVVC_result_snapshot_saved",project.save(root.getChildFile("real-picker-pass-"+juce::String(pass)+".hjpx"),error));
                }
            }
        }
        check("real_CVVC_input_bytes_unchanged",juce::SHA256(realInput).toHexString()==inputSHA);
    }
    return done();
#endif
}
}
