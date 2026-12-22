#pragma once
#include "../ProjectFileIO.h"
#include "../ProjectRecovery.h"
#include "../TtsMaterialExport.h"
namespace hachi
{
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
    const auto unrelated=recRoot.getChildFile("other.hjpx");ProjectModel::saveRecoverySnapshot(a,unrelated,{},error);
    projectRecovery=std::make_unique<ProjectRecovery>(recRoot);
    check("gui_baseline_opened_clean",loadProjectFile(file,false,false)&&!hasUnsavedProject());
    check("gui_recovery_restore_succeeds",!entries.empty()&&restoreProjectRecovery(entries[0]));
    check("gui_recovery_is_unnamed_dirty_new_document",currentProjectFile==juce::File{}&&hasUnsavedProject()&&!project.canUndo()&&project.snapshot().name==b.name);
    check("recovery_source_kept_until_explicit_save",abandoned.existsAsFile());
    project.replace(c);projectRecovery->capture(project,{});projectRecovery->finish();const auto own=projectRecovery->currentFile();
    check("restored_changes_also_get_recovery",own.existsAsFile());
    const auto failedSave=saveProjectTo(blocker.getChildFile("gui.hjpx"));
    check("gui_failed_save_preserves_dirty_path_and_recoveries",!failedSave&&currentProjectFile==juce::File{}&&hasUnsavedProject()&&own.existsAsFile()&&abandoned.existsAsFile());
    if(auto* modal=juce::Component::getCurrentlyModalComponent())modal->exitModalState(0);
    const auto recovered=folder.getChildFile("recovered.hjpx");check("gui_successful_save",saveProjectTo(recovered));
    check("gui_save_clears_only_its_own_recovery",!own.exists()&&!abandoned.exists()&&unrelated.existsAsFile());
    check("gui_saved_revision_and_path_match",currentProjectFile==recovered&&!hasUnsavedProject());
    project.replace(b);check("gui_open_project_succeeds",loadProjectFile(file));
    check("gui_open_resets_undo_and_keeps_correct_path",currentProjectFile==file&&project.snapshot().name==c.name&&!project.canUndo()&&!project.canRedo());
    project.replace(a);check("gui_edit_after_load_undo_stays_in_document",project.undo()&&project.snapshot().name==c.name&&!project.undo()
        &&!hasUnsavedProject());
    newProject();
    check("gui_new_project_has_no_previous_history_or_path",!project.canUndo()&&!project.canRedo()&&currentProjectFile==juce::File{}&&project.snapshot().tracks.empty());
    project.replace(a);currentProjectFile=file;replaceImportedProject(b);
    check("replacement_import_cannot_overwrite_previous_path",currentProjectFile==juce::File{}&&hasUnsavedProject()&&!project.canUndo()&&project.snapshot().name==b.name);
    check("approved_close_clean_fixture_saved",saveProjectTo(recovered,&error)&&!hasUnsavedProject());
    check("approved_close_capture_ready",projectRecovery->capture(project,recovered));
    projectRecovery->finish();bool closed=false;
    requestClose([&]{closed=true;});check("approved_close_removes_own_snapshot",closed&&!projectRecovery->currentFile().exists()&&unrelated.existsAsFile());
    projectRecovery.reset();
    newProject();
    showAssetManager();
    check("asset_panel_toggle_is_saved_dirty_state_without_undo",assetManagerVisible
        &&project.snapshot().assetManagerVisible&&hasUnsavedProject()&&!project.canUndo());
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
        &&!hasUnsavedProject());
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
    check("asset_panel_edited_fixture_saved",saveProjectTo(folder.getChildFile("panel-edited.hjpx"),&error));
    newProject();
    check("asset_panel_new_project_defaults_closed",!assetManagerVisible&&!project.snapshot().assetManagerVisible);

    // Save and reopen through the same GUI entry points used by Ctrl+S/Open.
    ProjectData selectionData;
    TrackData nativeTrack;nativeTrack.id="remember-native";nativeTrack.name="Native";nativeTrack.pitchAlgorithm=PitchAlgorithm::world;
    TrackData dsTrack=nativeTrack;dsTrack.id="remember-ds";dsTrack.name="DS";dsTrack.trackType=TrackType::diffSinger;
    TrackData backing=nativeTrack;backing.id="remember-backing";backing.name="Backing";backing.compose=false;backing.accompaniment=true;
    selectionData.tracks={nativeTrack,dsTrack,backing};project.resetDocument(selectionData);project.dispatchPendingMessages();
    currentProjectFile=juce::File{};
    const auto selectionRevision=project.revisionNumber();
    const auto selectionFingerprint=project.contentFingerprint();
    trackList.onTrackSelected(dsTrack.id);
    project.setLastActiveTrack(selectedTrackId);
    check("track_memory_no_music_edit_or_undo",project.revisionNumber()==selectionRevision&&!project.canUndo()
        &&project.contentFingerprint()==selectionFingerprint);
    const auto selectionA=folder.getChildFile("track-memory-a.hjpx"),selectionB=folder.getChildFile("track-memory-b.hjpx");
    check("track_memory_save_current_track",saveProjectTo(selectionA)&&fresh.load(selectionA,error)
        &&fresh.snapshot().lastActiveTrackId==dsTrack.id&&!hasUnsavedProject());
    trackList.onTrackSelected(nativeTrack.id);
    check("track_memory_switch_alone_keeps_saved_project_clean",!hasUnsavedProject());
    check("track_memory_reopen_restores_main_and_editor",loadProjectFile(selectionA,false,false));
    project.dispatchPendingMessages();
    check("track_memory_restores_ds_track",selectedTrackId==dsTrack.id&&pianoRoll.diagnosticFocusedTrack()==dsTrack.id);
    project.setTrackName(dsTrack.id,"Renamed DS");project.moveTrackBefore(dsTrack.id,nativeTrack.id);project.dispatchPendingMessages();
    check("track_memory_save_after_rename_and_reorder",saveProjectTo(selectionA));
    trackList.onTrackSelected(backing.id);check("track_memory_save_as_independent_choice",saveProjectTo(selectionB));
    check("track_memory_project_a_restores_by_id",loadProjectFile(selectionA,false,false));project.dispatchPendingMessages();
    check("track_memory_id_survives_reorder",selectedTrackId==dsTrack.id&&pianoRoll.diagnosticFocusedTrack()==dsTrack.id);
    check("track_memory_project_b_load",loadProjectFile(selectionB,false,false));project.dispatchPendingMessages();
    check("track_memory_noncompose_track_restores",selectedTrackId==backing.id&&pianoRoll.diagnosticFocusedTrack()==backing.id);
    auto legacySelection=projectio::validatedTree(bytes(selectionA));legacySelection.removeProperty("lastActiveTrackId",nullptr);
    const auto legacySelectionFile=folder.getChildFile("track-memory-legacy.hjpx");
    juce::MemoryOutputStream legacySelectionBytes;legacySelection.writeToStream(legacySelectionBytes);
    legacySelectionFile.replaceWithData(legacySelectionBytes.getData(),legacySelectionBytes.getDataSize());
    check("track_memory_legacy_file_loads",loadProjectFile(legacySelectionFile,false,false));project.dispatchPendingMessages();
    check("track_memory_legacy_defaults_to_first_compose",selectedTrackId==dsTrack.id&&pianoRoll.diagnosticFocusedTrack()==dsTrack.id);
    legacySelection.setProperty("lastActiveTrackId","deleted-track",nullptr);
    juce::MemoryOutputStream invalidSelectionBytes;legacySelection.writeToStream(invalidSelectionBytes);
    legacySelectionFile.replaceWithData(invalidSelectionBytes.getData(),invalidSelectionBytes.getDataSize());
    check("track_memory_deleted_id_loads",loadProjectFile(legacySelectionFile,false,false));project.dispatchPendingMessages();
    check("track_memory_deleted_id_falls_back",selectedTrackId==dsTrack.id&&pianoRoll.diagnosticFocusedTrack()==dsTrack.id);
    trackList.onTrackSelected(backing.id);project.setLastActiveTrack(selectedTrackId);project.setTrackName(nativeTrack.id,"Edited");
    check("track_memory_music_undo_preserves_view",project.undo()&&project.snapshot().lastActiveTrackId==backing.id);
    check("track_memory_music_redo_preserves_view",project.redo()&&project.snapshot().lastActiveTrackId==backing.id);
    const auto trackRecovery=folder.getChildFile("track-memory-recovery.hjpx");
    check("track_memory_recovery_save",ProjectModel::saveRecoverySnapshot(project.snapshot(),trackRecovery,selectionB,error));
    check("track_memory_recovery_load",loadProjectFile(trackRecovery,true,false));project.dispatchPendingMessages();
    check("track_memory_recovery_restores_track",selectedTrackId==backing.id&&pianoRoll.diagnosticFocusedTrack()==backing.id);
    check("track_memory_recovery_needs_save",hasUnsavedProject());
    check("track_memory_recovery_saved",saveProjectTo(folder.getChildFile("track-restored.hjpx"),&error));
    newProject();project.dispatchPendingMessages();
    check("track_memory_new_project_clears_preference",project.snapshot().lastActiveTrackId.isEmpty()&&selectedTrackId.isEmpty());
    {
        // Use an isolated settings root so even the failure paths only touch test fixtures.
        auto originalPreferences = std::move(preferences);
        juce::PropertiesFile::Options options;
        options.applicationName = "hachi-project-safety";
        const auto settings = folder.getChildFile("disposable-settings").getChildFile("hachi.settings");
        preferences = std::make_unique<juce::PropertiesFile>(settings, options);
        const auto seed = [&](const juce::String& id) {
            const auto staged = AssetManagerComponent::pendingTtsFolder(settings, id);
            if (!staged.createDirectory()) return juce::File{};
            const auto wav = staged.getChildFile("single-syllable.wav");
            return wav.replaceWithText("test-WAV") ? wav : juce::File{};
        };
        const auto otherSession = seed(juce::Uuid().toString());
        const auto shared = folder.getChildFile(juce::String::fromUTF8("无中生有")).getChildFile("shared.wav");
        check("tts_discard_shared_and_other_session_ready",shared.getParentDirectory().createDirectory()
            &&shared.replaceWithText("shared")&&otherSession.existsAsFile());

        check("tts_clean_blank_setup",currentProjectFile==juce::File{}&&!hasUnsavedProject());
        const auto stagingId=project.ttsStagingId();
        const auto onlyMaterial=seed(stagingId);
        {
            const auto staged = onlyMaterial.getParentDirectory();
            const auto selected = folder.getChildFile("tts-material-exports");
            const auto sentence = staged.getChildFile("sentence.wav");
            const auto annotations = staged.getChildFile("otto.ini");
            const auto extra = staged.getChildFile("personal.txt");
            const auto nested = staged.getChildFile("nested");
            check("tts_export_fixture", selected.createDirectory() && nested.createDirectory()
                && sentence.replaceWithText("test-sentence") && extra.replaceWithText("skip")
                && annotations.replaceWithText("[otto]\nversion=1\nunit=ms\n\n[test:single-syllable.wav]\n"));
            check("tts_export_rejects_temporary_destinations",
                exportPendingTtsMaterials(staged, nested, error) == juce::File{} && error.isNotEmpty()
                && exportPendingTtsMaterials(staged, staged.getParentDirectory(), error) == juce::File{}
                && onlyMaterial.existsAsFile());
            check("tts_export_rejects_unusable_destination",
                exportPendingTtsMaterials(staged, extra, error) == juce::File{} && error.isNotEmpty());
            check("tts_export_detects_recordings", hasPendingTtsMaterials(staged) && !hasPendingTtsMaterials(selected));
            const auto copy = exportPendingTtsMaterials(staged, selected, error);
            check("tts_export_keeps_wav_and_annotation_bytes",
                copy == selected.getChildFile(juce::String::fromUTF8("无中生有")) && error.isEmpty()
                && bytes(copy.getChildFile(onlyMaterial.getFileName())) == bytes(onlyMaterial)
                && bytes(copy.getChildFile(sentence.getFileName())) == bytes(sentence)
                && bytes(copy.getChildFile("otto.ini")) == bytes(annotations)
                && !copy.getChildFile(extra.getFileName()).exists() && !copy.getChildFile("nested").exists());
            const auto marker = copy.getChildFile("preexisting.txt");
            check("tts_export_existing_destination_seed", marker.replaceWithText("keep"));
            const auto again = exportPendingTtsMaterials(staged, selected, error);
            check("tts_export_preserves_existing_folder_and_source", again != copy && again.isDirectory()
                && again.getParentDirectory() == selected && marker.loadFileAsString() == "keep"
                && bytes(again.getChildFile(sentence.getFileName())) == bytes(sentence)
                && hasPendingTtsMaterials(staged));
            const auto invalid = staged.getChildFile("invalid.wav");
            check("tts_export_invalid_source_does_not_publish",
                invalid.createDirectory() && exportPendingTtsMaterials(staged, selected, error) == juce::File{}
                && error.isNotEmpty() && selected.getNumberOfChildFiles(juce::File::findDirectories) == 2);
            invalid.deleteFile(); extra.deleteFile(); nested.deleteFile();
        }
        const auto setMaterialRoot=[&](const juce::File& wav) {
            auto state=std::make_unique<juce::DynamicObject>();
            state->setProperty("folders",wav.getParentDirectory().getFullPathName()+"\tTTS");
            project.setMaterialBrowserState(juce::JSON::toString(juce::var(state.release())));
        };
        setMaterialRoot(onlyMaterial);
        check("tts_asset_only_document_requires_decision",onlyMaterial.existsAsFile()
            &&project.snapshot().tracks.empty()&&hasUnsavedProject());
        discardUnsavedDocument([&] { check("tts_bad_destination_open_rejected",!loadProjectFile(bad,false,false)); },false);
        if(auto* modal=juce::Component::getCurrentlyModalComponent())modal->exitModalState(0);
        check("tts_failed_replacement_keeps_original",project.ttsStagingId()==stagingId&&onlyMaterial.existsAsFile());
        discardUnsavedDocument([&] { replaceImportedProject(ProjectData{}); },false);
        check("tts_successful_replacement_removes_only_discarded_staging",!onlyMaterial.getParentDirectory().exists()
            &&otherSession.existsAsFile()&&shared.existsAsFile());

        const auto recoveryRoot=folder.getChildFile("tts-discard-recovery");
        projectRecovery=std::make_unique<ProjectRecovery>(recoveryRoot);
        const auto recoverable=seed(project.ttsStagingId());
        setMaterialRoot(recoverable);
        ProjectRecovery older(recoveryRoot);
        check("tts_another_crash_snapshot_created",older.capture(project,{}));older.finish();
        discardUnsavedDocument([&] { replaceImportedProject(ProjectData{}); },false);
        check("tts_other_held_recovery_keeps_its_recordings",recoverable.existsAsFile()&&older.currentFile().existsAsFile());
        older.discard();

        const auto closingWav=seed(project.ttsStagingId());
        discardUnsavedDocument([&] { discardProjectRecovery(); },true);
        check("tts_explicit_close_removes_only_active_staging",!closingWav.existsAsFile()&&otherSession.existsAsFile());
        currentProjectFile=file;
        discardUnsavedDocument([&] { discardProjectRecovery(); },true);
        check("tts_saved_project_discard_preserves_shared_sources",shared.existsAsFile());
        projectRecovery.reset();
        preferences = std::move(originalPreferences);
    }
    // Monotonic revisions still reject stale workers. The clean point follows
    // the saved content, including across a branch at the same history depth.
    {
        const auto target = folder.getChildFile("savepoint.hjpx");
        project.resetDocument(a);
        check("savepoint_initial_save",saveProjectTo(target,&error) && !hasUnsavedProject());
        const auto savedRevision = project.revisionNumber();
        const auto savedContent = project.contentFingerprint();
        project.setTrackEditorView("voice",{230.0,1.5,0.75,74.0},project.readSnapshot()->materialBrowserSessionId);
        project.setLastActiveTrack("voice");
        check("savepoint_view_only_stays_clean",project.readSnapshot()->trackEditorViews.count("voice")==1
            && project.revisionNumber()==savedRevision && !hasUnsavedProject() && !project.canUndo());
        project.setTrackVolume("voice",.35f);
        const auto changedRevision = project.revisionNumber();
        const auto changedContent = project.contentFingerprint();
        check("savepoint_mixer_edit_is_dirty",changedRevision>savedRevision && changedContent!=savedContent
            && hasUnsavedProject());
        check("savepoint_undo_cleans_without_rewinding_revision",project.undo() && !hasUnsavedProject()
            && project.revisionNumber()>changedRevision && project.contentFingerprint()==savedContent);
        check("savepoint_redo_leaves_clean_point",project.redo() && hasUnsavedProject()
            && project.contentFingerprint()==changedContent);
        check("savepoint_resave_keeps_undo",saveProjectTo(target,&error) && !hasUnsavedProject() && project.canUndo());
        check("savepoint_undo_past_saved_edit",project.undo() && hasUnsavedProject()
            && project.contentFingerprint()==savedContent);
        check("savepoint_redo_back_to_saved_edit",project.redo() && !hasUnsavedProject()
            && project.contentFingerprint()==changedContent);
        const auto savedBytes = bytes(target);
        project.setTrackPan("voice",.3f);
        check("savepoint_failed_save_as_keeps_original",!saveProjectTo(blocker.getChildFile("failed-copy.hjpx"),&error)
            && error.isNotEmpty() && currentProjectFile==target && hasUnsavedProject() && bytes(target)==savedBytes);
        check("savepoint_failed_save_as_keeps_clean_point",project.undo() && !hasUnsavedProject()
            && project.contentFingerprint()==changedContent);
        check("savepoint_branch_parent",project.undo() && hasUnsavedProject());
        project.setTrackVolume("voice",.8f);
        check("savepoint_new_branch_not_old_save",!project.canRedo() && hasUnsavedProject()
            && project.contentFingerprint()!=changedContent);
        check("savepoint_branch_save",saveProjectTo(target,&error) && !hasUnsavedProject());
        project.setTrackVolume("voice",.5f);
        project.setAssetManagerVisible(true);
        check("savepoint_music_undo_keeps_other_persistent_edits",project.undo()
            && project.readSnapshot()->assetManagerVisible && hasUnsavedProject());
    }
    // Two late imports can finish under one musical revision. A second
    // recovery tick must include both results without producing undo records.
    {
        const auto target = folder.getChildFile("analysis-savepoint.hjpx");
        ProjectData waiting;
        TrackData voice; voice.id="input"; voice.trackType=TrackType::hachi;
        ClipData clip; clip.id="first"; clip.durationSeconds=clip.sourceDurationSeconds=1;
        voice.clips.push_back(clip);
        clip.id="second"; clip.startSeconds=1; voice.clips.push_back(clip);
        waiting.tracks.push_back(std::move(voice));
        project.resetDocument(std::move(waiting));
        projectRecovery=std::make_unique<ProjectRecovery>(folder.getChildFile("AnalysisRecovery"));
        check("savepoint_pending_analysis_saved",saveProjectTo(target,&error) && !hasUnsavedProject());
        const auto savedBytes = bytes(target);
        const auto musicalRevision = project.revisionNumber();
        const auto recoveryFile = projectRecovery->currentFile();
        const auto now = juce::Time::getMillisecondCounterHiRes()+31000;
        NoteData note; note.id="analysis-a"; note.label="a"; note.durationSeconds=.3;
        check("savepoint_analysis_dirty_without_musical_edit",project.setClipNotesIfEmpty("first",{note})
            && project.revisionNumber()==musicalRevision && !project.canUndo() && hasUnsavedProject());
        projectRecovery->tick(project,target,hasUnsavedProject(),now);
        projectRecovery->finish();
        const auto countNotes = [&](const juce::File& path)
        {
            ProjectModel restored;
            if (!restored.load(path,error)) return -1;
            int count=0;
            for (const auto& track : restored.snapshot().tracks)
                for (const auto& item : track.clips) count+=static_cast<int>(item.notes.size());
            return count;
        };
        check("savepoint_first_analysis_recovered",countNotes(recoveryFile)==1);
        note.id="analysis-b";
        check("savepoint_next_analysis_same_musical_revision",project.setClipNotesIfEmpty("second",{note})
            && project.revisionNumber()==musicalRevision && !project.canUndo() && hasUnsavedProject());
        projectRecovery->tick(project,target,hasUnsavedProject(),now+31000);
        projectRecovery->finish();
        check("savepoint_later_analysis_refreshes_recovery",countNotes(recoveryFile)==2 && bytes(target)==savedBytes);
        check("savepoint_analysis_resave_persists_and_cleans",saveProjectTo(target,&error)
            && !hasUnsavedProject() && countNotes(target)==2 && !recoveryFile.exists());
        projectRecovery.reset();
    }
    // An import may finish while ordinary edits on either side of the
    // history cursor still contain the initial (empty) clip.
    {
        ProjectModel pending;
        pending.resetDocument({});
        pending.markSaved();
        const auto id = pending.addAudioFile(media,1.0,0.0);
        const auto initial = pending.readSnapshot()->tracks.back().clips.front();
        pending.setClipGain(id,0.7f);
        pending.setClipGain(id,0.5f);
        check("analysis_history_initial_undo",pending.undo());
        NoteData measured; measured.startSeconds=0; measured.durationSeconds=1; measured.midiNote=60;
        const auto pitch=std::make_shared<const std::vector<NativeSourcePitchPoint>>(
            std::vector<NativeSourcePitchPoint>{{0.01,60,60,true},{0.9,60,60,true}});
        const auto hasAnalysis = [&](const ProjectModel& m,float gain)
        {
            const auto doc=m.readSnapshot();
            if(doc->tracks.empty() || doc->tracks.back().clips.empty()) return false;
            const auto& c=doc->tracks.back().clips.front();
            return c.id==id && std::abs(c.gain-gain)<1.e-5f && !c.notes.empty()
                && c.nativeSourcePitch && c.nativeSourcePitch->size()==2 && c.nativeSourcePitchComplete;
        };
        check("analysis_history_callback",pending.setClipAudioAnalysis(id,{measured},initial,pitch)
            && hasAnalysis(pending,0.7f) && pending.canRedo());
        check("analysis_survives_gain_redo",pending.redo() && hasAnalysis(pending,0.5f));
        check("analysis_survives_gain_undo",pending.undo() && pending.undo() && hasAnalysis(pending,1.f));
        check("analysis_undo_import_returns_to_save",pending.undo() && !pending.hasUnsavedChanges());
        check("analysis_redo_restores_completed_import",pending.redo() && hasAnalysis(pending,1.f));
        pending.setClipGain(id,0.9f);
        const auto target=folder.getChildFile("analysis-undo.hjpx");
        ProjectModel reloaded;
        check("analysis_survives_branch_and_reopen",!pending.canRedo() && pending.saveWithPendingTts(target,{},error)
            && reloaded.load(target,error) && hasAnalysis(reloaded,0.9f));
    }
    return ok;
}
}
