#pragma once
#include "../MainComponent.h"
#include "../OttoMaterialIO.h"
#include "../MaterialInbox.h"
#include "../TuningFragmentStore.h"
#include "../NativeMaterialWaveformEditor.h"
#include <iostream>
#if JUCE_WINDOWS
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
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
inline bool MainComponent::diagnosticMaterialVariantHandoffUi(const juce::File& output)
{
    const auto root=output.getChildFile("main-variant-handoff-"+juce::Uuid().toString());if(root.createDirectory().failed())return false;
    stopTimer();audio.stop();bool ok=true;juce::String log,error;
    const auto check=[&](const char* name,bool pass){ok&=pass;log+=juce::String(name)+"="+(pass?"PASS":"FAIL")+"\n";std::cout<<name<<'='<<pass<<std::endl;};
    const auto finish=[&]{const auto written=root.getChildFile("main-variant-handoff-ui.txt").replaceWithText(log);std::cout<<"variant_handoff_fixture="<<root.getFullPathName()<<std::endl;return ok&&written;};
#if !JUCE_WINDOWS
    check("windows_actual_message_pump",false);return finish();
#else
    const auto pump=[&]
    {
        MSG message{};for(int i=0;i<128&&PeekMessageW(&message,nullptr,0,0,PM_REMOVE);++i){if(message.message==WM_QUIT){PostQuitMessage(static_cast<int>(message.wParam));return false;}TranslateMessage(&message);DispatchMessageW(&message);}
        project.dispatchPendingMessages();return true;
    };
    const auto wait=[&](const std::function<bool()>& ready,int milliseconds)
    {const auto deadline=juce::Time::getMillisecondCounterHiRes()+milliseconds;while(!ready()&&juce::Time::getMillisecondCounterHiRes()<deadline){if(!pump())return false;juce::Thread::sleep(5);}pump();return ready();};
    const auto source=root.getChildFile("one-physical-audio.wav"),manifest=root.getChildFile("otto.ini");
    juce::AudioBuffer<float> pcm(1,48000);for(int i=0;i<48000;++i)pcm.setSample(0,i,.1f*std::sin(juce::MathConstants<double>::twoPi*220*i/48000.0));
    auto stream=source.createOutputStream();juce::WavAudioFormat format;std::unique_ptr<juce::AudioFormatWriter> writer(stream?format.createWriterFor(stream.release(),48000,1,24,{},0):nullptr);
    check("single_physical_source_fixture",writer&&writer->writeFromAudioSampleBuffer(pcm,0,48000));writer.reset();
    SampleRegionSetting a;a.materialAudioId="annotation-A";a.materialRegionId="same-row-id";a.name="A-only";a.regionStartSeconds=a.alignmentSeconds=.1;a.regionEndSeconds=.5;a.role=NativeSegmentRole::vowel;
    auto b=a;b.materialAudioId="annotation-B";b.name="B-only";b.regionStartSeconds=b.alignmentSeconds=.2;b.regionEndSeconds=.8;
    OttoMaterialIO::Document document;document.audio={{a.materialAudioId,source.getFileName(),{a}},{b.materialAudioId,source.getFileName(),{b}}};
    check("two_variants_same_path_and_scoped_row_ids_saved",OttoMaterialIO::saveDocument(manifest,document,error));if(!ok)return finish();
    juce::MemoryBlock sourceBefore,manifestBefore;source.loadFileAsData(sourceBefore);manifest.loadFileAsData(manifestBefore);
    setAssetManagerVisible(true);check("actual_asset_manager_registered",assetManager&&assetManager->diagnosticRegisterFolder(root)>=0);if(!assetManager)return finish();
    check("typed_Main_selection_callback_bound",bool(assetManager->onLoadMaterialSelection));
    ProjectData seed;TrackData track;track.id="variant-host";track.pitchAlgorithm=PitchAlgorithm::world;seed.tracks={track};project.resetDocument(seed);project.dispatchPendingMessages();selectedTrackId=track.id;pianoRoll.setFocusedTrack(track.id);audio.setPosition(0);setSize(1320,850);resized();
    const auto beforeRevision=project.revisionNumber();
    assetManager->onLoadMaterialSelection({source,root,b.materialAudioId,{b.materialRegionId}});
    check("typed_read_commits_on_message_thread",wait([&]{return project.revisionNumber()!=beforeRevision;},10000));
    const auto placed=project.snapshot();
    check("typed_callback_inserts_exact_variant_not_same_path_sibling",placed.tracks.size()==1&&placed.tracks[0].clips.size()==1&&placed.tracks[0].clips[0].notes.size()==1
        &&placed.tracks[0].clips[0].notes[0].materialAudioId==b.materialAudioId&&placed.tracks[0].clips[0].notes[0].label==b.name
        &&placed.tracks[0].clips[0].notes[0].materialSourceStartSeconds==b.regionStartSeconds&&placed.tracks[0].clips[0].notes[0].materialSourceEndSeconds==b.regionEndSeconds);
    check("typed_callback_single_music_undo",project.revisionNumber()==beforeRevision+1&&project.canUndo());
    check("typed_analysis_finishes",wait([&]{return pendingNativeAnalyses==0;},180000));
    if(project.snapshot().tracks[0].clips.empty())return finish();const auto boundNote=project.snapshot().tracks[0].clips[0].notes[0].id;
    openSelectedMaterialEditor(true,boundNote);auto* quickWindow=noteOtoWindows.findVisible<NativeMaterialWaveformEditor>();
    auto* quick=quickWindow?dynamic_cast<NativeMaterialWaveformEditor*>(quickWindow->getContentComponent()):nullptr;
    const auto quickRows=quick?quick->diagnosticMaterialRows():std::vector<SampleRegionSetting>{};
    check("precise_quick_editor_receives_bound_variant_identity",quickRows.size()==1&&quickRows[0].materialAudioId==b.materialAudioId&&quickRows[0].name==b.name);
    if(quickWindow)quickWindow->setVisible(false);noteOtoWindows.removeClosed();
    openSelectedMaterialEditor(false,boundNote);pump();
    bool exactFull=false;
    for(int i=0;i<juce::Desktop::getInstance().getNumComponents();++i)
        if(auto* window=dynamic_cast<juce::DialogWindow*>(juce::Desktop::getInstance().getComponent(i));window&&window->isVisible())
            if(auto* editor=dynamic_cast<NativeMaterialWaveformEditor*>(window->getContentComponent()))
            {const auto rows=editor->diagnosticMaterialRows();if(rows.size()==1&&rows[0].materialAudioId==b.materialAudioId&&rows[0].name==b.name){exactFull=true;window->setVisible(false);}}
    check("full_manager_editor_receives_exact_registration",exactFull);
    project.resetDocument(seed);project.dispatchPendingMessages();selectedTrackId=track.id;pianoRoll.setFocusedTrack(track.id);resized();
    const auto payload=assetManager->pronunciationDragDescription(source,{a.materialRegionId},a.materialAudioId);
    check("actual_drag_payload_contains_variant",payload["audioVariantId"].toString()==a.materialAudioId&&bool(payload["nativeMaterial"]));
    const auto dropPoint=pianoViewport.getPosition()+juce::Point<int>(58,40);juce::DragAndDropTarget::SourceDetails drop(payload,assetManager.get(),dropPoint);
    const auto beforeDrop=project.revisionNumber();
    check("Main_accepts_real_manager_variant_drag",isInterestedInDragSource(drop));itemDropped(drop);
    check("drop_read_commits_on_message_thread",wait([&]{return project.revisionNumber()!=beforeDrop;},10000));
    const auto dragged=project.snapshot();
    check("actual_drop_preserves_explicit_variant_and_shared_row_id",dragged.tracks[0].clips.size()==1&&dragged.tracks[0].clips[0].notes.size()==1
        &&dragged.tracks[0].clips[0].notes[0].materialAudioId==a.materialAudioId&&dragged.tracks[0].clips[0].notes[0].label==a.name);
    check("drag_analysis_finishes",wait([&]{return pendingNativeAnalyses==0;},180000));
    const auto unchanged=project.contentFingerprint();const auto unchangedRevision=project.revisionNumber();
    const auto closeWarnings=[&]{
        auto done=std::make_shared<std::atomic<bool>>(false);
        ownedAnnotationExecutor()([done]{juce::MessageManager::callAsync([done]{done->store(true);});});
        check("rejected_read_drained",wait([&]{return done->load();},10000));
        for(int i=0;i<8;++i){auto* modal=juce::Component::getCurrentlyModalComponent();if(!modal)break;modal->exitModalState(0);pump();}};
    assetManager->onLoadMaterialSelection({source,root,"unknown-registration",{a.materialRegionId}});closeWarnings();
    check("unknown_explicit_variant_does_not_fall_back_or_mutate",project.contentFingerprint()==unchanged&&project.revisionNumber()==unchangedRevision);
    importAssetAudio(source,root,1,2,track.id,{},"unknown-registration");closeWarnings();
    check("generic_audio_branch_unknown_variant_never_falls_back",project.contentFingerprint()==unchanged&&project.revisionNumber()==unchangedRevision);
    importMaterialPronunciations(source,manifest,{"removed-row"},2,track.id,{},a.materialAudioId);closeWarnings();
    check("stale_explicit_region_never_selects_sibling",project.contentFingerprint()==unchanged&&project.revisionNumber()==unchangedRevision);
    if(juce::SystemStats::getEnvironmentVariable("HACHI_TEST_INBOX",{})=="1"&&preferences
        &&preferences->getFile().getParentDirectory().isAChildOf(output))
    {
        const auto inboxRoot=preferences->getFile().getSiblingFile("MaterialInbox");
        const auto config=backend::AnalysisService::configFromEnvironment();
        if(config.fcpeModelPath.existsAsFile())
        {
            preferences->setValue("algorithm.gamePath",config.gameModelDirectory.getFullPathName());
            preferences->setValue("algorithm.fcpePath",config.fcpeModelPath.getFullPathName());
        }
        const auto original=project.contentFingerprint();
        assetManager->filesDropped({source.getFullPathName(),source.getFullPathName()},0,0);
        auto done=std::make_shared<std::atomic<bool>>(false);
        ownedAnnotationExecutor()([done]{juce::MessageManager::callAsync([done]{done->store(true);});});
        check("loose_drop_completed",wait([&]{return done->load();},90000));
        const auto copies=inboxRoot.getChildFile("Audio").findChildFiles(juce::File::findFiles,false,"*.wav");
        check("loose_drop_deduplicated_and_verified",copies.size()==1&&juce::SHA256(copies[0])==juce::SHA256(source));
        check("loose_drop_registered_and_selected",copies.size()==1&&assetManager->selectedMaterialAudio()==copies[0]
            &&assetManager->registeredMaterialRoots().contains(inboxRoot.getFullPathName()));
        check("loose_drop_no_project_edit",project.contentFingerprint()==original);
        if(config.fcpeModelPath.existsAsFile()&&copies.size()==1)
        {
            const auto manifestPath=inboxRoot.getChildFile("otto.ini");auto document=OttoMaterialIO::sharedDocument(manifestPath,error);
            check("drop_warmed_without_guessing_phonemes",document&&document->audio.size()==1&&document->audio[0].rows.empty()&&document->audio[0].analysisCache.isNotEmpty());
            auto cfg=backend::AnalysisService::configFromProperties(preferences.get());cfg.preserveFullSourcePitch=true;const auto signature=MaterialSourceAnalysisCache::signature(cfg,error);
            inbox::Source input;bool hit=false;
            check("warm_again_no_nn",inbox::inspect(copies[0],input,error)&&inbox::warm(inboxRoot,input,cfg,signature,[]{return false;},hit,error)&&hit);
        }
        assetManager->onCollectRecording({source,root,{},{}},true);
        assetManager->onCollectRecording({source,root,a.materialAudioId,{a.materialRegionId}},false);
        auto collected=std::make_shared<std::atomic_bool>(false);ownedAnnotationExecutor()([collected]{collected->store(true);});
        std::vector<TuningFragment> saved;
        check("collect_audio_and_specific_variant",wait([&]{return collected->load();},15000)&&TuningFragmentStore(tuningFragmentLibraryFile()).load(saved,error)&&saved.size()==2
            &&saved[0].storage=="managed"&&saved[0].kind=="raw"&&saved[1].storage=="reference"&&saved[1].sourceAudios.contains(a.materialAudioId));
        const auto bareDir=output.getChildFile("raw-"+juce::Uuid().toString());bareDir.createDirectory();
        const auto bare=bareDir.getChildFile("sing.wav");check("roll_fixture",source.copyFileTo(bare));
        setSize(1380,860);diagnosticSelectTrack(track.id);resized();pump();
        const auto point=pianoViewport.getBounds().getCentre();const auto oldClip=selectedClipId;
        filesDropped({bare.getFullPathName()},point.x,point.y);
        const auto dropped=selectedClipId;
        check("roll_drop_focus_immediate",dropped.isNotEmpty()&&oldClip!=dropped&&selectedNoteId.isEmpty()&&wrenchButton.isEnabled());
        wrenchButton.onClick();auto session=pianoRoll.registrationSession();
        check("roll_drop_wrench_before_analysis",session&&session->sourceAudio()==bare&&session->provisional()&&!session->rows().empty()&&!session->dirty());
        if(session)wrenchButton.onClick();
        check("roll_discard_no_sidecar",!bareDir.getChildFile("otto.ini").exists()&&!pianoRoll.registrationViewActive());
        check("roll_analysis_completed",wait([&]{return pendingNativeAnalyses==0;},90000));
        wrenchButton.onClick();session=pianoRoll.registrationSession();
        check("roll_drop_after_analysis",session&&session->sourceAudio()==bare&&!session->rows().empty()&&selectedClipId==dropped);
        if(session&&!session->rows().empty())
        {
            const auto placement=[&](const ProjectData& data){for(const auto& t:data.tracks)for(const auto& c:t.clips)if(c.id==dropped)return c;return ClipData{};};
            const auto initial=placement(project.snapshot());
            auto edit=session->rows().front();edit.name="ka";const auto music=project.contentFingerprint();
            check("roll_basic_name_and_save",session->setRow(edit.materialRegionId,edit,error)&&saveRegistration(error));
            if(error.isNotEmpty())log+=error+"\n";
            finishRegistrationExit();wrenchButton.onClick();auto reopened=pianoRoll.registrationSession();
            check("reopen_session",bool(reopened));
            check("reopen_managed_source",reopened&&reopened->sourceAudio().isAChildOf(inboxRoot));
            check("reopen_alias",reopened&&!reopened->rows().empty()&&reopened->rows().front().name=="ka");
            const auto registered=placement(project.snapshot());const auto savedMusic=project.contentFingerprint();
            check("first_save_updates_live_note",registered.followsWrenchRegions&&!registered.notes.empty()&&registered.notes.front().label=="ka"
                &&registered.notes.front().materialRegionId==edit.materialRegionId&&registered.sourceFile.isAChildOf(inboxRoot));
            check("first_save_keeps_pitch_timing",!initial.notes.empty()&&!registered.notes.empty()&&initial.notes.front().id==registered.notes.front().id
                &&initial.notes.front().midiNote==registered.notes.front().midiNote&&initial.startSeconds==registered.startSeconds
                &&initial.notes.front().contour.size()==registered.notes.front().contour.size());
            std::cout<<"reopen="<<(reopened?reopened->sourceAudio().getFullPathName():juce::String("none"))<<" original="<<bare.getFullPathName()<<" manifest="<<SampleSettings::annotationFor(bare).getFullPathName()<<" selected="<<selectedClipId<<" target="<<dropped<<std::endl;
            check("roll_reopen_managed",reopened&&reopened->sourceAudio().isAChildOf(inboxRoot)&&!reopened->rows().empty()
                &&reopened->rows().front().name=="ka"&&!bareDir.getChildFile("otto.ini").exists()&&savedMusic!=music);
            if(reopened&&!reopened->rows().empty())
            {
                auto row=reopened->rows().front();row.name="ki";row.alignmentSeconds=row.regionStartSeconds+.04;
                const auto cut=(row.regionStartSeconds+row.regionEndSeconds)*.5;
                check("second_save_split_and_P",reopened->setRow(row.materialRegionId,row,error)&&reopened->split({cut},error)&&saveRegistration(error));
                if(error.isNotEmpty())log+=error+"\n";
                const auto split=placement(project.snapshot());
                check("split_visible_without_reimport",split.notes.size()==registered.notes.size()+1&&split.notes[0].label=="ki"
                    &&std::abs(split.notes[0].utauPreutteranceSeconds-.04)<1.e-6&&std::abs(split.notes[1].startSeconds-cut)<1.e-6);
                ProjectModel cold;const auto savedProject=output.getChildFile("wrench.hjpx");
                check("wrench_project_cold_reload",project.save(savedProject,error)&&cold.load(savedProject,error)&&placement(cold.snapshot()).followsWrenchRegions
                    &&placement(cold.snapshot()).notes.size()==split.notes.size());
                check("single_undo_each_save",project.undo()&&project.contentFingerprint()==savedMusic&&project.undo()&&project.contentFingerprint()==music);
            }
            if(reopened)finishRegistrationExit();
            const auto unchangedManifest=juce::SHA256(inboxRoot.getChildFile("otto.ini"));
            wrenchButton.onClick();const auto resync=pianoRoll.registrationSession();
            check("old_unbound_save_sync_without_rewriting_library",resync&&resync->placementPending&&!resync->dirty()&&saveRegistration(error)
                &&placement(project.snapshot()).followsWrenchRegions&&placement(project.snapshot()).notes.size()==registered.notes.size()+1
                &&juce::SHA256(inboxRoot.getChildFile("otto.ini"))==unchangedManifest);
            if(resync&&resync->rows().size()>=2)
            {
                const auto first=resync->rows()[0].materialRegionId,second=resync->rows()[1].materialRegionId;
                check("batch_count_mismatch_no_change",!resync->nameSelection({second,first},"a",error)&&!resync->dirty());
                const auto previousName=resync->rows()[1].name;
                check("batch_source_order_skip",resync->nameSelection({second,first},juce::String::fromUTF8("な　*"),error)&&resync->rows()[0].name==juce::String::fromUTF8("な")&&resync->rows()[1].name==previousName);
                check("batch_one_undo",resync->undo()&&!resync->dirty());
                check("batch_compound_alias",resync->nameSelection({first,second},"a k / ka",error)&&resync->rows()[0].name=="a k"&&resync->rows()[1].name=="ka"&&resync->undo());
                pianoRoll.enterRegistrationView(resync,first);
                pianoRoll.keyPressed(juce::KeyPress(juce::KeyPress::returnKey));
                auto* editor=dynamic_cast<juce::TextEditor*>(pianoRoll.findChildWithID("registration.inline"));
                check("inline_enter",editor&&editor->isVisible());
                if(editor){editor->setText("shi",false);editor->keyPressed(juce::KeyPress(juce::KeyPress::tabKey));
                    check("tab_advances",resync->rows()[0].name=="shi"&&pianoRoll.registrationSelection()==std::vector<juce::String>{second});
                    pianoRoll.finishRegistrationInput(false);check("inline_undo",resync->undo()&&!resync->dirty());}
            }
            const auto immediate=bareDir.getChildFile("immediate.wav");
            check("second_raw_fixture",bare.copyFileTo(immediate));
            const auto previousPlacement=placement(project.snapshot());
            filesDropped({immediate.getFullPathName()},point.x,point.y);const auto earlyId=selectedClipId;
            check("drop_continues_after_clean_wrench_exit",!pianoRoll.registrationViewActive()&&earlyId!=dropped);
            wrenchButton.onClick();auto early=pianoRoll.registrationSession();
            if(early&&!early->rows().empty())
            {
                auto r=early->rows().front();r.name="early";
                check("save_while_analysis_pending",earlyId!=dropped&&early->setRow(r.materialRegionId,r,error)&&saveRegistration(error));
                finishRegistrationExit();
                const auto ready=[&]{for(const auto& t:project.snapshot().tracks)for(const auto& c:t.clips)if(c.id==earlyId)
                    for(const auto& n:c.notes)if(n.label=="early"&&n.sourcePitchMeasured)return true;return false;};
                check("late_analysis_keeps_registered_region",wait([&]{return pendingNativeAnalyses==0&&ready();},60000));
                const auto earlier=placement(project.snapshot());
                check("same_audio_other_placement_unchanged",earlier.notes.size()==previousPlacement.notes.size()&&!earlier.notes.empty()
                    &&earlier.notes.front().materialAudioId==previousPlacement.notes.front().materialAudioId&&earlier.notes.front().label=="ki");
            }
            else check("early_registration_opened",false);
            const auto localFile=bareDir.getChildFile("only-project.wav");check("project_only_fixture",bare.copyFileTo(localFile));
            filesDropped({localFile.getFullPathName()},point.x,point.y);const auto localClip=selectedClipId;
            wrenchButton.onClick();const auto placeholder=pianoRoll.registrationSession();
            check("analysis_refreshes_clean_open_wrench",wait([&]{return pendingNativeAnalyses==0&&pianoRoll.registrationSession()!=placeholder;},60000));
            auto local=pianoRoll.registrationSession();const auto beforeLibrary=juce::SHA256(inboxRoot.getChildFile("otto.ini"));
            if(local&&!local->rows().empty())
            {
                check("local_name",local->nameSelection({local->rows().front().materialRegionId},"su",error));
                const auto beforePreview=project.contentFingerprint();sourcePreviewOfflineForTest=true;
                auditionRegistration();auditionRegistration();check("preview_cancelled",!registrationAuditionCancel&&!sourcePreviewActive);
                auditionRegistration();check("draft_audition_from_private_model",wait([&]{return !registrationAuditionCancel;},30000)&&sourcePreviewActive
                    &&project.contentFingerprint()==beforePreview&&local->dirty()&&juce::SHA256(inboxRoot.getChildFile("otto.ini"))==beforeLibrary);
                stopRegistrationAudition();sourcePreviewOfflineForTest=false;
                const auto dropNext=[&](int answer){filesDropped({immediate.getFullPathName()},point.x,point.y);
                    auto* dialog=juce::Component::getCurrentlyModalComponent();if(!dialog)return false;dialog->exitModalState(answer);
                    return wait([&]{return !registrationExitPrompt;},3000);};
                check("cancel_drop_keeps_draft",dropNext(0)&&selectedClipId==localClip&&local->dirty()&&pianoRoll.registrationSession()==local);
                check("apply_then_resume_drop",dropNext(1)&&selectedClipId!=localClip&&!pianoRoll.registrationViewActive());
                bool retained=false;for(const auto& t:project.snapshot().tracks)for(const auto& c:t.clips)if(c.id==localClip)
                    for(const auto& n:c.notes)if(n.label=="su"&&n.materialAudioId.isEmpty()&&n.materialRegionId.isEmpty()&&c.sourceFile==localFile)retained=true;
                check("project_only_no_side_effects",retained&&juce::SHA256(inboxRoot.getChildFile("otto.ini"))==beforeLibrary&&!bareDir.getChildFile("otto.ini").exists());
                check("resumed_import_finished",wait([&]{return pendingNativeAnalyses==0;},60000));
            }
            else check("project_only_open",false);
        }
    }
    juce::MemoryBlock sourceAfter,manifestAfter;source.loadFileAsData(sourceAfter);manifest.loadFileAsData(manifestAfter);
    check("handoff_does_not_rewrite_source_or_annotation_variants",sourceBefore==sourceAfter&&manifestBefore==manifestAfter);
    const auto written=root.getChildFile("main-variant-handoff-ui.txt").replaceWithText(log);std::cout<<"variant_handoff_fixture="<<root.getFullPathName()<<std::endl;return ok&&written;
#endif
}
}
