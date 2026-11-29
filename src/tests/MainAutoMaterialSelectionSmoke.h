#pragma once
// Included only by MainAutoMaterialSelection.cpp, after its actual panel/state.
// Drives the real menus, modeless preview, worker, gate and atomic Model action.
#include "../CommunityDatasetIO.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_cryptography/juce_cryptography.h>
#include <iostream>

namespace hachi
{
void MainComponent::diagnosticAutomaticMaterialSelectionUi(const juce::File& output, std::function<void(bool)> finished)
{
    struct Run final : juce::Timer, std::enable_shared_from_this<Run>
    {
        std::shared_ptr<Run> self; std::function<void()> tick, cleanup; std::function<void(bool)> done;
        juce::File root, source, manifest; juce::MemoryBlock originalManifest;
        juce::String log, sourceSHA, musicalBefore,tuningId,referenceHash; juce::int64 initialHash = 0, driftHash = 0;
        std::uint64_t revision = 0; int stage = 0; bool ok = true; double deadline = 0;
        double lastTick=0,maxTickGap=0;int heartbeatCount=0;
        double scoreImportStart = 0.0, scoreImportReturnMs = 0.0;
        juce::int64 scoreBeforeImport = 0;
        std::shared_ptr<AutoMaterialSelectionState> closedState;
        void check(const char* name, bool pass) { ok &= pass; log += juce::String(name) + "=" + (pass ? "PASS" : "FAIL") + "\n"; }
        void timerCallback() override { const auto keep = shared_from_this();const auto now=juce::Time::getMillisecondCounterHiRes();
            if(lastTick>0)maxTickGap=std::max(maxTickGap,now-lastTick);lastTick=now;++heartbeatCount;if (tick) tick(); }
        void finish()
        {
            const auto keep = shared_from_this(); stopTimer(); tick = {}; if (cleanup) cleanup(); cleanup = {};
            log+="ui_heartbeat_count="+juce::String(heartbeatCount)+"\nui_max_25ms_timer_gap_ms="+juce::String(maxTickGap,3)+"\n";
            const bool written = root.getChildFile("verification.txt").replaceWithText(log, false, false, nullptr);
            std::cout << "main_auto_material_selection=" << ok << "|output=" << root.getFullPathName() << std::endl;
            if (!ok) std::cerr << log << std::endl;
            auto callback = std::move(done); self.reset(); if (callback) callback(ok && written);
        }
    };
    auto run = std::make_shared<Run>(); run->self = run; run->done = std::move(finished);
    run->root = output.getChildFile("main-auto-material-" + juce::Uuid().toString());
    run->source = run->root.getChildFile("dataset/wavs/phrase.wav"); run->manifest = run->root.getChildFile("dataset/otto.ini");
    if (run->source.getParentDirectory().createDirectory().failed()) { run->check("own_fixture_directory", false); run->finish(); return; }
    juce::AudioBuffer<float> pcm(1, 48000);
    for (int i = 0; i < pcm.getNumSamples(); ++i) pcm.setSample(0, i, .08f * float(std::sin(i * .031)));
    auto stream = run->source.createOutputStream(); juce::WavAudioFormat format;
    std::unique_ptr<juce::AudioFormatWriter> writer(stream ? format.createWriterFor(stream.release(), 48000, 1, 16, {}, 0) : nullptr);
    run->check("synthetic_waveform_no_real_USTX_or_voice_quality_oracle", writer && writer->writeFromAudioSampleBuffer(pcm, 0, pcm.getNumSamples())); writer.reset();
    const auto datasetRoot = run->manifest.getParentDirectory();
    run->check("own_CSV_dictionary", datasetRoot.getChildFile("transcriptions.csv").replaceWithText("name,ph_seq,ph_dur,note_seq,note_dur,note_slur,extra\nphrase,a k a,.2 .04 .16,60 62,.2 .2,0 0,synthetic\n", false, false, nullptr)
        && datasetRoot.getChildFile("dictionary.json").replaceWithText(R"({"syllables":{"a":["a"],"ka":["k","a"]},"vowels":["a"],"consonants":["k"],"special":["SP","AP","EP","GS","cl"],"custom":{}})", false, false, nullptr));
    CommunityDatasetIO::Dataset dataset; CommunityDatasetIO::Dictionary dictionary; CommunityDatasetIO::Report importReport;
    CommunityDatasetIO::Options importOptions; importOptions.confirmNucleusAsAlignmentAndConsonant = true; importOptions.specials = CommunityDatasetIO::Specials::preserveDeclaredEvents;
    CommunityDatasetIO::Plan importPlan;
    run->check("real_authoritative_dataset_publication", CommunityDatasetIO::read(datasetRoot, dataset, importReport)
        && CommunityDatasetIO::readDictionary(datasetRoot.getChildFile("dictionary.json"), dictionary, importReport)
        && CommunityDatasetIO::planImport(dataset, dictionary, {}, importOptions, importPlan, importReport) && CommunityDatasetIO::publish(importPlan, importReport));
    if (!run->ok) { run->log += importReport.errors.joinIntoString("\n"); run->finish(); return; }
    run->manifest.loadFileAsData(run->originalManifest); run->sourceSHA = juce::SHA256(run->source).toHexString();
    const auto previousRoots = materialCatalogRootsForTest; const auto timerWasRunning = isTimerRunning();
    materialCatalogRootsForTest = std::vector<MaterialPronunciationCatalog::Root>{{datasetRoot}};
    if(!assetManager&&preferences)assetManager=std::make_unique<AssetManagerComponent>(strings,*preferences);
    juce::String registrationError;
    run->check("explicit_material_manager_registration",assetManager&&assetManager->registerMaterialRoot(datasetRoot,registrationError));
    if(!run->ok){run->log+=registrationError;run->finish();return;}
    audio.stop(); stopTimer(); pianoRoll.setReadsVoicebankInBackground(false);
    const auto importFixture=run->root.getChildFile("default-layers.ust");
    importFixture.replaceWithText("[#SETTING]\nTempo=120\nTracks=1\nProjectName=Default layers\n[#0000]\nLength=480\nLyric=a\nNoteNum=60\n[#TRACKEND]\n");
    // Melodyne: every imported Hachi voice is split into an immutable score
    // reference lane and a separate editable tuning lane.
    run->check("import_prompt_defaults_on",
        !preferences||preferences->getBoolValue("import.autoMaterialPrompt",true));
    // This fixture must stay prompt-free so the synthetic project below is not
    // fighting a selector dialog; stage 5 turns the prompt back on explicitly.
    if(preferences)preferences->setValue("import.autoMaterialPrompt",false);
    run->check("score_drag_accepts_ust_ustx_and_midi", isInterestedInFileDrag({importFixture.getFullPathName()})
        && isInterestedInFileDrag({importFixture.withFileExtension(".ustx").getFullPathName()})
        && isInterestedInFileDrag({importFixture.withFileExtension(".mid").getFullPathName()}));
    const auto beforeUstImport = project.contentFingerprint();
    const auto ustImportRevision = project.revisionNumber();
    importUstFile(importFixture,ProjectModel::UstImportMode::replaceProject,65001,TrackType::hachi);
    run->check("sync_ust_import_and_pair_publish_as_one", project.revisionNumber() == ustImportRevision + 1);
    const auto defaultImport=project.snapshot();
    const auto* importedReference=defaultImport.tracks.size()>0?&defaultImport.tracks[0]:nullptr;
    const auto* importedTuning=defaultImport.tracks.size()>1?&defaultImport.tracks[1]:nullptr;
    run->check("real_Main_import_creates_reference_and_tuning_lanes",defaultImport.tracks.size()==2
        &&importedReference&&importedReference->scoreReferenceOnly&&!importedReference->compose
        &&!importedReference->clips.empty()&&!importedReference->clips[0].notes.empty()
        &&importedTuning&&importedTuning->compose&&!importedTuning->scoreReferenceOnly
        &&importedTuning->referenceTrackId==importedReference->id&&importedTuning->clips.empty()
        &&selectedTrackId==importedTuning->id);
    const auto separationMenu = [&](int id, bool checked) {
        const auto menu = getMenuForIndex(1, {});
        for (juce::PopupMenu::MenuItemIterator item(menu); item.next();)
            if (item.getItem().itemID == id) return item.getItem().isEnabled && item.getItem().isTicked == checked;
        return false;
    };
    project.dispatchPendingMessages();
    pianoRoll.diagnosticRefresh();
    const auto beforeToolSelection = project.contentFingerprint();
    menuItemSelected(875, 1);
    const bool separationSelected = pianoRoll.currentTool() == PianoRollComponent::Tool::noteSeparation
        && separationMenu(875, true) && separationMenu(876, false);
    menuItemSelected(876, 1);
    run->check("edit_menu_selects_both_separation_tools_without_editing", separationSelected
        && pianoRoll.currentTool() == PianoRollComponent::Tool::noteSeparationType
        && separationMenu(875, false) && separationMenu(876, true)
        && project.contentFingerprint() == beforeToolSelection);
    {
        // The separation tools are ordinary toolbar tools: the button path and the
        // keyboard/menu paths must leave one identical tool state.
        const auto toolbarBefore = project.contentFingerprint();
        juce::String tuningLane;
        for (const auto& lane : project.snapshot().tracks)
            if (lane.compose && !lane.scoreReferenceOnly && lane.referenceTrackId.isNotEmpty())
                tuningLane = lane.id;
        pianoRoll.setFocusedTrack(tuningLane);
        pianoRoll.diagnosticRefresh();
        diagnosticPressTool(PianoRollComponent::Tool::noteSeparation);
        const bool separationPressed = diagnosticTool() == PianoRollComponent::Tool::noteSeparation;
        diagnosticPressTool(PianoRollComponent::Tool::noteSeparationType);
        const bool typePressed = diagnosticTool() == PianoRollComponent::Tool::noteSeparationType;
        diagnosticPressTool(PianoRollComponent::Tool::note);
        run->check("toolbar_buttons_select_both_separation_tools_without_editing",
            separationPressed && typePressed
            && diagnosticTool() == PianoRollComponent::Tool::note
            && project.contentFingerprint() == toolbarBefore);
    }
    pianoRoll.setTool(PianoRollComponent::Tool::note);

    if (importedReference && importedTuning && !importedReference->clips.empty()
        && !importedReference->clips.front().notes.empty())
    {
        const auto& clip = importedReference->clips.front();
        const auto& note = clip.notes.front();
        pianoRoll.diagnosticRefresh();
        const juce::Point<float> point(float(pianoRoll.pixelForSeconds(clip.startSeconds + note.startSeconds + note.durationSeconds / 2)),
                                      pianoRoll.diagnosticYForMidi(note.midiNote));
        const int command = PianoRollComponent::placeScoreReferenceNoteMenuItem;
        const auto menu = pianoRoll.diagnosticEnabledNoteMenuIds(note.id);
        run->check("imported_lyric_ghost_is_popup_target_with_placement", pianoRoll.scoreReferencePopupTarget(point) == note.id
            && pianoRoll.diagnosticHitCount() == 0 && std::find(menu.begin(), menu.end(), command) != menu.end());
        const auto fingerprint = project.contentFingerprint();
        const auto revision = project.revisionNumber();
        const auto photo = [&](const char* name) {
            const auto crop = juce::Rectangle<int>(0, std::max(0, int(point.y) - 110), 640, 230);
            auto stream = run->root.getChildFile(name).createOutputStream();
            return stream && juce::PNGImageFormat().writeImageToStream(
                pianoRoll.createComponentSnapshot(crop, true, 1.f, juce::SoftwareImageType{}), *stream);
        };
        project.dispatchPendingMessages();
        const auto trackListImage = trackList.createComponentSnapshot(trackList.getLocalBounds(), true, 1.f, juce::SoftwareImageType{});
        auto trackImage = run->root.getChildFile("imported-reference-and-tuning-tracks.png").createOutputStream();
        run->check("imported_reference_and_tuning_track_list_screenshot", trackList.getHeight() > 120
            && trackImage && juce::PNGImageFormat().writeImageToStream(trackListImage, *trackImage));
        run->check("imported_reference_only_screenshot", photo("01-imported-score-empty-tuning.png"));
        pianoRoll.applyNoteMenuChoice(note.id, command, 0, {});
        const auto placed = project.snapshot();
        const auto& tuning = placed.tracks[1];
        const auto* reference = project.scoreReferenceFor(placed, tuning.id);
        ProjectData originalScore, resultingScore;
        originalScore.tracks.push_back(*importedReference);
        if (reference) resultingScore.tracks.push_back(*reference);
        run->check("reference_menu_places_only_one_annotated_tuning_note", project.revisionNumber() == revision + 1
            && tuning.clips.size() == 1 && tuning.clips.front().notes.size() == 1
            && tuning.clips.front().notes.front().label == note.label
            && std::abs(tuning.clips.front().notes.front().midiNote - note.midiNote) < 1.e-6f
            && ProjectModel::canonicalStateFingerprint(originalScore) == ProjectModel::canonicalStateFingerprint(resultingScore));
        run->check("placed_tuning_screenshot", photo("02-placed-tuning-note.png"));
        const auto afterPlacement = project.contentFingerprint();
        const auto placedRevision = project.revisionNumber();
        pianoRoll.applyNoteMenuChoice(note.id, command, 0, {});
        run->check("reference_menu_placement_repeat_is_noop_and_one_undo", project.revisionNumber() == placedRevision
            && project.contentFingerprint() == afterPlacement && project.undo() && project.contentFingerprint() == fingerprint);
    }
    run->check("sync_ust_import_and_pair_undo_as_one", project.undo() && project.contentFingerprint() == beforeUstImport);
    ProjectData seed; seed.bpm = 123; TrackData track; track.id = "auto-native"; track.name = "Synthetic score";
    track.trackType = TrackType::hachi; track.pitchAlgorithm = PitchAlgorithm::world; track.nativeNsfAudio = true;
    ClipData clip; clip.id = "auto-score"; clip.durationSeconds = .6;
    for (int i = 0; i < 3; ++i)
    {
        NoteData note; note.id = "auto-note-" + juce::String(i); note.label = i == 0 ? "a" : i == 1 ? "ka" : "MISSING";
        note.startSeconds = i * .2; note.durationSeconds = .2; note.midiNote = 60.25f + i;
        note.pitchControlPoints = {{0, note.midiNote + .125f}, {.2, note.midiNote - .125f}};
        note.pitchSupportAuthored = true; note.amplitudeEnvelope = {{0, -2}, {.2, 0}}; clip.notes.push_back(note);
    }
    track.clips.push_back(clip); seed.tracks.push_back(track);
    // Prime the existing full-SHA cache with explicitly synthetic acoustic
    // facts, then hold the owned executor. Scheduling must neither hash/apply
    // that cache on the UI nor snapshot the whole project for each exact ticket.
    auto pendingSeed=seed;auto& pendingOwner=pendingSeed.tracks[0].clips[0];pendingOwner.sourceFile=run->source;
    pendingOwner.sourceDurationSeconds=.6;pendingOwner.sourceTimeMap={{0,0},{.6,.6}};
    for(auto& n:pendingOwner.notes){n.nativeSourceStartSeconds=n.startSeconds;n.nativeSourceEndSeconds=n.startSeconds+n.durationSeconds;}
    pendingOwner.materialSourceFingerprint=run->sourceSHA;pendingOwner.materialSourceAnalysisPending=true;
    pendingOwner.nativeSourcePitchPending=true;pendingOwner.muted=true;
    ProjectModel::MaterialSourceBindingTicket queuedTicket{"auto-note-0",clip.id,clip.id,run->source,run->sourceSHA};
    NoteData syntheticFacts;syntheticFacts.durationSeconds=1;syntheticFacts.midiNote=syntheticFacts.sourceMidiCenter=60;
    syntheticFacts.contour={{0,0,0,true},{1,0,0,true}};juce::String cacheError;
    project.resetDocument(pendingSeed);
    run->check("prime_existing_SHA_cache_synthetic_only",project.completeMaterialSourceAnalysis(queuedTicket,{syntheticFacts},cacheError));
    project.resetDocument(pendingSeed);
    auto release=std::make_shared<juce::WaitableEvent>();ownedAnnotationExecutor()([release]{release->wait(3000);});
    const auto scheduleStart=juce::Time::getMillisecondCounterHiRes();
    scheduleAnalysis(run->source,clip.id,queuedTicket);scheduleAnalysis(run->source,clip.id,queuedTicket);
    run->log+="two_ticket_UI_schedule_ms="+juce::String(juce::Time::getMillisecondCounterHiRes()-scheduleStart,3)+"\n";
    run->check("exact_schedule_defers_cache_application_to_owned_worker",project.snapshot().tracks[0].clips[0].materialSourceAnalysisPending);
    run->check("same_file_exact_tickets_coalesce_before_worker",nativeAnalysisTasks.size()==1&&pendingNativeAnalyses==1);
    project.resetDocument(seed); // queued analysis must not restore identical IDs in a new document
    importMaterialPronunciations(run->source,run->manifest,{},0,track.id);
    project.setTrackName(track.id,"queued import revision guard"); // stale import must also be discarded
    release->signal();
    run->tuningId=project.createScoreReferenceLayers(track.id,"Tuning",registrationError);
    run->check("real_reference_layer_and_empty_tuning_created",run->tuningId.isNotEmpty()&&project.snapshot().tracks.back().clips.empty());
    ProjectData referenceOnly;referenceOnly.tracks={project.snapshot().tracks.front()};
    run->referenceHash=ProjectModel::canonicalStateFingerprint(referenceOnly);
    selectedTrackId = track.id; selectedClipId = clip.id; selectedNoteId.clear();
    pianoRoll.setSourceEditMode(false); pianoRoll.setFocusedTrack(track.id); pianoRoll.setFocusedClip(clip.id); pianoRoll.setSelectedNoteIds({}); pianoRoll.refreshFromModel();
    const auto musicalText = [](const ProjectData& data) {
        juce::String result;
        for (const auto& t : data.tracks) for (const auto& c : t.clips) for (const auto& n : c.notes)
        {
            result += n.id + "|" + n.label + "|" + juce::String(c.startSeconds + n.startSeconds, 17) + "|" + juce::String(n.durationSeconds, 17)
                + "|" + juce::String(n.midiNote, 9) + "|" + juce::String(n.pitchSupportAuthored ? 1 : 0) + "\n";
            for (const auto& p : n.pitchControlPoints) result += "pitch:" + juce::String(p.timeSeconds, 17) + "," + juce::String(p.targetMidi, 9)
                + "," + juce::String(static_cast<int>(p.shape)) + "," + juce::String(p.bezierX1, 9) + "," + juce::String(p.bezierY1, 9)
                + "," + juce::String(p.bezierX2, 9) + "," + juce::String(p.bezierY2, 9) + "\n";
            for (const auto& p : n.amplitudeEnvelope) result += "gain:" + juce::String(p.timeSeconds, 17) + "," + juce::String(p.gainDb, 9) + "\n";
        }
        return result;
    };
    run->initialHash = project.contentFingerprint(); run->revision = project.revisionNumber(); run->musicalBefore = musicalText(project.snapshot());
    juce::Component::SafePointer<MainComponent> safe(this);
    run->cleanup = [safe, previousRoots, timerWasRunning] {
        if (!safe) return;
        safe->cancelAutomaticMaterialSelection(); safe->materialCatalogRootsForTest = previousRoots;
        if (timerWasRunning && !safe->closingUI) safe->startTimerHz(30);
    };
    const auto countMenu = [](const juce::PopupMenu& menu) { int count = 0; for (juce::PopupMenu::MenuItemIterator it(menu); it.next();) if (it.getItem().itemID == 851 && it.getItem().isEnabled) ++count; return count; };
    run->check("File_Edit_live_menu_actions", countMenu(getMenuForIndex(0, {})) == 1 && countMenu(getMenuForIndex(1, {})) == 1);
    const auto nativeMenuIds = pianoRoll.diagnosticEnabledNoteMenuIds("auto-note-0");
    run->check("native_context_menu_action_bound", bool(pianoRoll.onRequestAutomaticMaterialSelection)
        && std::find(nativeMenuIds.begin(), nativeMenuIds.end(), PianoRollComponent::automaticMaterialNoteMenuItem) != nativeMenuIds.end());
    menuItemSelected(851, 0); // Real File menu dispatch, empty selection = whole track.
    const auto initialSelection=autoMaterialSelectionState;
    run->check("folder_choice_precedes_any_index_or_model_change",initialSelection&&initialSelection->panel&&!initialSelection->running&&!initialSelection->ready&&!initialSelection->prepared&&initialSelection->chosenFolder==juce::File{}&&project.contentFingerprint()==run->initialHash);
    if(initialSelection&&initialSelection->panel)
    {
        auto* panel=initialSelection->panel.getComponent();panel->chooseContinuity(false);panel->chooseGlideScale(.5);
        run->check("continuity_and_glide_controls_are_persistent_and_preview_only",!initialSelection->automaticContinuity
            &&std::abs(initialSelection->glideAmplitude-.5)<1.e-9&&project.contentFingerprint()==run->initialHash
            &&preferences&&!preferences->getBoolValue("native.autoMaterial.automaticContinuity",true)
            &&std::abs(preferences->getDoubleValue("native.autoMaterial.glideAmplitude",1.)-.5)<1.e-9);
        panel->chooseContinuity(true);panel->chooseGlideScale(1.);panel->selectFolder(datasetRoot);
    }
    run->deadline = juce::Time::getMillisecondCounterHiRes() + 45000;
    const auto checkMidiPlacement = [run](MainComponent& main, const juce::File& file, bool annotated)
    {
        const auto data = main.project.snapshot();
        for (const auto& reference : data.tracks)
        {
            if (!reference.scoreReferenceOnly || reference.clips.empty()
                || reference.clips.front().sourceFile != file || reference.clips.front().notes.empty()) continue;
            const auto& clip = reference.clips.front();
            const auto& note = clip.notes.front();
            const auto tuning = std::find_if(data.tracks.begin(), data.tracks.end(), [&](const auto& track) {
                return track.compose && track.referenceTrackId == reference.id;
            });
            main.pianoRoll.diagnosticRefresh();
            const juce::Point<float> location(float(main.pianoRoll.pixelForSeconds(
                clip.startSeconds + note.startSeconds + note.durationSeconds / 2)),
                main.pianoRoll.diagnosticYForMidi(note.midiNote));
            const int command = PianoRollComponent::placeScoreReferenceNoteMenuItem;
            const auto menu = main.pianoRoll.diagnosticEnabledNoteMenuIds(note.id);
            run->check(annotated ? "lyric_midi_empty_tuning_and_placement_enabled" : "plain_midi_empty_tuning_and_placement_disabled",
                tuning != data.tracks.end() && tuning->clips.empty() && main.pianoRoll.diagnosticHitCount() == 0
                && main.pianoRoll.scoreReferencePopupTarget(location) == note.id
                && (std::find(menu.begin(), menu.end(), command) != menu.end()) == annotated);
            const auto before = main.project.contentFingerprint();
            main.pianoRoll.applyNoteMenuChoice(note.id, command, 0, {});
            if (!annotated)
                run->check("plain_midi_placement_is_noop", main.project.contentFingerprint() == before);
            else if (tuning != data.tracks.end())
            {
                const auto placed = main.project.snapshot();
                const auto lane = std::find_if(placed.tracks.begin(), placed.tracks.end(), [&](const auto& track) {
                    return track.id == tuning->id;
                });
                run->check("lyric_midi_places_one_note_and_undo_restores_import", lane != placed.tracks.end()
                    && lane->clips.size() == 1 && lane->clips.front().notes.size() == 1
                    && lane->clips.front().notes.front().label == note.label
                    && main.project.undo() && main.project.contentFingerprint() == before);
            }
            return;
        }
        run->check("midi_import_creates_score_reference", false);
    };
    run->tick = [safe, run, musicalText, checkMidiPlacement] {
        if (!safe) { run->check("Main_lifetime", false); run->finish(); return; }
        if (juce::Time::getMillisecondCounterHiRes() > run->deadline) { run->check("bounded_async_completion", false); run->finish(); return; }
        const auto state = safe->autoMaterialSelectionState;
        if (!state || state->running) return;
        auto* panel = state->panel.getComponent();
        if (run->stage == 0)
        {
            run->check("true_modeless_preview_ready", panel && state->ready && state->prepared && state->prepared->notes.size() == 3
                && juce::Component::getNumCurrentlyModalComponents() == 0);
            if (!panel || !state->ready || !state->prepared) { run->log += state->lastError; run->finish(); return; }
            const auto unmodified=safe->project.snapshot();
            run->check("queued_old_document_analysis_and_revision_stale_drop_never_apply",unmodified.tracks.size()==2&&unmodified.tracks[1].clips.empty()
                &&unmodified.tracks[0].clips.size()==1&&unmodified.tracks[0].clips[0].sourceFile==juce::File{}&&safe->pendingNativeAnalyses==0);
            run->check("worker_preflight_does_not_mutate_or_schedule", safe->project.contentFingerprint() == run->initialHash
                && safe->project.revisionNumber() == run->revision && state->scheduledTickets == 0);
            run->log+="initial_preview="+panel->displayedText()+"\n";
            run->check("per_note_source_kind_score_risk_missing_coverage", panel->displayedText().contains("MISSING") && panel->displayedText().contains("2/3")
                && panel->displayedText().contains("cost=") && panel->displayedText().contains("risk=")
                && (panel->displayedText().contains("CHAIN") || panel->displayedText().contains("CV")));
            auto image = run->root.getChildFile("preview.png").createOutputStream(); juce::PNGImageFormat png;
            run->check("real_modeless_preview_image", image && png.writeImageToStream(panel->createComponentSnapshot(panel->getLocalBounds()), *image));
            safe->project.setTrackName(run->tuningId, "revision drift"); run->driftHash = safe->project.contentFingerprint();
            panel->clickApply();
            run->check("revision_drift_blocks_apply_before_gate", !state->ready && !safe->communityDatasetImportBlocksProjectEdits()
                && safe->project.contentFingerprint() == run->driftHash && state->scheduledTickets == 0);
            panel->clickPreview(); run->stage = 1;
        }
        else if (run->stage == 1)
        {
            if (!panel || !state->ready) { run->check("fresh_preview_after_revision_change", false); run->log += state->lastError; run->finish(); return; }
            run->manifest.appendText("\n", false, false, nullptr); panel->clickApply();
            run->check("actual_Main_publication_gate", state->running && safe->annotationPublicationGateHeldBy(state->gateOwner)
                && !safe->isEnabled() && state->scheduledTickets == 0);
            run->closedState = state; panel->clickCancel(); safe->autoMaterialSelectionWindows.clear(); // Destroy the dialog, not its accepted worker/host completion.
            run->stage = 2;
        }
        else if (run->stage == 2)
        {
            run->check("closed_dialog_host_completion_releases_gate", !state->panel && !safe->communityDatasetImportBlocksProjectEdits() && safe->isEnabled()
                && !state->committed && state->scheduledTickets == 0 && safe->project.contentFingerprint() == run->driftHash);
            run->check("restore_own_manifest_bytes", run->manifest.replaceWithData(run->originalManifest.getData(), run->originalManifest.getSize()));
            // Reference scopes are input identities, not editable-note selection.
            safe->pianoRoll.onRequestAutomaticMaterialSelection({"auto-note-0","auto-note-1","auto-note-2"});
            run->check("real_native_right_click_dispatch_new_session", safe->autoMaterialSelectionState && safe->autoMaterialSelectionState != run->closedState);
            if(safe->autoMaterialSelectionState&&safe->autoMaterialSelectionState->panel)safe->autoMaterialSelectionState->panel->selectFolder(run->manifest.getParentDirectory());
            run->stage = 3;
        }
        else if (run->stage == 3)
        {
            if (!panel || !state->ready) { run->check("final_preview_ready", false); run->log += state->lastError; run->finish(); return; }
            run->check("selected_range_is_explicit_and_preflight_ticket_free", state->noteIds.size() == 3 && state->scheduledTickets == 0);
            ProjectData referenceBefore;referenceBefore.tracks={safe->project.snapshot().tracks[0]};
            run->referenceHash=ProjectModel::canonicalStateFingerprint(referenceBefore);
            const auto applyStart=juce::Time::getMillisecondCounterHiRes();panel->clickApply();
            run->log+="automatic_apply_UI_dispatch_ms="+juce::String(juce::Time::getMillisecondCounterHiRes()-applyStart,3)+"\n";run->stage = 4;
        }
        else if(run->stage==4)
        {
            if(state->committed&&safe->pendingNativeAnalyses>0)return;
            run->check("committed_atomically_and_gate_released", state->committed && !safe->communityDatasetImportBlocksProjectEdits() && safe->isEnabled());
            run->check("only_committed_report_tickets_scheduled", state->committed && state->scheduledTickets > 0);
            const auto result = safe->project.snapshot(); int bound = 0; bool missingKept = false;
            for (const auto& t : result.tracks) for (const auto& c : t.clips) for (const auto& note : c.notes)
            {
                if(t.scoreReferenceOnly)continue;
                if (note.label=="MISSING") missingKept = note.materialAudioId.isEmpty() && note.materialRegionId.isEmpty();
                else if (note.pronunciationKind!=PronunciationKind::transition&&note.materialAudioId.isNotEmpty() && note.materialRegionId.isNotEmpty()) ++bound;
            }
            run->log+="bound_count="+juce::String(bound)+" missing_kept="+juce::String(int(missingKept))+"\npreview="+state->preview+"\n";
            for(const auto& t:result.tracks)for(const auto& c:t.clips)for(const auto& n:c.notes)
                run->log+="result_note="+t.id+"|"+n.id+"|"+n.label+"|"+n.materialAudioId+"|"+n.materialRegionId+"\n";
            run->check("missing_note_unchanged_and_matched_notes_bound", bound == 2 && missingKept);
            ProjectData reference;reference.tracks={result.tracks[0]};
            run->check("reference_score_bytes_unchanged_by_automatic_generation",ProjectModel::canonicalStateFingerprint(reference)==run->referenceHash);
            run->check("generated_material_on_paired_tuning_only",result.tracks.size()==2&&result.tracks[1].id==run->tuningId
                &&!result.tracks[1].clips.empty()&&result.tracks[0].clips[0].notes[0].materialAudioId.isEmpty());
            run->check("renderer_not_changed", !result.tracks.empty() && result.tracks[0].pitchAlgorithm == PitchAlgorithm::world);
            const auto committedHash=safe->project.contentFingerprint();
            run->check("single_action_undo_redo", safe->project.undo() && safe->project.contentFingerprint() == run->driftHash
                &&safe->project.snapshot().tracks[1].clips.empty()
                && safe->project.redo()&&safe->project.contentFingerprint()==committedHash);
            run->check("source_audio_and_manifest_bytes_unchanged", juce::SHA256(run->source).toHexString() == run->sourceSHA
                && juce::SHA256(run->manifest).toHexString() == juce::SHA256(run->originalManifest).toHexString());
            safe->cancelAutomaticMaterialSelection();
            if(safe->preferences)safe->preferences->setValue("import.autoMaterialPrompt",true);
            run->initialHash=safe->project.contentFingerprint();run->revision=safe->project.revisionNumber();
            safe->importUstFileAsync(run->root.getChildFile("default-layers.ust"),ProjectModel::UstImportMode::replaceProject,65001,TrackType::hachi);
            run->check("async_score_import_returns_before_publishing", safe->project.revisionNumber() == run->revision);
            run->stage=5;
        }
        else if(run->stage==5)
        {
            if (!panel) return;
            const auto imported = safe->project.snapshot();
            const auto* asyncReference=imported.tracks.size()>0?&imported.tracks[0]:nullptr;
            const auto* asyncTuning=imported.tracks.size()>1?&imported.tracks[1]:nullptr;
            run->check("async_import_creates_reference_and_empty_tuning_lane", imported.tracks.size() == 2
                && asyncReference && asyncReference->scoreReferenceOnly && !asyncReference->compose
                && !asyncReference->clips.empty() && !asyncReference->clips.front().notes.empty()
                && asyncTuning && asyncTuning->compose && !asyncTuning->scoreReferenceOnly
                && asyncTuning->referenceTrackId == asyncReference->id && asyncTuning->clips.empty()
                && safe->selectedTrackId == asyncTuning->id);
            run->check("real_import_prompt_opens_without_automatic_commit", state && !state->running && !state->ready
                && state->chosenFolder == juce::File{} && safe->project.revisionNumber() == run->revision + 1);
             { auto shot=safe->pianoRoll.createComponentSnapshot(safe->pianoRoll.getLocalBounds(),true,1.0f); auto stream=run->root.getChildFile("reference-tuning-piano-roll.png").createOutputStream(); juce::PNGImageFormat png; run->check("reference_tuning_piano_roll_snapshot",stream&&png.writeImageToStream(shot,*stream)); }
             if(panel)panel->clickCancel();safe->autoMaterialSelectionWindows.clear();run->closedState=state;
            ProjectData midi;TrackData mt;mt.id="lyric-midi-test";ClipData mc;mc.id="lyric-midi-clip";mc.durationSeconds=1;
            NoteData mn;mn.id="lyric-midi-note";mn.startSeconds=0;mn.durationSeconds=.5;mn.midiNote=60;mn.label="";mc.notes={mn};mt.clips={mc};midi.tracks={mt};
            juce::String why;const auto plain=run->root.getChildFile("plain.mid"),lyric=run->root.getChildFile("lyric.mid");
            const auto plainOk=ProjectModel::writeMidiFile(midi,plain,why);midi.tracks[0].clips[0].notes[0].label="a";
            const auto lyricOk=ProjectModel::writeMidiFile(midi,lyric,why);
            run->check("actual_plain_and_lyric_MIDI_fixtures",plainOk&&lyricOk);
            const auto beforeMidi = safe->project.contentFingerprint();
            const auto midiRevision = safe->project.revisionNumber();
            const auto trackCount = safe->project.snapshot().tracks.size();
            safe->addMidiTrackFrom(plain, 1);
            run->check("selected_midi_voice_and_pair_undo_as_one", safe->project.revisionNumber() == midiRevision + 1
                && safe->project.snapshot().tracks.size() == trackCount + 2
                && safe->project.undo() && safe->project.contentFingerprint() == beforeMidi);
            const auto wholeMidiRevision = safe->project.revisionNumber();
            safe->openExternalFile(plain);
            run->check("whole_midi_import_and_pair_undo_as_one", safe->project.revisionNumber() == wholeMidiRevision + 1
                && safe->project.snapshot().tracks.size() == trackCount + 2
                && safe->project.undo() && safe->project.contentFingerprint() == beforeMidi);
            safe->openExternalFile(plain);run->stage=6;
        }
        else if(run->stage==6)
        {
            run->check("plain_MIDI_does_not_open_auto_selection",state==run->closedState&&state->cancelled);
            checkMidiPlacement(*safe, run->root.getChildFile("plain.mid"), false);
            safe->openExternalFile(run->root.getChildFile("lyric.mid"));run->stage=7;
        }
        else if(run->stage==7)
        {
            run->check("lyric_MIDI_opens_auto_selection_without_apply",state!=run->closedState&&panel&&!state->running&&!state->ready);
            if(safe->preferences)safe->preferences->setValue("import.autoMaterialPrompt",false);
            if (panel) panel->clickCancel();
            checkMidiPlacement(*safe, run->root.getChildFile("lyric.mid"), true);
            const juce::File realScore(juce::SystemStats::getEnvironmentVariable("HACHI_TEST_REAL_SCORE", {}));
            if (!realScore.existsAsFile()) { run->finish(); return; }
            run->scoreBeforeImport = safe->project.contentFingerprint();
            run->revision = safe->project.revisionNumber();
            run->scoreImportStart = juce::Time::getMillisecondCounterHiRes();
            run->lastTick = run->scoreImportStart;
            run->maxTickGap = 0;
            safe->importUstFileAsync(realScore, ProjectModel::UstImportMode::replaceProject, 65001, TrackType::hachi);
            run->scoreImportReturnMs = juce::Time::getMillisecondCounterHiRes() - run->scoreImportStart;
            run->deadline = run->scoreImportStart + 45000;
            run->stage = 8;
        }
        else if (run->stage == 8)
        {
            if (safe->project.revisionNumber() == run->revision) return;
            const auto elapsed = juce::Time::getMillisecondCounterHiRes() - run->scoreImportStart;
            const auto snapshot = safe->project.snapshot();
            int references = 0, lanes = 0, notes = 0, withBaseline = 0;
            for (const auto& track : snapshot.tracks)
            {
                int rawNotes = 0;
                for (const auto& clip : track.clips) rawNotes += int(clip.notes.size());
                run->log += "real_score_track=" + track.id + "|" + track.name + "|compose="
                    + juce::String(int(track.compose)) + "|ref=" + juce::String(int(track.scoreReferenceOnly))
                    + "|native=" + juce::String(int(trackShowsAllNativeRegions(track)))
                    + "|notes=" + juce::String(rawNotes) + "\n";
                if (track.scoreReferenceOnly) { ++references; continue; }
                if (!trackShowsAllNativeRegions(track)) continue;
                int laneNotes = 0;
                for (const auto& clip : track.clips)
                    for (const auto& note : clip.notes)
                    { ++laneNotes; if (note.scoreBaseline.valid) ++withBaseline; }
                if (laneNotes > 0) { ++lanes; notes += laneNotes; }
            }
            run->log += "real_score_import_ms=" + juce::String(elapsed, 2)
                + "\nreal_score_entry_return_ms=" + juce::String(run->scoreImportReturnMs, 2)
                + "\nreal_score_max_25ms_timer_gap_ms=" + juce::String(run->maxTickGap, 2)
                + "\nreal_score_editable_lane_notes=" + juce::String(notes)
                + "\nreal_score_lanes=" + juce::String(lanes)
                + "\nreal_score_reference_lanes=" + juce::String(references)
                + "\nreal_score_notes_with_baseline=" + juce::String(withBaseline) + "\n";
            // Every imported Hachi part has an immutable score picture and an
            // empty editable tuning lane. Automatic material selection is opened
            // on the tuning lane and only projects targets there on apply.
            run->check("real_USTX_imports_reference_and_tuning_layers",
                references >= 1 && lanes == 0 && notes == 0 && withBaseline == 0);
            const auto firstPopulatedReference = std::find_if(snapshot.tracks.begin(), snapshot.tracks.end(),
                [](const auto& track) {
                    return track.scoreReferenceOnly && std::any_of(track.clips.begin(), track.clips.end(),
                        [](const auto& clip) { return !clip.notes.empty(); });
                });
            const auto* focusedReference = safe->project.scoreReferenceFor(snapshot, safe->selectedTrackId);
            run->check("real_USTX_focuses_first_populated_reference_pair", firstPopulatedReference != snapshot.tracks.end()
                && focusedReference == &*firstPopulatedReference);
            TrackData emptyScore;
            ClipData emptyScoreClip;
            emptyScoreClip.sourceFile = run->root.getChildFile("empty-score.ustx");
            emptyScore.clips.push_back(std::move(emptyScoreClip));
            run->check("empty_USTX_voice_does_not_offer_material_prompt", !MainComponent::trackHasImportableScore(emptyScore));
            run->check("real_USTX_import_is_one_transaction", safe->project.revisionNumber() == run->revision + 1);
            run->check("real_USTX_import_one_undo", safe->project.undo() && safe->project.contentFingerprint() == run->scoreBeforeImport);
            run->finish();
        }
    };
    run->startTimer(25);
}
}
