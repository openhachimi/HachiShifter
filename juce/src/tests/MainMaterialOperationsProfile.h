#pragma once
// Included by MainAutoMaterialSelection.cpp: real Main import/panel/analysis,
// no alternate selector, synthetic acoustic facts, or writes to the input bank.
#include <juce_cryptography/juce_cryptography.h>
#include <iostream>

namespace hachi
{
void MainComponent::diagnosticMaterialOperationsProfile(const juce::File& bank,const juce::File& output,std::function<void(bool)> finished)
{
    struct Run final : juce::Timer,std::enable_shared_from_this<Run>
    {
        std::shared_ptr<Run> self;std::function<void()> tick,cleanup,verify;
        std::function<void(bool)> done;std::unique_ptr<juce::PropertiesFile> savedPreferences;
        juce::File root,bank;MaterialPronunciationCatalog::Entry entry;
        std::map<juce::String,juce::String> hashes;std::map<juce::String,juce::String> adoptedSources;
        std::atomic<bool> cancelled{false};juce::String log,phase,lastTrace;bool ok=true,verifying=false;
        int stage=0,quiet=0,beats=0;double phaseStart=0,lastBeat=0,maxGap=0,deadline=0;
        void check(const juce::String& name,bool pass){ok&=pass;log+=name+"="+(pass?"PASS":"FAIL")+"\n";}
        void begin(const juce::String& name)
        {phase=name;phaseStart=lastBeat=juce::Time::getMillisecondCounterHiRes();maxGap=0;beats=0;quiet=0;}
        void timerCallback() override
        {
            const auto keep=shared_from_this();const auto now=juce::Time::getMillisecondCounterHiRes();
            maxGap=std::max(maxGap,now-lastBeat);lastBeat=now;++beats;if(tick)tick();
        }
        void finish()
        {
            const auto keep=shared_from_this();stopTimer();cancelled=true;tick={};verify={};
            if(cleanup)cleanup();cleanup={};log+="overall="+juce::String(ok?"PASS":"FAIL")+"\n";
            const auto written=root.getChildFile("material-operations-profile.txt").replaceWithText(log);
            std::cout<<"material_operations_profile="<<(ok&&written)<<"|output="<<root.getFullPathName()<<std::endl;
            if(!ok)std::cerr<<log<<std::endl;auto callback=std::move(done);self.reset();if(callback)callback(ok&&written);
        }
    };
    if(!bank.isDirectory()||output==bank||output.isAChildOf(bank))
    {std::cerr<<"Profile requires an existing read-only BANK and OUT outside BANK"<<std::endl;if(finished)finished(false);return;}
    auto run=std::make_shared<Run>();run->self=run;run->done=std::move(finished);run->bank=bank;
    run->root=output.getChildFile("material-operations-"+juce::Uuid().toString());
    if(run->root.createDirectory().failed()){run->check("own_output_directory",false);run->finish();return;}
    run->log="bank="+bank.getFullPathName()+"\nsource_policy=full-file SHA before/after; input bank never written\n"
        "measurement=real Main methods and 25ms MessageManager heartbeat; not physical mouse/paint or full synthesis completion\n"
        "analysis_policy=installed model configuration, real AnalysisService/cache only; no synthetic acoustic priming\n"
        "score_labels=de shi\n"
        "known_remaining_cost=Main UI syncAudio -> AudioEngine::syncProject/rebuildLoadedClips remains synchronous\n";
    // Isolate registration/preferences, retaining all real installed model paths.
    assetManager.reset();run->savedPreferences=std::move(preferences);
    juce::PropertiesFile::Options options;options.applicationName="material-operations-profile";options.storageFormat=juce::PropertiesFile::storeAsXML;
    preferences=std::make_unique<juce::PropertiesFile>(run->root.getChildFile("settings.xml"),options);
    if(run->savedPreferences)preferences->addAllPropertiesFrom(*run->savedPreferences);
    preferences->setValue("assets.materialFolders",juce::String{});
    juce::Component::SafePointer<MainComponent> safe(this);
    run->cleanup=[safe,run]
    {
        if(!safe)return;safe->materialOperationsProfiling=false;safe->cancelAutomaticMaterialSelection();
        safe->assetManager.reset();safe->preferences=std::move(run->savedPreferences);
    };
    materialOperationsProfiling=true;materialProfileSyncMaxMs=materialProfileSyncTotalMs=0;materialProfileSyncCalls=0;
    const auto resetMeter=[safe,run](const juce::String& phase)
    {if(safe){safe->materialProfileSyncMaxMs=safe->materialProfileSyncTotalMs=0;safe->materialProfileSyncCalls=0;}run->begin(phase);};
    const auto recordMeter=[safe,run]
    {
        const auto now=juce::Time::getMillisecondCounterHiRes();
        run->maxGap=std::max(run->maxGap,now-run->lastBeat);
        run->log+=run->phase+"_elapsed_ms="+juce::String(now-run->phaseStart,3)+"\n"
            +run->phase+"_heartbeat_count="+juce::String(run->beats)+"\n"
            +run->phase+"_max_25ms_callback_gap_ms="+juce::String(run->maxGap,3)+"\n";
        if(safe)run->log+=run->phase+"_syncAudio_calls="+juce::String(safe->materialProfileSyncCalls)+"\n"
            +run->phase+"_syncAudio_max_ms="+juce::String(safe->materialProfileSyncMaxMs,3)+"\n"
            +run->phase+"_syncAudio_total_ms="+juce::String(safe->materialProfileSyncTotalMs,3)+"\n";
    };
    run->verify=[safe,run,resetMeter,recordMeter]
    {
        if(run->verifying)return;run->verifying=true;resetMeter("final_integrity");
        if(!safe){run->check("Main_lifetime",false);run->finish();return;}
        const auto executor=safe->ownedAnnotationExecutor();
        executor([safe,run,recordMeter]
        {
            juce::Array<juce::File> files;run->bank.findChildFiles(files,juce::File::findFiles,true);
            bool unchanged=std::size_t(files.size())==run->hashes.size(),bindings=true;juce::String details;
            for(const auto& file:files)
            {
                if(run->cancelled)return;const auto path=file.getFullPathName();const auto hash=juce::SHA256(file).toHexString();
                const auto before=run->hashes.find(path);unchanged&=before!=run->hashes.end()&&before->second==hash;
                const auto adopted=run->adoptedSources.find(path);
                if(adopted!=run->adoptedSources.end())
                {bindings&=adopted->second.isEmpty()||adopted->second==hash;details+="adopted_source="+path+"|fullSHA="+hash+"|modelSHA="+adopted->second+"\n";}
            }
            for(const auto& [path,hash]:run->adoptedSources)bindings&=run->hashes.count(path)!=0;
            juce::MessageManager::callAsync([safe,run,recordMeter,unchanged,bindings,details]
            {if(!safe){run->check("Main_lifetime",false);run->finish();return;}recordMeter();run->log+=details;
                run->check("all_BANK_file_names_and_full_bytes_unchanged",unchanged);run->check("adopted_source_complete_SHA_matches_BANK",bindings);run->finish();});
        });
    };
    run->deadline=juce::Time::getMillisecondCounterHiRes()+20*60*1000.0;
    run->tick=[safe,run,resetMeter,recordMeter]
    {
        if(!safe){run->check("Main_lifetime",false);run->finish();return;}
        if(run->verifying)return;
        const auto now=juce::Time::getMillisecondCounterHiRes();
        if(now>run->deadline||(run->stage>0&&now-run->phaseStart>5*60*1000.0))
        {
            recordMeter();run->check("bounded_phase_5min_total_20min",false);
            run->log+="timeout_phase="+run->phase+"\ntimeout_UI_status="+safe->statusLabel.getText()
                +"\ntimeout_pending_native="+juce::String(safe->pendingNativeAnalyses)+"\ntimeout_analysis_name="+safe->nativeAnalysisName
                +"\ntimeout_analysis_progress="+juce::String(safe->nativeAnalysisProgress,5)+"\nlast_completed_backend_trace="+safe->lastNativeAnalysisTrace
                +"\nactive_inference_has_no_cooperative_cancel_API; final integrity remains queued on owned executor\n";
            run->root.getChildFile("timeout-checkpoint.txt").replaceWithText(run->log);run->verify();return;
        }
        if(safe->lastNativeAnalysisTrace.isNotEmpty()&&safe->lastNativeAnalysisTrace!=run->lastTrace)
        {run->lastTrace=safe->lastNativeAnalysisTrace;run->log+="observed_analysis_trace_begin\n"+run->lastTrace+"\nobserved_analysis_trace_end\n";}
        if(run->stage==0)return; // worker inventory/catalogue preparation
        if(run->stage==1)
        {
            if(safe->selectedClipId.isEmpty()||safe->pendingNativeAnalyses>0){run->quiet=0;return;}
            if(++run->quiet<8)return; // include post-analysis change/sync and at least 8 UI heartbeat frames
            recordMeter();const auto data=safe->project.snapshot();bool imported=false,measured=false;
            for(const auto& t:data.tracks)for(const auto& c:t.clips)if(c.id==safe->selectedClipId)
            {imported=c.sourceFile==run->entry.audio&&!c.notes.empty();measured=c.nativeSourcePitchComplete&&bool(c.nativeSourcePitch);
                run->adoptedSources[c.sourceFile.getFullPathName()]=juce::String{};}
            run->check("real_pronunciation_imported",imported);run->check("import_actual_analysis_completed",measured&&!run->lastTrace.isEmpty());
            run->check("import_actual_GAME_plus_FCPE_not_silent_fallback",run->lastTrace.contains("\nactive=GAME+FCPE\n"));
            run->check("import_all_pending_tasks_completed",safe->pendingNativeAnalyses==0&&safe->nativeAnalysisTasks.empty());
            if(!run->ok){run->verify();return;}
            resetMeter("auto_preview");
            ProjectData score;TrackData track;track.id="profile-native";track.trackType=TrackType::hachi;
            track.pitchAlgorithm=PitchAlgorithm::nsfHifigan;track.nativeNsfAudio=true;track.normalizeVolume=false;
            ClipData clip;clip.id="profile-score";clip.durationSeconds=.8;
            for(int i=0;i<2;++i){NoteData n;n.id="profile-note-"+juce::String(i);n.label=i==0?"de":"shi";
                n.startSeconds=i*.4;n.durationSeconds=.4;n.midiNote=60.f+i*2;clip.notes.push_back(n);}
            track.clips.push_back(clip);score.tracks.push_back(track);safe->project.resetDocument(std::move(score));
            safe->selectedTrackId=track.id;safe->selectedClipId=clip.id;safe->selectedNoteId.clear();
            safe->project.dispatchPendingMessages();safe->pianoRoll.setFocusedTrack(track.id);safe->pianoRoll.setFocusedClip(clip.id);
            safe->pianoRoll.setSelectedNoteIds({});safe->pianoRoll.refreshFromModel();
            safe->ensureAssetManager();juce::String error;
            if(!safe->assetManager||!safe->assetManager->registerMaterialRoot(run->bank,error))
            {run->log+="registration_error="+error+"\n";run->check("isolated_explicit_root_registration",false);run->verify();return;}
            const auto dispatch=juce::Time::getMillisecondCounterHiRes();safe->showAutomaticMaterialSelection({},true);
            const auto state=safe->autoMaterialSelectionState;
            if(!state||!state->panel){run->check("real_auto_panel_opened",false);run->verify();return;}
            state->panel->selectFolder(run->bank);
            run->log+="auto_preview_dispatch_ms="+juce::String(juce::Time::getMillisecondCounterHiRes()-dispatch,3)+"\n";run->stage=2;
        }
        else if(run->stage==2)
        {
            const auto state=safe->autoMaterialSelectionState;if(!state||state->running)return;
            if(!state->ready||!state->prepared||!state->panel)
            {recordMeter();run->log+="preview_error="+(state?state->lastError:juce::String("missing state"))+"\n";run->check("real_auto_preview_ready",false);run->verify();return;}
            if(++run->quiet<8)return;
            recordMeter();run->log+="auto_planned_main_choices="+juce::String(int(state->prepared->choices.size()))+"\n"
                "auto_planned_bridge_choices="+juce::String(int(state->prepared->bridgeChoices.size()))+"\n";
            resetMeter("auto_apply_analysis_sync");const auto dispatch=juce::Time::getMillisecondCounterHiRes();state->panel->clickApply();
            run->log+="auto_apply_dispatch_ms="+juce::String(juce::Time::getMillisecondCounterHiRes()-dispatch,3)+"\n";run->stage=3;
        }
        else if(run->stage==3)
        {
            const auto state=safe->autoMaterialSelectionState;if(!state||state->running)return;
            if(!state->committed){recordMeter();run->log+="apply_error="+state->lastError+"\n";run->check("automatic_apply_committed",false);run->verify();return;}
            if(safe->pendingNativeAnalyses>0){run->quiet=0;return;}
            if(++run->quiet<8)return;
            recordMeter();const auto data=safe->project.snapshot();int bound=0,bridges=0;bool complete=true;
            for(const auto& t:data.tracks)for(const auto& c:t.clips)
            {
                const auto owner=[&](const ClipData& o){if(o.sourceFile==juce::File{})return;
                    run->adoptedSources[o.sourceFile.getFullPathName()]=o.materialSourceFingerprint;
                    complete&=o.nativeSourcePitchComplete&&bool(o.nativeSourcePitch)&&!o.nativeSourcePitchPending&&!o.materialSourceAnalysisPending;};
                if(c.parts.empty())owner(c);else for(const auto& p:c.parts)owner(p);
                for(const auto& n:c.notes){if(n.id=="profile-note-0"||n.id=="profile-note-1")bound+=n.materialAudioId.isNotEmpty()&&n.materialRegionId.isNotEmpty();
                    else if(n.pronunciationKind==PronunciationKind::transition)++bridges;}
            }
            run->log+="bridgeApplied="+juce::String(bridges)+"\nauto_bound_score_notes="+juce::String(bound)
                +"\nauto_scheduled_tickets="+juce::String(state->scheduledTickets)+"\n";
            run->check("automatic_both_real_score_notes_bound",bound==2);run->check("automatic_real_bridge_applied",bridges>0);
            run->check("automatic_actual_source_analysis_completed",complete&&safe->pendingNativeAnalyses==0&&safe->nativeAnalysisTasks.empty()
                &&safe->project.pendingMaterialSourceAnalyses().empty());
            run->check("publication_gate_released",!safe->communityDatasetImportBlocksProjectEdits());
            run->verify();
        }
    };
    resetMeter("inventory_catalogue");run->startTimer(25);
    const auto config=backend::AnalysisService::configFromProperties(preferences.get());
    ownedAnnotationExecutor()([safe,run,config,resetMeter,recordMeter]
    {
        juce::Array<juce::File> files;run->bank.findChildFiles(files,juce::File::findFiles,true);
        std::map<juce::String,juce::String> hashes;juce::int64 bytes=0;
        for(const auto& file:files){if(run->cancelled)return;hashes.emplace(file.getFullPathName(),juce::SHA256(file).toHexString());bytes+=file.getSize();}
        auto catalog=MaterialPronunciationCatalog::index({{run->bank}},[run]{return run->cancelled.load();});
        MaterialPronunciationCatalog::Entry selected;bool found=false;
        for(const auto& e:catalog.entries)if(e.alias=="de"&&e.row.pronunciationKind==PronunciationKind::normal){selected=e;found=true;break;}
        if(!found)for(const auto& e:catalog.entries)if(e.row.pronunciationKind==PronunciationKind::normal){selected=e;found=true;break;}
        const auto entries=int(catalog.entries.size());const auto error=catalog.errors.joinIntoString("\n");const auto status=backend::AnalysisService::status(config);
        juce::MessageManager::callAsync([safe,run,selected,found,hashes=std::move(hashes),bytes,entries,error,status,resetMeter,recordMeter]()mutable
        {
            if(!safe){run->check("Main_lifetime",false);run->finish();return;}
            run->hashes=std::move(hashes);recordMeter();run->entry=selected;
            run->log+="BANK_files="+juce::String(int(run->hashes.size()))+"\nBANK_bytes="+juce::String(bytes)+"\ncatalogue_entries="+juce::String(entries)
                +"\nconfigured_game="+status.gameModelDirectory.getFullPathName()+"\nconfigured_fcpe="+status.fcpeModelPath.getFullPathName()
                +"\nconfigured_status="+backend::AnalysisService::backendText(status)+"\n";
            run->check("real_library_catalogue_readable",found&&error.isEmpty());if(!run->ok){run->log+=error+"\n";run->verify();return;}
            ProjectData empty;safe->project.resetDocument(std::move(empty));safe->selectedTrackId.clear();safe->selectedClipId.clear();safe->selectedNoteId.clear();
            safe->project.dispatchPendingMessages();resetMeter("import_analysis_sync");const auto dispatch=juce::Time::getMillisecondCounterHiRes();
            safe->importMaterialPronunciations(selected.audio,selected.manifest,{selected.regionId},0,{},selected.alias,selected.audioId);
            run->log+="import_dispatch_ms="+juce::String(juce::Time::getMillisecondCounterHiRes()-dispatch,3)+"\n"
                "import_audio="+selected.audio.getFullPathName()+"\nimport_variant="+selected.audioId+"\nimport_region="+selected.regionId+"\n";run->stage=1;
        });
    });
}
}
