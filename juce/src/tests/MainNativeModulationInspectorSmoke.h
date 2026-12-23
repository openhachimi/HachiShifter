#pragma once
#include "../JapanesePronunciation.h"
#include <iostream>
#include <cmath>
#include <set>
#if JUCE_WINDOWS
#include <windows.h>
#endif

namespace hachi
{
// Included once by MainComponent.cpp. Synthetic data only; no NN or source IO.
// Drives the real Slider notifications/gesture callbacks and authoritative Model.
bool MainComponent::diagnosticNativeModulationInspectorUi(const juce::File& output)
{
    const auto root = output.getChildFile("modulation-inspector-" + juce::Uuid().toString());
    if (root.createDirectory().failed()) return false;
    stopTimer(); audio.stop(); pianoRoll.setReadsVoicebankInBackground(false);
    bool ok = true; juce::String log, error;
    const auto check = [&](const juce::String& name, bool pass)
    { ok &= pass; log += name + "=" + (pass ? "PASS" : "FAIL")
        + (error.isEmpty() ? juce::String{} : " | " + error) + "\n"; error.clear(); };
    ProjectData seed; TrackData track; track.id = "native-mod"; track.trackType = TrackType::hachi;
    track.compose = true; track.pitchAlgorithm = PitchAlgorithm::world;
    track.nativeNsfAudio = true; // Match configureNewTrackType's native default; not a modulation capability gate.
    ClipData clip; clip.id = "native-owner"; clip.durationSeconds = clip.sourceDurationSeconds = 2;
    clip.sourceTimeMap = {{0,0},{2,2}};
    auto source = std::make_shared<std::vector<NativeSourcePitchPoint>>();
    for (int i = 0; i <= 400; ++i) source->push_back({i * .005, float(60 + .3 * std::sin(i * .19)), 60, true});
    clip.nativeSourcePitch = source;
    for (int i = 0; i < 2; ++i)
    {
        NoteData n; n.id = "mod-note-" + juce::String(i); n.label = "a"; n.startSeconds = i;
        n.durationSeconds = 1; n.midiNote = n.sourceMidiCenter = 60; n.sourcePitchMeasured = true;
        n.modulation = i ? .5f : 1.f; n.drift = .8f; n.utauAutoPitchTransition = false;
        for (int j = 0; j <= 200; ++j) n.contour.push_back({j * .005, float(30 * std::sin(j * .19)), 0, true});
        clip.notes.push_back(n);
    }
    track.clips = {clip}; seed.tracks = {track};
    const std::vector<juce::String> ids{clip.notes[0].id, clip.notes[1].id};
    const auto prepare = [&](const ProjectData& data, const std::vector<juce::String>& selected)
    {
        project.resetDocument(data); selectedTrackId = track.id; selectedClipId = clip.id;
        // resetDocument notifies asynchronously. Adopt that snapshot BEFORE
        // selecting: focusNote/focusClip otherwise prune IDs against the old
        // PianoRoll snapshot and the capability query correctly sees no notes.
        project.dispatchPendingMessages(); pianoRoll.diagnosticRefresh(); refreshProjectControls();
        pianoRoll.setFocusedTrack(track.id); pianoRoll.setFocusedClip(clip.id);
        pianoRoll.setSelectedNoteIds(selected); selectedNoteId = selected.empty() ? juce::String{} : selected.front();
        parameterMode = ParameterMode::pitchSmooth; refreshSelectedNoteParameter();
        const auto actualIds = pianoRoll.selectedNoteIds();
        juce::String queryError; const auto capable = project.canSetNotesModulation(actualIds, queryError);
        log += "prepare_selected=" + juce::String(int(actualIds.size())) + "/" + juce::String(int(selected.size()))
            + " capability=" + juce::String(capable ? 1 : 0) + " reason=" + queryError
            + " tooltip=" + smoothSlider.getTooltip().replace("\n", " | ") + "\n";
        check("prepare_keeps_requested_selection", std::set<juce::String>(actualIds.begin(), actualIds.end())
            == std::set<juce::String>(selected.begin(), selected.end()));
    };
    const auto amounts = [&](float a, float b)
    { const auto d = project.snapshot(); return d.tracks[0].clips[0].notes[0].modulation == a && d.tracks[0].clips[0].notes[1].modulation == b; };
    prepare(seed, {ids.front()});
    check("ordinary_unregistered_native_enabled", smoothSlider.isEnabled());
    check("default_direct_factor_100_not_correction_zero", smoothSlider.getValue() == 100 && smoothSlider.getMaximum() == 200);
    check("single_value_has_exactly_one_percent_suffix", smoothSlider.getTextFromValue(100) == "100%");
    for (const auto percent : {0, 50, 100, 200})
    {
        smoothSlider.setValue(percent, juce::sendNotificationSync);
        check("actual_slider_" + juce::String(percent), amounts(float(percent) / 100, .5f));
    }
    prepare(seed, ids);
    juce::Label* valueLabel = nullptr;
    for (int i = 0; i < smoothSlider.getNumChildComponents(); ++i)
        if (auto* label = dynamic_cast<juce::Label*>(smoothSlider.getChildComponent(i))) valueLabel = label;
    const auto mixedText = smoothSlider.getTextFromValue(smoothSlider.getValue());
    const auto actualText = valueLabel ? valueLabel->getText() : juce::String("missing-label");
    log += "mixed_bool=" + juce::String(modulationSelectionMixed ? 1 : 0)
        + " formatted=" + juce::JSON::toString(juce::var(mixedText), true)
        + " suffix=" + juce::JSON::toString(juce::var(smoothSlider.getTextValueSuffix()), true)
        + " actual_label=" + juce::JSON::toString(juce::var(actualText), true) + "\n";
    check("multi_selection_honest_mixed_marker", modulationSelectionMixed
        && mixedText == juce::String::fromUTF8("—") && actualText == juce::String::fromUTF8("—"));
    check("mixed_focus_marker_does_not_mean_zero", smoothSlider.getValueFromText(juce::String::fromUTF8("—")) == smoothSlider.getValue());
    if (valueLabel) valueLabel->setText("100%", juce::sendNotificationSync);
    check("typing_first_value_into_mixed_field_sets_every_note", valueLabel && amounts(1.f, 1.f));
    prepare(seed, ids);
    const auto fingerprint = project.contentFingerprint();
    smoothSlider.onDragStart();
    for (const auto percent : {20, 70, 150}) smoothSlider.setValue(percent, juce::sendNotificationSync);
    check("gesture_has_no_intermediate_model_writes", project.contentFingerprint() == fingerprint);
    smoothSlider.onDragEnd();
    check("gesture_sets_all_selected", amounts(1.5f, 1.5f));
    project.undo(); check("one_undo_restores_entire_gesture", project.contentFingerprint() == fingerprint && !project.canUndo());
    project.redo(); check("one_redo_restores_entire_gesture", amounts(1.5f, 1.5f));
    refreshSelectedNoteParameter();
    const auto unchanged = project.contentFingerprint(); const auto revision = project.revisionNumber();
    smoothSlider.onDragStart(); smoothSlider.onDragEnd();
    check("click_without_change_is_noop", project.contentFingerprint() == unchanged && project.revisionNumber() == revision);
    smoothSlider.onDragStart(); smoothSlider.setValue(10, juce::sendNotificationSync);
    pianoRoll.setSelectedNoteIds({ids.front()}); smoothSlider.onDragEnd();
    check("changed_selection_cancels_gesture", project.contentFingerprint() == unchanged);
    pianoRoll.setSelectedNoteIds(ids); refreshSelectedNoteParameter();
    smoothSlider.onDragStart(); smoothSlider.setValue(30, juce::sendNotificationSync);
    project.setNoteLabel(ids.front(), "author edit"); const auto author = project.contentFingerprint(); smoothSlider.onDragEnd();
    check("changed_revision_cancels_gesture", project.contentFingerprint() == author);
    const auto current = project.snapshot();
    check("source_reference_and_drift_unchanged", current.tracks[0].clips[0].nativeSourcePitch == source
        && source->size() == 401 && source->front().midi == 60
        && current.tracks[0].clips[0].notes[0].drift == .8f
        && current.tracks[0].clips[0].notes[0].pitchControlPoints.empty());
    const auto saved = root.getChildFile("modulation.hjpx"); ProjectModel cold;
    check("save_and_cold_read", project.save(saved, error) && cold.load(saved, error)
        && cold.snapshot().tracks[0].clips[0].notes[0].modulation == 1.5f
        && cold.snapshot().tracks[0].pitchAlgorithm == PitchAlgorithm::world
        && effectiveTrackType(cold.snapshot().tracks[0]) == TrackType::hachi);
    auto protectedSeed = seed; protectedSeed.tracks[0].clips[0].notes[1].pitchControlPoints = {{0,60,PitchCurveShape::linear},{1,61,PitchCurveShape::linear}};
    prepare(protectedSeed, ids); const auto protectedHash = project.contentFingerprint();
    check("mixed_supported_and_authored_selection_disabled_atomically", !smoothSlider.isEnabled()
        && smoothSlider.getTooltip().isNotEmpty());
    smoothSlider.setValue(0, juce::sendNotificationSync);
    check("disabled_slider_keeps_authored_curve_and_mod", project.contentFingerprint() == protectedHash);
    check("report_write", root.getChildFile("verification.txt").replaceWithText(log));
    std::cout << "native_modulation_inspector=" << ok << "|fixture=" << root.getFullPathName() << std::endl;
    return ok;
}

bool MainComponent::diagnosticJapanesePronunciationUi(const juce::File& output)
{
    const auto root = output.getChildFile("japanese-pronunciation-" + juce::Uuid().toString());
    if (root.createDirectory().failed()) return false;
    stopTimer(); audio.stop(); pianoRoll.setReadsVoicebankInBackground(false);
    bool ok = true; juce::String log;
    const auto check = [&](const juce::String& name, bool pass)
    { ok &= pass; log += name + "=" + (pass ? "PASS" : "FAIL") + "\n"; };
    using Mode = JapanesePronunciationMode;
    const auto convert = [](const char* text) { return convertJapanesePronunciation(juce::String::fromUTF8(text), Mode::kanaOnly); };
    check("shared_mora_alias_keeps_existing_Index_semantics", kanaMoraToRomaji(juce::String::fromUTF8("キャ")) == "kya"
        && kanaMoraToRomaji("u1") == "u1" && kanaMoraToRomaji("N") == "N" && kanaMoraToRomaji("ka na") == "ka na");
    check("offline_kana_long_vowel_sokuon_n", convert("キャーっん").output == "kya a cl n");
    check("mixed_custom_and_newlines_preserved", convert("u1 ナ\nN e1").output == "u1 na\nN e1");
    check("blank_rest_and_unknown_long_mark_honest", convert("").output.isEmpty() && convert("-").output == "-"
        && !convert("ー").supported() && convert("ー").output == juce::String::fromUTF8("ー"));
    check("kana_command_never_guesses_Kanji", !convert("東京").supported() && convert("東京").output == juce::String::fromUTF8("東京"));
    const auto system = convertJapanesePronunciation(juce::String::fromUTF8("東京"), Mode::systemReading);
    check("actual_optional_system_reading_or_honest_unavailable", system.supported()
        ? system.moraCount > 0 && system.output != system.input && system.reading.isNotEmpty()
        : system.output == system.input && system.diagnostic.isNotEmpty());
    log += "system_provider=" + system.provider + "\nreading=" + system.reading + "\noutput=" + system.output + "\ndiagnostic=" + system.diagnostic + "\n";
#if JUCE_WINDOWS
    const auto pump = [&]
    {
        MSG message{};
        for (int i = 0; i < 128 && PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE); ++i)
        { if (message.message == WM_QUIT) { PostQuitMessage(int(message.wParam)); break; } TranslateMessage(&message); DispatchMessageW(&message); }
        project.dispatchPendingMessages();
    };
    ProjectData data; TrackData track; track.id = "score"; track.trackType = TrackType::hachi; track.compose = true;
    track.pitchAlgorithm = PitchAlgorithm::nsfHifigan; ClipData clip; clip.id = "score-clip"; clip.durationSeconds = 1;
    NoteData note; note.id = "kana-note"; note.label = juce::String::fromUTF8("カナ"); note.durationSeconds = .5;
    note.pitchControlPoints = {{0,60,PitchCurveShape::linear},{.5,61,PitchCurveShape::linear}};
    note.contour = {{0,0,0,true},{.5,100,100,true}}; clip.notes = {note}; track.clips = {clip}; data.tracks = {track};
    project.resetDocument(data); selectedTrackId = track.id; selectedClipId = clip.id; selectedNoteId = note.id;
    pianoRoll.setFocusedTrack(track.id); pianoRoll.setFocusedClip(clip.id); pianoRoll.setSelectedNoteIds({note.id});
    const auto fingerprint = project.contentFingerprint(); const auto before = project.snapshot();
    check("native_raw_score_command_enabled_without_registration", japanesePronunciationAvailable());
    diagnosticChooseMenuItem(866);
    auto* dialog = dynamic_cast<juce::AlertWindow*>(juce::Component::getCurrentlyModalComponent());
    check("actual_kana_menu_opens_preview_without_model_write", dialog && project.contentFingerprint() == fingerprint);
    if (dialog) { dialog->exitModalState(1); for (int i = 0; i < 8; ++i) pump(); }
    const auto converted = project.snapshot();
    check("actual_confirm_converts_native_label_not_backend_or_pitch", converted.tracks[0].clips[0].notes[0].label == "ka na"
        && effectiveTrackType(converted.tracks[0]) == TrackType::hachi
        && converted.tracks[0].pitchAlgorithm == before.tracks[0].pitchAlgorithm
        && converted.tracks[0].clips[0].notes[0].id == note.id
        && converted.tracks[0].clips[0].notes[0].startSeconds == note.startSeconds
        && converted.tracks[0].clips[0].notes[0].durationSeconds == note.durationSeconds
        && converted.tracks[0].clips[0].notes[0].midiNote == note.midiNote
        && converted.tracks[0].clips[0].notes[0].pitchControlPoints.size() == 2
        && converted.tracks[0].clips[0].notes[0].contour.size() == 2);
    project.undo(); check("one_undo_restores_native_pronunciation", project.contentFingerprint() == fingerprint && !project.canUndo());
    diagnosticChooseMenuItem(867); dialog = dynamic_cast<juce::AlertWindow*>(juce::Component::getCurrentlyModalComponent());
    check("native_G2P_command_opens_without_backend_switch", dialog && effectiveTrackType(project.snapshot().tracks[0]) == TrackType::hachi);
    if (dialog) { dialog->exitModalState(0); for (int i = 0; i < 8; ++i) pump(); }
    check("cancel_leaves_project_unchanged", project.contentFingerprint() == fingerprint);
    data.tracks.front().compose=false; // stale dialog checks need no audio preparation
    for(int change=0;change<3;++change){
        project.resetDocument(data);project.dispatchPendingMessages();selectedTrackId=track.id;selectedClipId=clip.id;
        pianoRoll.setFocusedTrack(track.id);pianoRoll.setFocusedClip(clip.id);pianoRoll.setSelectedNoteIds({note.id});
        diagnosticChooseMenuItem(866);dialog=dynamic_cast<juce::AlertWindow*>(juce::Component::getCurrentlyModalComponent());
        if(!dialog)return false;
        if(change==0)pianoRoll.clearNoteSelection();
        if(change==1)selectedClipId="other";
        if(change==2)project.resetDocument(data);
        dialog->exitModalState(1);for(int i=0;i<8;++i)pump();
        check("stale_preview_no_write_"+juce::String(change),project.snapshot().tracks[0].clips[0].notes[0].label==note.label&&!project.canUndo());
    }
    for(int kind=0;kind<2;++kind){
        auto readOnly=data;readOnly.tracks[0].referenceOnly=kind==0;readOnly.tracks[0].scoreReferenceOnly=kind==1;
        project.resetDocument(readOnly);selectedTrackId=track.id;
        check("reference_not_editable_"+juce::String(kind),!japanesePronunciationAvailable());
    }
    const auto ust = root.getChildFile("native-kana.ust");
    const auto ustx = root.getChildFile("native-kana.ustx");
    check("owned_UST_USTX_fixtures", ust.replaceWithText(juce::String::fromUTF8(
        "[#VERSION]\nUST Version1.20\n[#SETTING]\nTempo=120\nTracks=1\nMode2=True\n[#0000]\nLength=480\nLyric=カナ\nNoteNum=60\nPBS=0;0\nPBW=200\nPBY=10\nPBM=s\n[#TRACKEND]\n"))
        && ustx.replaceWithText(juce::String::fromUTF8(
        "ustx_version: '0.8'\nresolution: 480\nname: Kana fixture\ntempos: [{position: 0, bpm: 120}]\ntracks: [{track_name: Native kana}]\nvoice_parts:\n- track_no: 0\n  position: 0\n  duration: 480\n  notes:\n  - {position: 0, duration: 480, tone: 60, lyric: カナ}\n")));
    for (const auto& score : {ust, ustx})
    {
        juce::String error, importedId; juce::StringArray warnings;
        project.resetDocument(ProjectData{});
        const auto imported = project.addUstFile(score, error, warnings, ProjectModel::UstImportMode::replaceProject,
            &importedId, 65001, TrackType::hachi);
        const auto importedData = project.snapshot();
        check("actual_native_" + score.getFileExtension() + "_import", imported && importedData.tracks.size() == 1
            && !importedData.tracks[0].clips.empty() && !importedData.tracks[0].clips[0].notes.empty());
        if (!imported || importedData.tracks.empty() || importedData.tracks[0].clips.empty() || importedData.tracks[0].clips[0].notes.empty()) continue;
        // Finish the import's pending view restore before selecting a target, as
        // the editor does before the next user gesture.
        project.dispatchPendingMessages();pianoRoll.diagnosticRefresh();
        const auto& importedTrack = importedData.tracks[0]; const auto& importedClip = importedTrack.clips[0]; const auto& importedNote = importedClip.notes[0];
        selectedTrackId = importedTrack.id; selectedClipId = importedClip.id; selectedNoteId = importedNote.id;
        pianoRoll.setFocusedTrack(selectedTrackId); pianoRoll.setFocusedClip(selectedClipId); pianoRoll.setSelectedNoteIds({selectedNoteId});
        check("native_score_tools_enabled", japanesePronunciationAvailable() && effectiveTrackType(importedTrack) == TrackType::hachi);
        diagnosticChooseMenuItem(866); dialog = dynamic_cast<juce::AlertWindow*>(juce::Component::getCurrentlyModalComponent());
        if (dialog) { dialog->exitModalState(1); for (int i = 0; i < 8; ++i) pump(); }
        const auto resultData = project.snapshot(); const auto& resultTrack = resultData.tracks[0]; const auto& resultNote = resultTrack.clips[0].notes[0];
        auto expected = importedNote; expected.label = "ka na";
        check("imported_score_actual_conversion_keeps_backend_timing_ID_PB_CP", dialog && resultNote.label == "ka na"
            && resultTrack.trackType == importedTrack.trackType && resultTrack.pitchAlgorithm == importedTrack.pitchAlgorithm
            && resultTrack.nativeNsfAudio == importedTrack.nativeNsfAudio && resultTrack.utauMode == importedTrack.utauMode
            && resultNote.id == expected.id && resultNote.startSeconds == expected.startSeconds
            && resultNote.durationSeconds == expected.durationSeconds && resultNote.midiNote == expected.midiNote
            && resultNote.pitchControlPoints.size() == expected.pitchControlPoints.size() && resultNote.contour.size() == expected.contour.size());
        bool samePoints = resultNote.pitchControlPoints.size() == importedNote.pitchControlPoints.size();
        for (std::size_t i = 0; samePoints && i < resultNote.pitchControlPoints.size(); ++i)
            samePoints = resultNote.pitchControlPoints[i].timeSeconds == importedNote.pitchControlPoints[i].timeSeconds
                && resultNote.pitchControlPoints[i].targetMidi == importedNote.pitchControlPoints[i].targetMidi
                && resultNote.pitchControlPoints[i].shape == importedNote.pitchControlPoints[i].shape;
        check("imported_score_pitch_points_exactly_unchanged", samePoints);
    }
#endif
    const auto written = root.getChildFile("verification.txt").replaceWithText(log);
    std::cout << "japanese_pronunciation_ui=" << ok << "|fixture=" << root.getFullPathName() << std::endl;
    return ok && written;
}
}
