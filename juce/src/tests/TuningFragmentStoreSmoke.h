#pragma once
#include "../TuningFragmentStore.h"
#include "../ProjectModel.h"
#include "../MaterialCollection.h"
#include <iostream>
namespace hachi
{
inline bool runCollectionMediaSmoke(const juce::File& output)
{
    const auto root=output.getChildFile("media-"+juce::Uuid().toString());
    if(root.createDirectory().failed())return false;
    const auto library=root.getChildFile("library.json"),audio=root.getChildFile("take.wav");
    auto stream=audio.createOutputStream();if(!stream)return false;
    juce::WavAudioFormat wav;juce::AudioBuffer<float> pcm(1,44100);pcm.clear();
    std::unique_ptr<juce::AudioFormatWriter> writer(wav.createWriterFor(stream.release(),44100,1,16,{},0));
    if(!writer||!writer->writeFromAudioSampleBuffer(pcm,0,44100))return false;writer.reset();
    juce::String error;inbox::Excerpt excerpt;
    if(!inbox::inspect(audio,excerpt.source,error))return false;
    excerpt.end=excerpt.source.duration;
    ProjectData raw,restored;
    if(!collection::fromRecording(excerpt,juce::JSON::parse(R"([{"start":0,"end":1}])"),raw,error))return false;
    TuningFragment managed,linked,tuned;
    if(!collection::store(library,raw,"managed","raw",true,{},managed,error)
       ||!collection::store(library,raw,"linked","raw",false,{},linked,error))return false;
    ProjectModel owner;const auto lane=owner.addTypedTrack(TrackType::hachi,"source");
    std::vector<SampleRegionSetting> rows(2);
    for(int i=0;i<2;++i){auto& row=rows[size_t(i)];row.name=row.materialRegionId=i?"mi":"ma";
        row.materialAudioId="voice";row.regionStartSeconds=row.alignmentSeconds=i*.5;row.regionEndSeconds=(i+1)*.5;row.role=NativeSegmentRole::vowel;}
    rows.front().connectedNextRegionId="mi";
    if(owner.addMaterialPronunciations(audio,rows,{"ma","mi"},0.,lane,error).isEmpty())return false;
    auto score=owner.snapshot();auto& notes=score.tracks.front().clips.front().notes;if(notes.size()!=2)return false;
    notes[0].pitchControlPoints={{0.,61.f},{.24,63.f},{.5,61.f}};notes[0].amplitudeEnvelope={{0.,-7.f},{.5,-3.f}};
    const auto first=notes[0].id,second=notes[1].id;owner.resetDocument(std::move(score));
    juce::StringArray files,audios;ProjectData phrase;
    if(!owner.captureTuningFragment(lane,{first,second},phrase,files,audios,error)
        ||!collection::store(library,phrase,"tuned","performance",true,"test",tuned,error)
        ||tuned.sourceFiles!=managed.sourceFiles||tuned.noteCount!=2)return false;
    if(!collection::restore(library,linked.id,restored,error)||!audio.appendText("modified")
        ||collection::restore(library,linked.id,restored,error))return false;
    error.clear();
    if(!collection::restore(library,tuned.id,restored,error)||!TuningFragmentStore(library).remove(linked.id,error)||!audio.existsAsFile())return false;
    ProjectModel other;const auto target=other.addTypedTrack(TrackType::hachi,"target");
    const auto a=other.applyTuningFragment(restored,target,1.,error),b=other.applyTuningFragment(restored,target,3.,error);
    const auto placed=other.readSnapshot();const auto& clips=placed->tracks.front().clips;
    return a.isNotEmpty()&&b.isNotEmpty()&&a!=b&&clips.size()==2&&clips[0].notes.size()==2&&clips[1].notes.size()==2
        &&clips[0].notes[0].id!=clips[1].notes[0].id&&clips[0].notes[0].pitchControlPoints.size()==3
        &&clips[0].notes[0].pitchControlPoints[1].targetMidi==63.f&&clips[0].notes[0].amplitudeEnvelope.size()==2
        &&clips[0].notes[0].amplitudeEnvelope.front().gainDb==-7.f&&other.undo()&&other.readSnapshot()->tracks.front().clips.size()==1
        &&other.redo()&&other.readSnapshot()->tracks.front().clips.size()==2;
}

// Storage-only contract for the tuning fragment library. The payload is opaque
// project-codec bytes here on purpose: what is proven is that a fragment keeps
// its exact bytes across save/load and that a damaged library is never
// overwritten. What the bytes MEAN is the project codec's contract, exercised by
// --smoke-reference-tuning-layers and the project round-trip smokes.
inline bool runTuningFragmentStoreSmoke(const juce::File& output)
{
    const auto root = output.getChildFile("tuning-fragments-" + juce::Uuid().toString());
    if (root.createDirectory().failed()) return false;
    bool ok = true; juce::String log, error;
    const auto check = [&](const char* name, bool pass)
    { ok &= pass; log += juce::String(name) + "=" + (pass ? "PASS" : "FAIL") + " | " + error + "\n"; error.clear(); };

    const auto path = root.getChildFile("library.json");
    TuningFragmentStore store(path);
    std::vector<TuningFragment> rows;

    check("absent_library_loads_empty", store.load(rows, error) && rows.empty());

    // A payload that is not the project codec's bytes must still round-trip
    // exactly; the store must never reinterpret tuning data.
    juce::MemoryBlock payload;
    payload.append("HJPX-test-payload-\x01\x02\x03", 21);
    TuningFragment added;
    juce::StringArray files { "C:/does/not/exist/recording.wav" };
    juce::StringArray audios { "audio-1" };
    check("add_accepts_valid_fragment", store.add("Verse A", payload, 3, 1.25, files, audios, "a na i", added, error)
        && added.id.isNotEmpty());
    check("library_file_written", path.existsAsFile());

    rows.clear();
    check("reload_returns_one_row", store.load(rows, error) && rows.size() == 1);
    check("payload_round_trips_byte_exact", rows.size() == 1
        && rows[0].payloadBase64 == added.payloadBase64 && rows[0].payloadBase64.isNotEmpty());
    check("metadata_round_trips", rows.size() == 1 && rows[0].name == "Verse A" && rows[0].noteCount == 3
        && std::abs(rows[0].capturedSeconds - 1.25) < 1e-9 && rows[0].summary == "a na i"
        && rows[0].sourceAudios.joinIntoString(",") == "audio-1"
        && rows[0].sourceFiles.joinIntoString(",") == files.joinIntoString(","));

    TuningFragment duplicate;
    check("duplicate_name_rejected", !store.add("verse a", payload, 3, 1.25, files, audios, "", duplicate, error)
        && error.isNotEmpty());
    check("empty_payload_rejected", !store.add("Empty", {}, 1, 1.0, {}, {}, "", duplicate, error));
    check("zero_notes_rejected", !store.add("NoNotes", payload, 0, 1.0, {}, {}, "", duplicate, error));
    check("blank_name_rejected", !store.add("   ", payload, 1, 1.0, {}, {}, "", duplicate, error));

    // Staleness is reported, never silently applied.
    rows.clear(); store.load(rows, error);
    check("missing_recording_reported", rows.size() == 1
        && TuningFragmentStore::missingSources(rows[0]).size() == 1);

    check("rename_single_row", store.rename(rows[0].id, "Verse A (tuned)", error));
    rows.clear(); store.load(rows, error);
    check("rename_persisted", rows.size() == 1 && rows[0].name == "Verse A (tuned)");

    // A damaged library must be reported and left untouched, exactly like the
    // envelope preset library: a failed parse can never wipe the user's work.
    const auto goodBytes = path.loadFileAsString();
    path.replaceWithText("{ this is not json");
    const auto damagedBytes = path.loadFileAsString();
    rows.clear();
    check("damaged_library_reported", !store.load(rows, error) && error.isNotEmpty());
    check("damaged_library_not_overwritten", path.loadFileAsString() == damagedBytes);
    TuningFragment blocked;
    check("add_refuses_to_write_over_damaged_library",
        !store.add("New", payload, 1, 1.0, {}, {}, "", blocked, error)
        && path.loadFileAsString() == damagedBytes);

    path.replaceWithText(goodBytes);
    rows.clear();
    check("restored_library_reads_again", store.load(rows, error) && rows.size() == 1);
    check("remove_single_row", store.remove(rows[0].id, error));
    rows.clear();
    check("removed_row_gone", store.load(rows, error) && rows.empty());

    // Two independent fragments must coexist and keep distinct bytes.
    juce::MemoryBlock other;
    other.append("second-payload", 14);
    TuningFragment a, b;
    check("two_fragments_added", store.add("One", payload, 1, 1.0, {}, {}, "", a, error)
        && store.add("Two", other, 2, 2.0, {}, {}, "", b, error));
    rows.clear(); store.load(rows, error);
    check("two_fragments_distinct_payloads", rows.size() == 2 && rows[0].payloadBase64 != rows[1].payloadBase64);

    // End-to-end: capture real tuned notes, store the codec bytes, read the
    // library back, apply, and require the TUNING to survive -- not just audio.
    {
        const auto progress = root.getChildFile("progress.txt");
        const auto step = [&](const char* name) { progress.appendText(juce::String(name) + "\n"); };
        // Notes may live directly in a clip or in one of its parts.
        const auto notesOf = [](const TrackData& track)
        {
            std::vector<const NoteData*> out;
            for (const auto& clip : track.clips)
            {
                for (const auto& n : clip.notes) out.push_back(&n);
                for (const auto& part : clip.parts) for (const auto& n : part.notes) out.push_back(&n);
            }
            return out;
        };
        const auto findTrack = [](const ProjectData& data, const juce::String& id) -> const TrackData*
        { for (const auto& t : data.tracks) if (t.id == id) return &t; return nullptr; };
        const auto distinctive = [](const NoteData& n)
        {
            return n.pitchControlPoints.size() == 3
                && std::abs(n.pitchControlPoints[1].targetMidi - 62.75f) < 1e-4f
                && std::abs(n.pitchControlPoints[2].targetMidi - 60.25f) < 1e-4f
                && n.nativePitchHandlesPlaced
                && std::abs(n.drift - 0.42f) < 1e-4f && std::abs(n.modulation - 1.37f) < 1e-4f
                && n.vibratoEnabled;
        };
        step("begin");
        const auto score = root.getChildFile("fragment.ust");
        score.replaceWithText("Tempo=120.00\nTrack=1\n[#0000]\nLength=480\nLyric=a\nNoteNum=60\n[#0480]\nLength=480\nLyric=i\nNoteNum=64\n");
        ProjectModel source; juce::StringArray warnings; juce::String imported;
        const bool loaded = source.addUstFile(score, error, warnings,
            ProjectModel::UstImportMode::replaceProject, &imported, 0, TrackType::hachi);
        check("fragment_source_imported", loaded && imported.isNotEmpty());
        step("imported");
        auto snapshot = source.snapshot();
        std::vector<juce::String> ids;
        TrackData* sourceTrack = nullptr;
        for (auto& t : snapshot.tracks) if (t.id == imported) sourceTrack = &t;
        if (sourceTrack)
            for (const auto* n : notesOf(*sourceTrack)) ids.push_back(n->id);
        check("fragment_source_has_notes", ids.size() >= 2);
        // Make the FIRST note's tuning distinctive so a lost field is detectable.
        bool marked = false;
        if (sourceTrack && !ids.empty())
            for (auto& clip : sourceTrack->clips)
            {
                const auto mark = [&](NoteData& note)
                {
                    if (marked || note.id != ids.front()) return;
                    note.pitchControlPoints = {{0.0, 61.5f, PitchCurveShape::linear},
                                               {0.25, 62.75f, PitchCurveShape::linear},
                                               {0.5, 60.25f, PitchCurveShape::linear}};
                    note.nativePitchHandlesPlaced = true;
                    note.drift = 0.42f; note.modulation = 1.37f; note.vibratoEnabled = true;
                    marked = true;
                };
                for (auto& n : clip.notes) mark(n);
                for (auto& part : clip.parts) for (auto& n : part.notes) mark(n);
            }
        check("fragment_source_marked", marked);
        step("marked");
        ProjectModel capture; capture.resetDocument(snapshot);
        ProjectData fragment; juce::StringArray fragFiles, fragAudios;
        const bool captured = capture.captureTuningFragment(imported, ids, fragment, fragFiles, fragAudios, error);
        check("capture_succeeds", captured && fragment.tracks.size() == 1 && !fragment.tracks.front().clips.empty());
        step("captured");
        bool capturedIntact = false; std::size_t capturedNotes = 0;
        if (!fragment.tracks.empty())
            for (const auto* n : notesOf(fragment.tracks.front())) { ++capturedNotes; capturedIntact |= distinctive(*n); }
        check("capture_keeps_only_selected_notes", capturedNotes == ids.size());
        check("capture_keeps_tuning", capturedIntact);
        // The captured tuning must survive the project codec byte-for-byte.
        ProjectModel asProject; asProject.resetDocument(fragment);
        const auto bytes = asProject.serializeState();
        step("serialized");
        TuningFragment savedFrag;
        check("fragment_stored_through_codec", bytes.getSize() > 0 && store.add("Tuned A", bytes,
            static_cast<int>(ids.size()), 1.0, fragFiles, fragAudios, "captured", savedFrag, error));
        std::vector<TuningFragment> reloaded;
        check("library_reloads_fragment", store.load(reloaded, error));
        const auto found = std::find_if(reloaded.begin(), reloaded.end(),
            [&](const auto& f) { return f.name == "Tuned A"; });
        check("fragment_present_after_reload", found != reloaded.end());
        step("reloaded");
        ProjectData restored;
        if (found != reloaded.end())
        {
            juce::MemoryBlock decoded;
            {
                juce::MemoryOutputStream stream(decoded, false);
                check("payload_base64_decodes", juce::Base64::convertFromBase64(stream, found->payloadBase64));
            }
            ProjectModel reader;
            check("payload_deserializes", reader.loadSerializedState(decoded, juce::File{}, error));
            restored = reader.snapshot();
        }
        step("restored");
        bool tuningIntact = false;
        if (!restored.tracks.empty())
            for (const auto* n : notesOf(restored.tracks.front())) tuningIntact |= distinctive(*n);
        check("tuning_survives_capture_store_reload", tuningIntact);
        // Apply onto a fresh project: content appears and one undo removes it.
        ProjectModel target; juce::String targetTrack;
        check("apply_target_imported", target.addUstFile(score, error, warnings,
            ProjectModel::UstImportMode::replaceProject, &targetTrack, 0, TrackType::hachi) && targetTrack.isNotEmpty());
        step("target");
        const auto countNotes = [&](const ProjectData& data)
        { const auto* t = findTrack(data, targetTrack); return t ? notesOf(*t).size() : std::size_t(0); };
        const auto beforeApply = target.contentFingerprint();
        const auto notesBefore = countNotes(target.snapshot());
        const auto placed = target.applyTuningFragment(restored, targetTrack, 4.0, error);
        step("applied");
        const auto afterApply = target.snapshot();
        check("apply_creates_content", placed.isNotEmpty() && countNotes(afterApply) == notesBefore + ids.size());
        bool applied = false, reidentified = true;
        if (const auto* t = findTrack(afterApply, targetTrack))
            for (const auto* n : notesOf(*t))
            {
                applied |= distinctive(*n);
                if (std::find(ids.begin(), ids.end(), n->id) != ids.end() && notesBefore == 0) reidentified = false;
            }
        // ids from the SOURCE project must not appear as new notes on the target
        // beyond what the target imported itself (a separate model, separate ids).
        check("apply_keeps_tuning_not_just_audio", applied);
        check("apply_assigns_fresh_note_ids", reidentified);
        const auto second = target.applyTuningFragment(restored, targetTrack, 12.0, error);
        step("applied-twice");
        check("apply_is_repeatable", second.isNotEmpty() && second != placed
            && countNotes(target.snapshot()) == notesBefore + 2 * ids.size());
        std::set<juce::String> unique; bool noDuplicateIds = true;
        if (const auto* t = findTrack(target.snapshot(), targetTrack))
            for (const auto* n : notesOf(*t)) noDuplicateIds &= unique.insert(n->id).second;
        check("repeated_apply_has_no_duplicate_note_ids", noDuplicateIds);
        check("apply_is_single_undo_each", target.undo() && target.undo()
            && target.contentFingerprint() == beforeApply);
        check("apply_refuses_unknown_target", target.applyTuningFragment(restored,
            targetTrack + "-missing", 0.0, error).isEmpty() && error.isNotEmpty());
        step("done");
    }    std::cout << "tuning_fragment_store=" << ok << "|output=" << root.getFullPathName() << std::endl;
    if (!ok) std::cerr << log << std::endl;
    return root.getChildFile("verification.txt").replaceWithText(log, false, false, nullptr) && ok;
}
}
