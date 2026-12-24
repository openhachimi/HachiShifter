#pragma once
#include "../ProjectModel.h"
#include <iostream>
namespace hachi
{
// Import must land the user on the lane they will work in, with the imported
// score kept as a VALUE on each note (Melodyne's "intended note"), never as a
// second read-only lane and never as an empty lane to fill in.
//
// This suite replaces the old reference-lane import contract
// (--smoke-reference-tuning-layers still covers the legacy grey-lane reader).
// The reason it changed: import used to convert the imported lane into a
// read-only picture and append an EMPTY tuning lane, so nothing was selectable
// or audible after an import, and clicking a grey note manufactured a silent
// note with no material at all. See docs/melodyne-operational-audit.md.
inline bool runScoreBaselineSmoke(const juce::File& output)
{
    if(output.createDirectory().failed())return false;bool ok=true;juce::String log;
    const auto check=[&](const char* name,bool pass)
    {ok&=pass;log+=juce::String(name)+"="+(pass?"PASS":"FAIL")+"\n";std::cout<<name<<"="<<pass<<std::endl;};
    const auto ust=output.getChildFile("baseline.ust");
    ust.replaceWithText("#NAME=baseline\n#TONE100\n#TEMPO=120\n"
        "[#0000]\nLength=240\nLyric=a\nNoteNum=60\n"
        "[#0240]\nLength=240\nLyric=i\nNoteNum=62\n");
    ProjectModel model;juce::String error;juce::StringArray warnings;juce::String imported;
    check("real_ust_import",model.addUstFile(ust,error,warnings,
        ProjectModel::UstImportMode::replaceProject,&imported,0,TrackType::hachi)&&imported.isNotEmpty());
    const auto importedData=model.snapshot();
    const auto importedNotes=importedData.tracks.front().clips.front().notes;
    check("import_creates_no_second_lane",importedData.tracks.size()==1);
    check("imported_lane_stays_editable",[&]{
        for(const auto& t:importedData.tracks)if(t.id==imported)
            return t.compose&&!t.scoreReferenceOnly&&!t.accompaniment;
        return false;}());
    // The working lane must be a real sounding/selection target, which is exactly
    // what the old read-only reference lane was not.
    check("imported_lane_is_renderable",[&]{
        for(const auto& t:importedData.tracks)if(t.id==imported)return trackShowsAllNativeRegions(t);
        return false;}());

    // --- capture is provenance, not music ------------------------------------
    const auto revisionBeforeCapture=model.revisionNumber();
    const auto captured=model.captureScoreBaseline(imported);
    check("capture_stamps_every_imported_note",captured==importedNotes.size()&&captured==2);
    check("capture_is_not_a_revision_change",model.revisionNumber()==revisionBeforeCapture);
    check("capture_stamps_the_imported_value",[&]{
        const auto data=model.snapshot();
        for(const auto& t:data.tracks)if(t.id==imported)
            for(const auto& c:t.clips)for(const auto& n:c.notes)
            {
                if(!n.scoreBaseline.valid)return false;
                if(n.scoreBaseline.label!=n.label)return false;
                if(std::abs(n.scoreBaseline.midi-n.midiNote)>1.e-6f)return false;
                if(std::abs(n.scoreBaseline.startSeconds-n.startSeconds)>1.e-9)return false;
                if(std::abs(n.scoreBaseline.durationSeconds-n.durationSeconds)>1.e-9)return false;
            }
        return true;}());
    check("second_capture_stamps_nothing",model.captureScoreBaseline(imported)==0);

    // --- tuning, then restore ------------------------------------------------
    const auto firstId=importedNotes.front().id;
    const auto tuningRevision=model.revisionNumber();
    model.transposeNotes({firstId},3.f);
    const auto tunedData=model.snapshot();
    const auto* tunedNote=[&]()->const NoteData*{
        for(const auto& t:tunedData.tracks)if(t.id==imported)
            for(const auto& c:t.clips)for(const auto& n:c.notes)if(n.id==firstId)return &n;
        return nullptr;}();
    check("tuning_moved_the_note_not_its_score",tunedNote!=nullptr
        &&std::abs(tunedNote->midiNote-(importedNotes.front().midiNote+3.f))<1.e-4f
        &&std::abs(tunedNote->scoreBaseline.midi-importedNotes.front().midiNote)<1.e-4f);
    check("capture_never_overwrites_a_tuned_note",model.captureScoreBaseline(imported)==0);
    const auto afterTuningRevision=model.revisionNumber();
    // Undo is its own edit, so the revision keeps counting; compare content.
    const auto tunedFingerprint=model.contentFingerprint();
    check("restore_original_applies",model.restoreNotesToScoreBaseline({firstId},error)
        &&model.revisionNumber()==afterTuningRevision+1);
    check("restore_original_returns_the_imported_pitch",[&]{
        const auto data=model.snapshot();
        for(const auto& t:data.tracks)if(t.id==imported)
            for(const auto& c:t.clips)for(const auto& n:c.notes)if(n.id==firstId)
                return std::abs(n.midiNote-importedNotes.front().midiNote)<1.e-4f;
        return false;}());
    check("restore_original_is_one_undo",model.undo()
        &&model.contentFingerprint()==tunedFingerprint);
    check("undo_put_the_tuning_back",[&]{
        const auto data=model.snapshot();
        for(const auto& t:data.tracks)if(t.id==imported)
            for(const auto& c:t.clips)for(const auto& n:c.notes)if(n.id==firstId)
                return std::abs(n.midiNote-(importedNotes.front().midiNote+3.f))<1.e-4f;
        return false;}());
    check("restore_of_an_already_score_exact_note_is_refused",
        !model.restoreNotesToScoreBaseline({importedNotes.back().id},error)&&error.isNotEmpty());

    // --- a drawn note has no score, and that is a normal state ---------------
    const auto clip=model.addEmptyTuningClip(imported,4.0,2.0);
    const auto drawn=clip.isNotEmpty()?model.addNote(clip,4.25,0.25,64.f):juce::String{};
    check("drawn_note_created",drawn.isNotEmpty());
    check("drawn_note_has_no_baseline",[&]{
        const auto data=model.snapshot();
        for(const auto& t:data.tracks)if(t.id==imported)
            for(const auto& c:t.clips)for(const auto& n:c.notes)if(n.id==drawn)
                return !n.scoreBaseline.valid;
        return false;}());
    check("restore_refuses_a_drawn_note",!model.restoreNotesToScoreBaseline({drawn},error)&&error.isNotEmpty());
    check("capture_leaves_a_drawn_note_at_its_own_value",[&]{
        model.captureScoreBaseline(imported);
        const auto data=model.snapshot();
        for(const auto& t:data.tracks)if(t.id==imported)
            for(const auto& c:t.clips)for(const auto& n:c.notes)if(n.id==drawn)
                return n.scoreBaseline.valid&&std::abs(n.scoreBaseline.midi-n.midiNote)<1.e-6f
                    &&std::abs(n.scoreBaseline.startSeconds-n.startSeconds)<1.e-9;
        return false;}());

    // --- the score is per note, so it survives a cold read -------------------
    const auto saved=output.getChildFile("baseline.hjpx");
    check("baseline_project_saves",model.save(saved,error));
    ProjectModel cold;juce::String coldError;
    const auto loaded=cold.load(saved,coldError);
    check("baseline_project_cold_loads",loaded);
    if(loaded)
    {
        const auto data=cold.snapshot();
        check("cold_read_has_one_lane_only",data.tracks.size()==1);
        check("cold_read_keeps_every_baseline",[&]{
            std::size_t stamped=0,total=0;
            for(const auto& t:data.tracks)if(t.id==imported)
                for(const auto& c:t.clips)for(const auto& n:c.notes)
                {++total;if(n.scoreBaseline.valid)++stamped;}
            return total==3&&stamped==3;}());
        check("cold_read_keeps_the_tuned_value_next_to_the_score",[&]{
            for(const auto& t:data.tracks)if(t.id==imported)
                for(const auto& c:t.clips)for(const auto& n:c.notes)if(n.id==firstId)
                    return std::abs(n.midiNote-(importedNotes.front().midiNote+3.f))<1.e-4f
                        &&std::abs(n.scoreBaseline.midi-importedNotes.front().midiNote)<1.e-4f;
            return false;}());
    }

    output.getChildFile("verification.txt").replaceWithText(log);return ok;
}
}
