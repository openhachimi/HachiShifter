#pragma once
#include "../MelodyneWorkflow.h"
#include "../AudioEngine.h"
#include "../PianoRollComponent.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <iostream>
#if JUCE_WINDOWS
#include <windows.h>
#endif

namespace hachi
{
// Reference pairing and partial-cut alignment, driven through the real Model.
// The fixture owns its recording (synthetic sine, no NN, no external audio).
inline bool runMelodyneWorkflowSmoke(const juce::File& output)
{
    if (output.createDirectory().failed()) return false;
    bool ok = true; juce::String log, error;
    const auto check = [&](const char* name, bool pass)
    { ok &= pass; log += juce::String(pass ? "PASS " : "FAIL ") + name + " | " + error + "\n"; error.clear(); };
    const auto near = [](double a, double b) { return std::abs(a - b) < 2.e-6; };

    const auto folder = output.getChildFile("melodyne-fixture");
    if (folder.createDirectory().failed()) return false;
    const auto file = folder.getChildFile("take.wav");
    {
        juce::WavAudioFormat wav; auto stream = file.createOutputStream();
        if (!stream) return false;
        std::unique_ptr<juce::AudioFormatWriter> writer(wav.createWriterFor(stream.get(), 48000, 1, 24, {}, 0));
        if (!writer) return false; stream.release();
        juce::AudioBuffer<float> samples(1, 96000);
        for (int i = 0; i < 96000; ++i)
            samples.setSample(0, i, static_cast<float>(.2 * std::sin(i * 2 * juce::MathConstants<double>::pi * 220.0 / 48000)));
        check("own_source_written", writer->writeFromAudioSampleBuffer(samples, 0, 96000));
        writer.reset();
    }

    const auto build = [&file]
    {
        ProjectData data; TrackData reference, tuned, other;
        reference.id = "ref"; reference.name = "Vocal"; reference.compose = true; reference.referenceOnly = true;
        tuned.id = "tuned"; tuned.name = "Vocal (tuned)"; tuned.compose = true;
        tuned.pitchAlgorithm = PitchAlgorithm::world; tuned.normalizeVolume = false;
        tuned.volume = .1f; tuned.allowNativeAudioOverlap = true;
        other.id = "other"; other.name = "Other"; other.compose = true;
        ClipData clip; clip.id = "c1"; clip.sourceFile = file;
        clip.startSeconds = 1;
        // The native clip is LONGER than the note so a partial-cut move has real
        // room on both sides; a note flush against the clip edge cannot move.
        clip.sourceDurationSeconds = 2.4; clip.durationSeconds = 2.4;
        clip.sourceTimeMap = {{0,0},{2.4,2.4}};
        NoteData note; note.id = "n1"; note.label = "baip"; note.durationSeconds = 1.2; note.midiNote = 57;
        note.startSeconds = 0.6; note.sourceMidiCenter = 57; note.sourcePitchMeasured = true;
        note.utauAutoPitchTransition = false;
        // Same native source shape as the established, verified move fixtures:
        // relative native source range plus an explicit consonant/vowel split.
        note.nativeSourceStartSeconds = 0.6;
        note.nativeSourceEndSeconds = 1.8;
        note.nativeSegments = {{"c", "baip", NativeSegmentRole::consonant, 0, 0.1},
                               {"v", "baip", NativeSegmentRole::vowel, 0.1, 1.2}};
        note.consonantSeconds = 0.1;
        for (int i = 0; i <= 240; ++i) note.contour.push_back({i * .005, 0.f, 0.f, true});
        bindNativeNoteSource(note, clip);
        clip.notes = {note};
        clip.nativeSourcePitch = nativeSourcePitchReference(clip.notes, [](double t) { return t; });
        clip.nativeSourcePitchComplete = true;
        tuned.clips = {clip};
        ClipData refClip = clip; refClip.id = "c2";
        // The reference copy must not reuse the tuned note's id, or the model
        // sees two owners for one selection and correctly refuses the move.
        for (auto& n : refClip.notes) n.id = "n1-ref";
        reference.clips = {refClip};
        data.tracks = {reference, tuned, other};
        return data;
    };
    ProjectModel model; model.resetDocument(build());
    // Alignment targets are ABSOLUTE seconds (clip origin + note offset).
    const auto baselineNoteStart = [&]
    { const auto s = model.snapshot(); return s.tracks[1].clips[0].startSeconds
        + s.tracks[1].clips[0].notes[0].startSeconds; }();

    // ---- automatic pairing from the track name ------------------------------
    {
        const auto pair = pairTunedWithReference(model.snapshot(), "tuned");
        check("name_pairing_finds_reference", pair.ready && pair.referenceTrackId == "ref");
        check("pairing_does_not_change_project", model.revisionNumber() == 1);
    }
    // ---- explicit pairing wins ---------------------------------------------
    {
        const auto pair = pairTunedWithReference(model.snapshot(), "tuned", "other");
        check("explicit_reference_wins", pair.ready && pair.referenceTrackId == "other");
    }
    // ---- no name convention: unresolved instead of guessed ------------------
    {
        auto ambiguous = build();
        ambiguous.tracks[1].name = "Untitled";
        ProjectModel other; other.resetDocument(ambiguous);
        const auto pair = pairTunedWithReference(other.snapshot(), "tuned");
        check("unresolved_pairing_is_reported_not_guessed", !pair.ready && pair.reason.isNotEmpty());
    }
    // ---- self reference rejected -------------------------------------------
    {
        const auto pair = pairTunedWithReference(model.snapshot(), "tuned", "tuned");
        check("self_reference_rejected", !pair.ready);
        check("model_rejects_self_reference", !model.setTrackReference("tuned", "tuned", error));
    }
    // ---- model pairing commits one undo and no audio change ----------------
    {
        const auto before = model.revisionNumber();
        check("model_pairs_reference", model.setTrackReference("tuned", "ref", error));
        check("pairing_is_persisted_field", model.snapshot().tracks[1].referenceTrackId == "ref");
        check("pairing_is_one_undo", model.revisionNumber() == before + 1);
        check("topology_unchanged_by_pairing",
            model.snapshot().tracks[1].clips.size() == 1
            && model.snapshot().tracks[1].clips[0].notes.size() == 1);
        check("pairing_repeat_is_noop", model.setTrackReference("tuned", "ref", error)
            && model.revisionNumber() == before + 1);
        check("pairing_undo_restores_empty", model.undo()
            && model.snapshot().tracks[1].referenceTrackId.isEmpty());
        model.redo();
    }
    // ---- pure real-audio role swap: one undo, codec roundtrip, no note rewrite ----
    {
        auto roles=build(); roles.tracks[0].referenceOnly=true; roles.tracks[0].compose=false;
        roles.tracks[1].compose=true; roles.tracks[1].referenceTrackId="ref";
        ProjectModel roleModel;roleModel.resetDocument(roles);
        const auto before=roleModel.snapshot();const auto fingerprint=roleModel.contentFingerprint();
        const auto revision=roleModel.revisionNumber();juce::String roleError;
        check("role_model_swap_commits_one_undo",roleModel.swapReferenceTrackRoles("tuned","ref",roleError)
            &&roleModel.revisionNumber()==revision+1);
        const auto swapped=roleModel.snapshot();
        check("role_model_swap_reverses_pair_direction_without_note_rewrite",
            swapped.tracks[0].referenceTrackId=="tuned"&&!swapped.tracks[0].referenceOnly&&swapped.tracks[0].compose
            &&swapped.tracks[1].referenceOnly&&!swapped.tracks[1].compose&&swapped.tracks[1].referenceTrackId.isEmpty()
            &&swapped.tracks[0].clips[0].notes[0].id==before.tracks[0].clips[0].notes[0].id
            &&swapped.tracks[1].clips[0].notes[0].id==before.tracks[1].clips[0].notes[0].id
            &&swapped.tracks[0].clips[0].notes[0].midiNote==before.tracks[0].clips[0].notes[0].midiNote);
        const auto file=output.getChildFile("model-role-swap.hjpx");ProjectModel cold;juce::String saveError;
        check("role_model_swap_cold_read",roleModel.save(file,saveError)&&cold.load(file,saveError)
            &&cold.snapshot().tracks[0].referenceTrackId=="tuned"&&!cold.snapshot().tracks[0].referenceOnly&&cold.snapshot().tracks[0].compose
            &&cold.snapshot().tracks[1].referenceOnly&&!cold.snapshot().tracks[1].compose);
        check("role_model_swap_undo_restores_exact_pair",roleModel.undo()&&roleModel.contentFingerprint()==fingerprint);
        auto shared=roles;shared.tracks.push_back(roles.tracks[0]);shared.tracks.back().id="third";shared.tracks.back().referenceTrackId="ref";
        ProjectModel blocked;blocked.resetDocument(shared);
        check("role_model_swap_rejects_shared_reference",!blocked.swapReferenceTrackRoles("tuned","ref",roleError));
        auto score=roles;score.tracks[0].scoreReferenceOnly=true;score.tracks[0].referenceOnly=false;
        ProjectModel scoreModel;scoreModel.resetDocument(score);
        check("role_model_swap_rejects_score_reference",!scoreModel.swapReferenceTrackRoles("tuned","ref",roleError));
    }
    // ---- limited soft/hard separation authority ----
    {
        auto separation=build();auto& clip=separation.tracks[1].clips[0];
        auto a=clip.notes[0];a.id="sep-a";a.startSeconds=.2;a.durationSeconds=.5;a.connectedToNext=true;
        auto b=a;b.id="sep-b";b.startSeconds=.7;b.connectedToPrevious=true;b.connectedToNext=false;
        clip.notes={a,b};ProjectModel sep;sep.resetDocument(separation);juce::String sepError;const auto rev=sep.revisionNumber();
        check("soft_to_hard_separation_one_undo",sep.setNativeSeparationHard("sep-a","sep-b",true,sepError)
            &&sep.revisionNumber()==rev+1&&!sep.snapshot().tracks[1].clips[0].notes[0].connectedToNext);
        check("hard_to_soft_allowed_when_originally_soft",sep.setNativeSeparationHard("sep-a","sep-b",false,sepError)
            &&sep.snapshot().tracks[1].clips[0].notes[0].connectedToNext);
        check("hard_to_soft_undo_restores_hard",sep.undo()&&!sep.snapshot().tracks[1].clips[0].notes[0].connectedToNext);
        const auto savedSeam = output.getChildFile("hardened-separation.hjpx");
        ProjectModel reopened;
        check("hard_seam_restores_after_cold_read", sep.save(savedSeam, sepError) && reopened.load(savedSeam, sepError)
            && reopened.setNativeSeparationHard("sep-a", "sep-b", false, sepError));

        auto fourNotes = separation;
        auto& four = fourNotes.tracks[1].clips[0].notes;
        auto c = a; c.id = "sep-c"; c.startSeconds = 1.2;
        auto d = b; d.id = "sep-d"; d.startSeconds = 1.7;
        four.push_back(c);
        four.push_back(d);
        ProjectModel independentSeams;
        independentSeams.resetDocument(fourNotes);
        const bool hardened = independentSeams.setNativeSeparationHard("sep-a", "sep-b", true, sepError)
            && independentSeams.setNativeSeparationHard("sep-c", "sep-d", true, sepError);
        const auto beforeRejectedRestore = independentSeams.contentFingerprint();
        const auto beforeRejectedRevision = independentSeams.revisionNumber();
        check("adjacent_hardened_seams_cannot_restore_unrelated_boundary", hardened
            && !independentSeams.setNativeSeparationHard("sep-b", "sep-c", false, sepError)
            && independentSeams.revisionNumber() == beforeRejectedRevision
            && independentSeams.contentFingerprint() == beforeRejectedRestore);
        check("original_seams_restore_independently", independentSeams.setNativeSeparationHard("sep-a", "sep-b", false, sepError)
            && independentSeams.setNativeSeparationHard("sep-c", "sep-d", false, sepError));
        auto hardOrigin=separation;hardOrigin.tracks[1].clips[0].notes[0].softSeparationOriginally=false;hardOrigin.tracks[1].clips[0].notes[0].connectedToNext=false;hardOrigin.tracks[1].clips[0].notes[1].connectedToPrevious=false;ProjectModel refused;refused.resetDocument(hardOrigin);
        check("hard_separation_without_soft_origin_refused",!refused.setNativeSeparationHard("sep-a","sep-b",false,sepError));
        ProjectModel moved; moved.resetDocument(separation); const auto moveBefore=moved.contentFingerprint();
        check("unchanged_separation_does_not_create_undo", !moved.moveNativeSeparation("sep-a", "sep-b", clip.startSeconds + .7, sepError)
             && moved.contentFingerprint() == moveBefore && !moved.canUndo());
         check("separation_boundary_drag_moves_one_undo",moved.moveNativeSeparation("sep-a","sep-b",clip.startSeconds + .82,sepError)
            &&std::abs(moved.snapshot().tracks[1].clips[0].notes[0].durationSeconds-.62)<1.e-6
            &&std::abs(moved.snapshot().tracks[1].clips[0].notes[1].startSeconds-.82)<1.e-6
            &&moved.undo()&&moved.contentFingerprint()==moveBefore);
        clip.notes.front().materialAudioId = "registered-source";
        ProjectModel registered;
        registered.resetDocument(separation);
        const auto registeredBefore = registered.contentFingerprint();
        check("separation_move_refuses_registered_material_without_edit",
            !registered.moveNativeSeparation("sep-a", "sep-b", clip.startSeconds + .82, sepError)
            && sepError.isNotEmpty() && !registered.canUndo()
            && registered.contentFingerprint() == registeredBefore);
        auto trill = separation;
        auto& trillNote = trill.tracks[1].clips[0].notes[0];
        trillNote.id = "trill"; trillNote.durationSeconds = 1.2; trillNote.consonantSeconds = .05;
        trillNote.materialAudioId.clear(); trillNote.materialRegionId.clear();
        trillNote.contour = {{0., 0.f, 0.f, true}, {.2, 40.f, 40.f, true}, {.4, -35.f, -35.f, true}, {.6, 45.f, 45.f, true}, {.8, -40.f, -40.f, true}, {1.2, 0.f, 0.f, true}};
        auto& trillClip = trill.tracks[1].clips[0];
        trillClip.notes.resize(1);
        trillClip.notes.front().connectedToNext = false;
        trillClip.notes.front().connectedToPrevious = false;
        trill.tracks[1].volume = 1.f;
        const auto renderTrill = [&](const ProjectData& data, const char* name) {
            AudioEngine engine; engine.syncProject(data);
            for (int i = 0; i < 1500 && engine.renderProgress(); ++i) juce::Thread::sleep(10);
            const auto start = trillClip.startSeconds + trillClip.notes.front().startSeconds;
            const auto dest = output.getChildFile(name);
            if (!engine.exportWav(dest,error,"tuned",start,start+1.2,{48000,1,24})) return false;
            juce::WavAudioFormat wav; auto stream = dest.createInputStream();
            std::unique_ptr<juce::AudioFormatReader> reader(stream ? wav.createReaderFor(stream.release(),true) : nullptr);
            juce::AudioBuffer<float> pcm(1,57600);
            return reader && reader->lengthInSamples == 57600
                && reader->read(&pcm,0,57600,0,true,false) && pcm.getRMSLevel(0,0,57600) > .001f;
        };
        ProjectModel trillModel; trillModel.resetDocument(trill);
        check("trill_audio_before", renderTrill(trillModel.snapshot(),"trill-before.wav"));
        const auto trillBefore = trillModel.contentFingerprint(); const auto trillRevision = trillModel.revisionNumber();
        const auto trillCreated = trillModel.separateNotesAsTrills({"trill"});
        check("trill_audio_after", !trillCreated.empty() && renderTrill(trillModel.snapshot(),"trill-after.wav"));
        check("separate_notes_as_trills_finds_pitch_peaks_and_valleys", trillCreated.size() >= 3
            && trillModel.revisionNumber() == trillRevision + 1
            && trillModel.undo() && trillModel.contentFingerprint() == trillBefore);
    }
    // ---- actual component gray-blob double-click, dispatched asynchronously ----
#if JUCE_WINDOWS
    {
        auto roles=build();roles.tracks[0].referenceOnly=true;roles.tracks[0].compose=false;
        roles.tracks[1].compose=true;roles.tracks[1].referenceTrackId="ref";
        roles.tracks[1].clips[0].notes[0].midiNote = 61.f;
        ProjectModel roleModel;roleModel.resetDocument(roles);I18n roleStrings;roleStrings.setLanguage(I18n::Language::enUS);
        PianoRollComponent roll(roleModel,roleStrings);roll.setFocusedTrack("tuned");roll.setPixelsPerSecond(400);roll.setRowHeight(24);roll.setSize(1200,3400);roll.diagnosticRefresh();
        const auto frame = juce::Rectangle<int>(610, int(roll.diagnosticYForMidi(63)) - 35, 600, 265)
            .getIntersection(roll.getLocalBounds());
        const auto capture = [&] { return roll.createComponentSnapshot(frame, true, 1.f, juce::SoftwareImageType{}); };
        const auto save = [&](const char* name, const juce::Image& image) {
            auto stream = output.getChildFile(name).createOutputStream();
            return image.isValid() && stream && juce::PNGImageFormat().writeImageToStream(image, *stream);
        };
        const auto beforeSwap = capture();
        const auto rev = roleModel.revisionNumber();int callbacks=0;juce::String roleError;
        roll.onReferenceRoleSwap=[&](const juce::String& edit,const juce::String& ref){++callbacks;roleModel.swapReferenceTrackRoles(edit,ref,roleError);};
        const auto p=roll.diagnosticAudioReferenceBlobBounds(0).getCentre();
        const auto ev=juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(),p,juce::ModifierKeys::leftButtonModifier,0,0,0,0,0,&roll,&roll,juce::Time::getCurrentTime(),p,juce::Time::getCurrentTime(),2,false);
        roll.mouseDoubleClick(ev);
        const auto pump=[&]{MSG msg{};for(int i=0;i<128&&PeekMessageW(&msg,nullptr,0,0,PM_REMOVE);++i){TranslateMessage(&msg);DispatchMessageW(&msg);}roleModel.dispatchPendingMessages();};
        const auto until=juce::Time::getMillisecondCounterHiRes()+250.;while(juce::Time::getMillisecondCounterHiRes()<until){pump();juce::Thread::sleep(2);}pump();
        const auto swapped=roleModel.snapshot();
        check("gray_blob_double_click_real_component_async_swap",callbacks==1&&roleModel.revisionNumber()==rev+1
            &&swapped.tracks[0].referenceTrackId=="tuned"&&!swapped.tracks[0].referenceOnly
            &&swapped.tracks[1].referenceOnly);
        roll.setFocusedTrack("ref");
        roll.diagnosticRefresh();
        const auto afterSwap = capture();
        const auto afterBlob = roll.diagnosticAudioReferenceBlobBounds(0);
        check("role_swap_captures_both_visible_states", frame.contains(p.roundToInt())
            && !afterBlob.isEmpty() && frame.contains(afterBlob.getCentre().roundToInt())
            && save("01-audio-role-before.png", beforeSwap)
            && save("02-audio-role-after.png", afterSwap));
    }
#else
    check("gray_blob_double_click_real_component_async_swap",false);
#endif
    // ---- partial-cut alignment: rigid move, no new cut ----------------------
    {
        PartialCutAlignmentRequest request;
        request.noteIds = {"n1"};
        request.targetStartSeconds = baselineNoteStart - 0.20;
        request.keepFollowingGap = true;
        const auto plan = planPartialCutAlignment(model, request);
        check("alignment_plan_ready", plan.ready);
        check("alignment_delta_computed", std::abs(plan.appliedDeltaSeconds + 0.20) < 1e-9);
        check("alignment_scope_is_exact", plan.noteIds.size() == 1 && plan.noteIds[0] == "n1");
        const auto clipsBefore = model.snapshot().tracks[1].clips.size();
        // Prove the fixture is genuinely movable through the model authority; a
        // fixture that cannot move would make a passing plan meaningless.
        const auto direct = model.moveNativeNotes({"n1"}, -0.20, 0, &error);
        check("fixture_note_is_movable", direct);
        if (direct) { model.undo(); model.dispatchPendingMessages(); }
        const auto moved = applyPartialCutAlignment(model, plan, error);
        if (!moved) log += "plan_move_error=" + error + "\n";
        check("alignment_applies_through_model_move", moved);
        const auto after = model.snapshot();
        const auto afterStart = after.tracks[1].clips[0].startSeconds
            + after.tracks[1].clips[0].notes[0].startSeconds;
        check("alignment_moved_the_note", moved && std::abs(afterStart - (baselineNoteStart - 0.20)) < 2.e-3);
        check("alignment_never_creates_a_cut", after.tracks[1].clips.size() == clipsBefore);
        check("alignment_never_drops_the_note", after.tracks[1].clips[0].notes.size() == 1);
        check("alignment_is_one_undo", model.undo()
            && std::abs((model.snapshot().tracks[1].clips[0].startSeconds
                + model.snapshot().tracks[1].clips[0].notes[0].startSeconds) - baselineNoteStart) < 2.e-3);
        model.redo();
    }
    // ---- already aligned is a no-op ---------------------------------------
    {
        PartialCutAlignmentRequest request;
        request.noteIds = {"n1"};
        const auto at = model.snapshot().tracks[1].clips[0].startSeconds
            + model.snapshot().tracks[1].clips[0].notes[0].startSeconds;
        request.targetStartSeconds = at;
        const auto plan = planPartialCutAlignment(model, request);
        const auto revision = model.revisionNumber();
        check("already_aligned_is_noop", plan.ready && applyPartialCutAlignment(model, plan, error)
            && model.revisionNumber() == revision);
    }
    // ---- missing note / empty selection are refused ------------------------
    {
        PartialCutAlignmentRequest request;
        request.noteIds = {"does-not-exist"};
        const auto plan = planPartialCutAlignment(model, request);
        check("missing_note_refused", !plan.ready && plan.reason.isNotEmpty());
        PartialCutAlignmentRequest empty;
        check("empty_selection_refused", !planPartialCutAlignment(model, empty).ready);
    }
    // ---- structural re-spacing is not partial-cut alignment ----------------
    {
        PartialCutAlignmentRequest request;
        request.noteIds = {"n1"};
        request.targetStartSeconds = 0.0;
        request.keepFollowingGap = false;
        const auto plan = planPartialCutAlignment(model, request);
        check("structural_respacing_refused", !plan.ready && plan.reason.isNotEmpty());
    }
    std::cout << log;
    output.getChildFile("melodyne-workflow.txt").replaceWithText(log);
    return ok;
}
}
