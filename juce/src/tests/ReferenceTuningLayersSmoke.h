#pragma once
#include "../ProjectModel.h"
#include "../PianoRollComponent.h"
#include "../MelodyneWorkflow.h"
#include <iostream>
namespace hachi
{
// Reference/tuning layering regression. Uses the real Model, real UST import and
// the real alignment/move authorities; no alternate placer and no audio device.
inline bool runReferenceTuningLayersSmoke(const juce::File& output)
{
    if(output.createDirectory().failed())return false;bool ok=true;juce::String log;
    const auto check=[&](const char* name,bool pass){ok&=pass;log+=juce::String(name)+"="+(pass?"PASS":"FAIL")+"\n";std::cout<<name<<"="<<pass<<std::endl;};
    const auto ust=output.getChildFile("layers.ust");
    ust.replaceWithText("#NAME=layers\n#TONE100\n#TEMPO=120\n"
        "[#0000]\nLength=240\nLyric=a\nNoteNum=60\n"
        "[#0240]\nLength=240\nLyric=i\nNoteNum=62\n");
    ProjectModel model;juce::String error;juce::StringArray warnings;
    juce::String imported;
    check("real_ust_import",model.addUstFile(ust,error,warnings,ProjectModel::UstImportMode::replaceProject,&imported,0,TrackType::hachi)&&imported.isNotEmpty());
    const auto before=model.snapshot();
    const auto referenceNotes=before.tracks.front().clips.front().notes;
    check("imported_notes_present",referenceNotes.size()==2&&referenceNotes[0].label=="a");
    const auto tuning=model.createScoreReferenceLayers(imported,"Tuning layer",error);
    check("tuning_layer_created",tuning.isNotEmpty());
    const auto layered=model.snapshot();
    check("two_layers_exist",layered.tracks.size()==2);
    const TrackData* reference=nullptr;const TrackData* tuned=nullptr;
    for(const auto& t:layered.tracks){if(t.id==imported)reference=&t;if(t.id==tuning)tuned=&t;}
    check("reference_is_read_only_lane",reference&&reference->scoreReferenceOnly&&!reference->compose);
    check("reference_keeps_original_notes",reference&&reference->clips.front().notes.size()==2
        &&reference->clips.front().notes[0].label==referenceNotes[0].label
        &&std::abs(reference->clips.front().notes[0].startSeconds-referenceNotes[0].startSeconds)<1.e-9);
    check("reference_never_renders_audio",reference&&!trackShowsAllNativeRegions(*reference));
    check("tuning_layer_is_editable_and_paired",tuned&&tuned->compose&&!tuned->scoreReferenceOnly
        &&tuned->referenceTrackId==imported&&!trackIsDiffSinger(*tuned));
    check("tuning_layer_starts_empty",tuned&&tuned->clips.empty());
    check("pairing_reported_by_model",model.scoreReferenceFor(layered,tuning)==reference);
    {
        ProjectModel pitchModel;
        pitchModel.resetDocument(layered);
        const auto referencePitch = pitchModel.snapshot().tracks.front().referencePitchHz;
        juce::String pitchError;
        const auto savedPitch = output.getChildFile("reference-pitch-layers.hjpx");
        ProjectModel reopened;
        check("reference_pitch_changes_only_tuning_and_survives_reopen",
            pitchModel.setReferencePitchHz(442.) && pitchModel.save(savedPitch, pitchError)
            && reopened.load(savedPitch, pitchError)
            && reopened.snapshot().tracks.size() == 2
            && reopened.snapshot().tracks[0].referencePitchHz == referencePitch
            && reopened.snapshot().tracks[1].referencePitchHz == 442.);
        ProjectModel newPair;
        newPair.resetDocument(before);
        const bool pitchSet = newPair.setReferencePitchHz(443.);
        const auto newTuningId = newPair.createScoreReferenceLayers(imported, "Tuning", pitchError);
        const auto newTracks = newPair.snapshot().tracks;
        check("new_tuning_lane_inherits_project_reference_pitch", pitchSet && newTuningId.isNotEmpty()
            && newTracks.size() == 2 && newTracks[1].id == newTuningId && newTracks[1].referencePitchHz == 443.);
    }
    // Reference must never be an automatic-material scope.
    check("reference_not_automatic_material_scope",reference&&!trackShowsAllNativeRegions(*reference));
    if (reference && !reference->clips.empty() && reference->clips.front().notes.size() == 2)
    {
        const auto& clip = reference->clips.front();
        const auto& first = clip.notes.front();
        const auto& second = clip.notes.back();
        const auto originalHash = model.contentFingerprint();
        const auto originalRevision = model.revisionNumber();
        juce::String rejected;
        auto pairingFixture = layered;
        TrackData alternate;
        alternate.id = "alternate-reference";
        pairingFixture.tracks.push_back(std::move(alternate));
        ProjectModel pairing;
        pairing.resetDocument(std::move(pairingFixture));
        const auto pairingBefore = pairing.contentFingerprint();
        check("imported_pair_rejects_manual_reassignment",
            !pairing.setTrackReference(reference->id, tuning, rejected)
            && !pairing.setTrackReference(tuning, "alternate-reference", rejected)
            && !pairing.setTrackReference("alternate-reference", reference->id, rejected)
            && pairing.setTrackReference(tuning, reference->id, rejected)
            && pairing.contentFingerprint() == pairingBefore && !pairing.canUndo());
        model.setTrackName(reference->id, "Changed reference");
        model.setTrackReferenceOnly(reference->id, true);
        model.setTrackCompose(reference->id, true);
        model.setTrackMuted(reference->id, true);
        model.setTrackSolo(reference->id, true);
        model.setTrackVolume(reference->id, .25f);
        model.setTrackPan(reference->id, .5f);
        model.setNoteLabel(first.id, "edited");
        model.setNoteLabels({{second.id, "edited too"}});
        model.updateNotePitchCentres({first.id}, [](const auto&, const auto&) { return 72.f; });
        check("reference_refuses_direct_pitch_curve", !model.setNotePitchCurve(first.id, {{0., 72.f}}));
        check("reference_refuses_separation_type_edit", !model.setNativeSeparationHard(first.id, second.id, true, rejected)
            && rejected == "The score reference is read-only");
        check("reference_refuses_separation_move", !model.moveNativeSeparation(first.id, second.id, .2, rejected)
            && rejected == "The score reference is read-only");
        model.insertGapBeforeNote(second.id, .25);
        model.removeNotesRippling({first.id});
        model.removeNote(first.id);
        model.removeClip(clip.id);
        const auto middle = clip.startSeconds + clip.durationSeconds * .5;
        check("reference_clip_rejects_split_and_trim", model.splitClip(clip.id, middle).isEmpty()
            && !model.trimClip(clip.id, clip.startSeconds + clip.durationSeconds + 1., .25));
        model.resizeClip(clip.id, clip.startSeconds + .25, clip.durationSeconds * 2.);
        model.setClipGain(clip.id, .25f);
        model.setClipFades(clip.id, .05, .05);
        model.setClipMuted(clip.id, true);
        model.setClipGainEnvelope(clip.id, {{0., -6.f}});
        check("reference_clip_rejects_analysis", !model.setClipAudioAnalysis(clip.id, {first}));
        check("direct_reference_edits_leave_project_and_undo_unchanged",
            model.contentFingerprint() == originalHash && model.revisionNumber() == originalRevision);
    }
    // A tuning-layer note may be drawn/inserted and the reference stays untouched.
    const auto tuningClip=model.addEmptyTuningClip(tuning,0.0,2.0);
    check("tuning_layer_accepts_new_clip",tuningClip.isNotEmpty());
    const auto noteId=model.addNote(tuningClip,0.5,0.25,60.f);
    check("tuning_layer_accepts_dropped_note",noteId.isNotEmpty());
    if (reference && !reference->clips.empty() && tuningClip.isNotEmpty())
    {
        const auto referenceClip = reference->clips.front().id;
        const auto beforeMove = model.contentFingerprint();
        const auto beforeRevision = model.revisionNumber();
        model.moveClips({referenceClip}, .25, 0);
        model.moveClips({referenceClip}, .25, 1);
        model.moveClips({tuningClip}, .25, -1);
        model.moveClips({referenceClip, tuningClip}, .25, 0);
        check("score_reference_clip_moves_refused_atomically", model.contentFingerprint() == beforeMove
            && model.revisionNumber() == beforeRevision);
        model.moveClips({tuningClip}, .25, 0);
        check("tuning_clip_can_still_move_and_undo", model.revisionNumber() == beforeRevision + 1
            && model.undo() && model.contentFingerprint() == beforeMove);
    }
    const auto afterEdit=model.snapshot();
    for(const auto& t:afterEdit.tracks)if(t.id==imported)
        check("reference_unchanged_by_tuning_edit",t.clips.front().notes.size()==2&&t.scoreReferenceOnly);
    check("tuning_note_present",[&]{for(const auto& t:afterEdit.tracks)if(t.id==tuning)for(const auto& c:t.clips)
        for(const auto& n:c.notes)if(n.id==noteId)return true;return false;}());
    // Alignment on the tuning layer goes through the existing partial-cut move
    // authority: one undo, and the reference is still untouched.
    const auto revision=model.revisionNumber();
    const auto beforeAlign=model.contentFingerprint();
    PartialCutAlignmentRequest request;request.noteIds={noteId};request.targetStartSeconds=0.75;
    const auto plan=planPartialCutAlignment(model,request);
    check("tuning_layer_partial_cut_alignment_ready",plan.ready&&std::abs(plan.appliedDeltaSeconds-0.25)<1.e-9);
    check("alignment_applies_as_one_edit",applyPartialCutAlignment(model,plan,error)&&model.revisionNumber()==revision+1);
    // Undo is its own edit, so compare content rather than the monotonic revision.
    check("alignment_undo_restores",model.undo()&&model.contentFingerprint()==beforeAlign);
    // Persistence: reference/tuning roles and pairing survive a cold read.
    const auto saved=output.getChildFile("layers.hjpx");
    check("layered_project_saves",model.save(saved,error));
    ProjectModel cold;juce::String coldError;
    const bool loaded=cold.load(saved,coldError);
    check("layered_project_cold_loads",loaded);
    if(loaded)
    {
        const auto data=cold.snapshot();const TrackData* coldReference=nullptr;const TrackData* coldTuned=nullptr;
        for(const auto& t:data.tracks){if(t.id==imported)coldReference=&t;if(t.id==tuning)coldTuned=&t;}
        check("cold_reference_role_persisted",coldReference&&coldReference->scoreReferenceOnly&&!coldReference->compose);
        check("cold_pairing_persisted",coldTuned&&coldTuned->referenceTrackId==imported);
        check("cold_reference_still_not_rendered",coldReference&&!trackShowsAllNativeRegions(*coldReference));
    }
    // Re-importing must not silently mutate an existing reference lane.
    juce::String secondError;const auto refused=model.createScoreReferenceLayers(imported,"Again",secondError);
    check("already_reference_cannot_be_reused_as_import_lane",refused.isEmpty()&&secondError.isNotEmpty());
    // UTAU-style click input: a reference note resolves to its own geometry, and
    // a tuning-layer note can be created from it without touching the reference.
    I18n strings;PianoRollComponent roll(model,strings);
    roll.setFocusedTrack(tuning);roll.diagnosticRefresh();
    const auto refInfo=roll.referenceNote(referenceNotes[0].id);
    check("reference_note_geometry_available_for_click_input",refInfo.found
        &&refInfo.label==referenceNotes[0].label
        &&std::abs(refInfo.absoluteStart-referenceNotes[0].startSeconds)<1e-9
        &&std::abs(refInfo.midi-referenceNotes[0].midiNote)<1e-6);
    const auto tuningClip2=model.addEmptyTuningClip(tuning,refInfo.absoluteStart,std::max(.25,refInfo.duration));
    const auto clickedNote=model.addNote(tuningClip2,refInfo.absoluteStart,refInfo.duration,refInfo.midi);
    check("reference_click_creates_editable_tuning_note",clickedNote.isNotEmpty());
    const auto afterClick=model.snapshot();
    for(const auto& t:afterClick.tracks)if(t.id==imported)
        check("reference_unchanged_by_click_input",t.clips.front().notes.size()==2&&t.scoreReferenceOnly);
    check("click_note_lives_on_tuning_layer",[&]{for(const auto& t:afterClick.tracks)if(t.id==tuning)
        for(const auto& c:t.clips)for(const auto& n:c.notes)if(n.id==clickedNote)return true;return false;}());
    // Melodyne: a grey reference blob is orientation only. It is NOT in the hit
    // list, so it can never be selected, dragged, or turned into a second note
    // by clicking it -- the old click-to-materialise input surface is gone.
    bool referenceInHits=false;
    for(const auto& hit:roll.diagnosticNoteHits())
        referenceInHits|=hit.id==referenceNotes[0].id||hit.id==referenceNotes[1].id;
    check("reference_notes_are_not_hit_targets",!referenceInHits&&roll.diagnosticHitCount()>0);
    {
        ProjectModel generated;generated.resetDocument(layered);
        const auto originalHash=generated.contentFingerprint();
        auto projected=generated.snapshot();auto scopeTrack=imported;
        std::vector<juce::String> scope{referenceNotes[0].id};
        check("reference_subset_projects_to_paired_tuning",ProjectModel::projectScoreReferenceTargets(projected,scopeTrack,scope,error)
            &&scopeTrack==tuning&&scope.size()==1&&scope[0]!=referenceNotes[0].id);
        check("reference_preview_leaves_live_document_untouched",generated.contentFingerprint()==originalHash);
        const auto revision=generated.revisionNumber();
        const auto preview=generated.applyAutomaticMaterialSources({}, {},revision,error,false,scope,false,tuning);
        check("reference_preflight_uses_existing_atomic_writer",!preview.rejected&&generated.contentFingerprint()==originalHash
            &&generated.revisionNumber()==revision);
        const auto applied=generated.applyAutomaticMaterialSources({}, {},revision,error,true,scope,false,tuning);
        check("reference_generation_commits_once_to_tuning",!applied.rejected&&applied.changed&&generated.revisionNumber()==revision+1);
        const auto result=generated.snapshot();
        check("reference_generation_preserves_reference_fingerprint",[&]{
            ProjectData a,b;a.tracks={layered.tracks[0]};b.tracks={result.tracks[0]};
            return ProjectModel::canonicalStateFingerprint(a)==ProjectModel::canonicalStateFingerprint(b);}());
        int count=0;for(const auto& t:result.tracks)if(t.id==tuning)for(const auto& c:t.clips)count+=int(c.notes.size());
        check("reference_subset_does_not_generate_unselected_notes",count==1);
        check("reference_generation_single_undo_restores_empty_tuning",generated.undo()&&generated.contentFingerprint()==originalHash);
        juce::String clickedTrack;const auto clickRevision=generated.revisionNumber();
        const auto clickId=generated.materializeScoreReferenceNote(referenceNotes[0].id,clickedTrack,error);
        check("click_and_automatic_selection_share_target_identity",clickId==scope[0]&&clickedTrack==tuning
            &&generated.revisionNumber()==clickRevision+1);
        const auto clickHash=generated.contentFingerprint();const auto clickedRevision=generated.revisionNumber();
        check("repeated_reference_click_is_noop_not_duplicate",generated.materializeScoreReferenceNote(referenceNotes[0].id,clickedTrack,error)==clickId
            &&generated.contentFingerprint()==clickHash&&generated.revisionNumber()==clickedRevision);
        check("reference_click_single_undo_restores_empty_tuning",generated.undo()&&generated.contentFingerprint()==originalHash);
        auto whole=generated.snapshot();scope.clear();scopeTrack=tuning;
        check("empty_scope_projects_complete_reference_score",ProjectModel::projectScoreReferenceTargets(whole,scopeTrack,scope,error)&&scope.size()==2);
        auto ambiguous=layered;auto extra=ambiguous.tracks[1];extra.id="ambiguous-tuning";ambiguous.tracks.push_back(extra);
        scope.clear();scopeTrack=imported;
        check("ambiguous_reference_pair_is_rejected",!ProjectModel::projectScoreReferenceTargets(ambiguous,scopeTrack,scope,error));
        roll.onRequestAutomaticMaterialSelection=[](const auto&){};
        const auto menu=roll.diagnosticEnabledNoteMenuIds(referenceNotes[0].id);
        check("reference_right_click_keeps_automatic_material_action",std::find(menu.begin(),menu.end(),PianoRollComponent::automaticMaterialNoteMenuItem)!=menu.end());
        std::vector<juce::String> routed;roll.onRequestAutomaticMaterialSelection=[&](const auto& ids){routed=ids;};
        roll.setSelectedNoteIds({});roll.applyNoteMenuChoice(referenceNotes[0].id,PianoRollComponent::automaticMaterialNoteMenuItem,0,{});
        check("reference_menu_dispatches_reference_scope_without_edit",routed==std::vector<juce::String>{referenceNotes[0].id}&&generated.contentFingerprint()==originalHash);
        PianoRollComponent editor(generated,strings);editor.setFocusedTrack(tuning);editor.diagnosticRefresh();
        juce::String chosen;editor.onRequestMaterialSourceInput=[&](const auto& id,const auto&){chosen=id;};
        const auto options=editor.diagnosticEnabledNoteMenuIds(referenceNotes[0].id);
        check("ghost_offers_direct_material_picker",std::find(options.begin(),options.end(),PianoRollComponent::placeAndChooseMaterialMenuItem)!=options.end());
        editor.applyNoteMenuChoice(referenceNotes[0].id,PianoRollComponent::placeAndChooseMaterialMenuItem,0,{});
        check("ghost_opens_picker_on_editable_copy_only",chosen==clickId&&editor.selectedNoteIds()==std::vector<juce::String>{clickId}
            &&generated.undo()&&generated.contentFingerprint()==originalHash);
    }
    // 242: the DELIVERABLE path. createScoreReferenceLayers converts a lane in
    // place, so it cannot be used on a lane that is already tuned and verified.
    // appendScoreReferenceCopy must leave that lane byte-identical (ids, notes,
    // groups, acoustic data) and add an immutable, paired COPY of the original
    // score beside it.
    {
        ProjectModel deliverable;juce::StringArray deliverWarnings;juce::String deliverImported;
        check("deliverable_ust_import",deliverable.addUstFile(ust,error,deliverWarnings,
            ProjectModel::UstImportMode::replaceProject,&deliverImported,0,TrackType::hachi)&&deliverImported.isNotEmpty());
        auto tuned=deliverable.snapshot();
        // Pretend this lane is the finished tuning result: give it a distinctive
        // name and a pitch-level edit, so preservation is objectively checkable.
        const auto originalLane=tuned.tracks.front();
        const auto fingerprintBefore=deliverable.contentFingerprint();
        const auto referenceId=deliverable.appendScoreReferenceCopy(originalLane,deliverImported,"Original score",error);
        check("append_copy_returns_reference_id",referenceId.isNotEmpty()&&referenceId!=deliverImported);
        const auto appended=deliverable.snapshot();
        check("append_copy_adds_one_lane",appended.tracks.size()==tuned.tracks.size()+1);
        const TrackData* kept=nullptr;const TrackData* added=nullptr;
        for(const auto& t:appended.tracks){if(t.id==deliverImported)kept=&t;if(t.id==referenceId)added=&t;}
        check("append_copy_keeps_tuned_lane_unchanged",kept!=nullptr
            &&kept->id==originalLane.id&&kept->name==originalLane.name
            &&kept->compose==originalLane.compose&&!kept->scoreReferenceOnly
            &&kept->clips.size()==originalLane.clips.size()
            &&kept->clips.front().notes.size()==originalLane.clips.front().notes.size());
        bool sameNoteIds=true;
        if(kept)for(std::size_t i=0;i<kept->clips.front().notes.size();++i)
            sameNoteIds&=kept->clips.front().notes[i].id==originalLane.clips.front().notes[i].id;
        check("append_copy_preserves_tuned_note_ids",sameNoteIds);
        check("append_copy_reference_is_immutable_and_silent",added!=nullptr
            &&added->scoreReferenceOnly&&!added->compose&&!trackShowsAllNativeRegions(*added));
        check("append_copy_reference_paired_from_tuned_lane",kept!=nullptr
            &&kept->referenceTrackId==referenceId
            &&deliverable.scoreReferenceFor(appended,deliverImported)==added);
        if (added && !added->clips.empty() && !added->clips.front().notes.empty())
        {
            const auto pairedState = deliverable.contentFingerprint();
            const auto revision = deliverable.revisionNumber();
            juce::String clickedTrack;
            const auto target = deliverable.materializeScoreReferenceNote(added->clips.front().notes.front().id, clickedTrack, error);
            check("append_copy_click_reuses_existing_tuned_note", target == originalLane.clips.front().notes.front().id
                && clickedTrack == deliverImported && deliverable.contentFingerprint() == pairedState
                && deliverable.revisionNumber() == revision);
        }
        bool freshIds=true,labelsKept=false;
        if(added)
        {
            for(const auto& n:added->clips.front().notes)
                for(const auto& original:originalLane.clips.front().notes)if(n.id==original.id)freshIds=false;
            labelsKept=added->clips.front().notes.size()==originalLane.clips.front().notes.size()
                &&added->clips.front().notes[0].label==originalLane.clips.front().notes[0].label;
        }
        check("append_copy_reference_uses_fresh_unique_ids",freshIds);
        check("append_copy_reference_keeps_score_labels",labelsKept);
        check("append_copy_is_single_undo",deliverable.undo()&&deliverable.contentFingerprint()==fingerprintBefore);
    }
    output.getChildFile("verification.txt").replaceWithText(log);return ok;
}
}
