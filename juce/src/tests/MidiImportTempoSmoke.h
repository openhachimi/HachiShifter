#pragma once
#include "../AudioEngine.h"

namespace hachi
{
// The fixture's conductor starts at 150 BPM and changes to 100 at beat four.
// The second file contains three quarter notes at a conflicting 120 BPM.
inline void checkMidiImportTempo(const juce::File& conductor, const juce::File& second,
    const juce::File& output, const std::function<void(const char*, bool)>& expect)
{
    const auto near = [](double a, double b) { return std::abs(a - b) < 1.e-6; };
    juce::String error;
    {
        ProjectModel drops;
        expect("whole_file_first_import", drops.addMidiFile(second, error));
        drops.setTempoChange(2, 60);
        const auto beforeDrop = drops.contentFingerprint();
        expect("whole_file_second_import", drops.addMidiFile(conductor, error));
        const auto result = drops.snapshot();
        const bool parts = result.tracks.size() == 3 && result.tracks[1].clips.size() == 1
            && result.tracks[1].clips[0].notes.size() == 4 && result.tracks[2].clips.size() == 1
            && result.tracks[2].clips[0].notes.size() == 2;
        expect("whole_file_ignores_foreign_initial_tempo_and_later_markers",
            parts && near(result.bpm, 120) && result.tempoChanges.size() == 1
            && near(result.tempoChanges[0].quarterPosition, 2) && near(result.tempoChanges[0].bpm, 60)
            && near(result.tracks[1].clips[0].notes[3].startSeconds, 4)
            && near(result.tracks[1].clips[0].notes[3].durationSeconds, 1)
            && near(result.tracks[2].clips[0].notes[1].startSeconds, 1)
            && near(result.tracks[2].clips[0].notes[1].durationSeconds, 2));
        expect("one_undo_removes_all_dropped_parts", drops.undo() && drops.contentFingerprint() == beforeDrop);
    }
    {
        // Without a tempo at tick zero, SMF starts at 120 BPM.
        const auto delayed = output.getChildFile("delayed-tempo.mid");
        juce::MidiFile midi;
        midi.setTicksPerQuarterNote(480);
        juce::MidiMessageSequence events;
        events.addEvent(juce::MidiMessage::noteOn(1, 60, static_cast<juce::uint8>(100)), 480.);
        events.addEvent(juce::MidiMessage::tempoMetaEvent(1000000), 960.);
        events.addEvent(juce::MidiMessage::noteOff(1, 60), 1440.);
        midi.addTrack(events);
        {
            juce::FileOutputStream stream(delayed);
            expect("write_first_midi_with_late_tempo", midi.writeTo(stream));
        }
        ProjectModel placed;
        const auto target = placed.addTypedTrack(TrackType::utau);
        placed.setTempo(90, 4);
        expect("first_midi_at_nonzero_cursor", placed.addMidiTrack(delayed, 0, error, target, 1.) == target);
        const auto result = placed.snapshot();
        const auto& clips = result.tracks.front().clips;
        expect("first_tempo_event_follows_inserted_region",
            near(result.bpm, 120) && result.tempoChanges.size() == 1
            && near(result.tempoChanges[0].quarterPosition, 4) && near(result.tempoChanges[0].bpm, 60)
            && clips.size() == 1 && near(clips[0].startSeconds, 1) && clips[0].notes.size() == 1
            && near(clips[0].notes[0].startSeconds, .5) && near(clips[0].notes[0].durationSeconds, 1.5));

        // A downbeat left over from an earlier recording lies beyond the entire MIDI.
        placed.undo();
        auto emptyWithLateDownbeat = placed.snapshot();
        emptyWithLateDownbeat.beatOriginSeconds = 10;
        placed.resetDocument(emptyWithLateDownbeat);
        const auto markerAndNoteAtCursor = [&](const ProjectData& data)
        {
            const auto& regions = data.tracks.front().clips;
            return near(data.beatOriginSeconds, 1) && near(data.bpm, 120)
                && data.tempoChanges.size() == 1 && near(data.tempoChanges[0].quarterPosition, 2)
                && near(data.tempoChanges[0].bpm, 60) && near(data.secondsForQuarterPosition(2), 2)
                && regions.size() == 1 && regions[0].notes.size() == 1 && near(regions[0].startSeconds, 1)
                && near(regions[0].notes[0].startSeconds, .5) && near(regions[0].notes[0].durationSeconds, 1.5);
        };
        expect("first_midi_before_downbeat_preserves_note_and_marker",
            placed.addMidiTrack(delayed, 0, error, target, 1.) == target && markerAndNoteAtCursor(placed.snapshot()));
        ProjectModel reopened;
        const auto earlyFile = output.getChildFile("first-midi-before-downbeat.hjpx");
        expect("first_midi_before_downbeat_survives_reopen", placed.save(earlyFile, error)
            && reopened.load(earlyFile, error) && markerAndNoteAtCursor(reopened.snapshot()));
    }
    ProjectModel model;
    const auto target = model.addTypedTrack(TrackType::utau);
    const auto empty = model.contentFingerprint();
    expect("first_import_into_empty_utau_track", model.addMidiTrack(conductor, 1, error, target, 0) == target);
    const auto first = model.snapshot();
    expect("first_midi_sets_project_conductor", near(first.bpm, 150) && first.tempoChanges.size() == 1
        && near(first.tempoChanges.front().quarterPosition, 4) && near(first.tempoChanges.front().bpm, 100));
    expect("first_import_undo_restores_empty_track_and_tempo",
        model.undo() && model.contentFingerprint() == empty && model.redo());

    // 1.4 seconds is beat 3.5. The first note of the new region straddles the marker.
    expect("later_midi_appends_to_same_track", model.addMidiTrack(second, 0, error, target, 1.4) == target);
    const auto matches = [&](const ProjectData& song, double clipStart, double crossingLength,
                             double leadLastStart, double leadLastLength)
    {
        const auto& clips = song.tracks.front().clips;
        if (clips.size() != 2 || clips[0].notes.size() != 4 || clips[1].notes.size() != 3) return false;
        const auto& crossing = clips[1].notes[0];
        return near(clips[1].startSeconds, clipStart) && near(crossing.startSeconds, 0)
            && near(crossing.durationSeconds, crossingLength)
            && near(clips[1].notes[1].startSeconds, crossingLength)
            && near(clips[0].notes.back().startSeconds, leadLastStart)
            && near(clips[0].notes.back().durationSeconds, leadLastLength);
    };
    auto song = model.snapshot();
    expect("later_midi_uses_existing_tempo_on_both_sides_of_marker", near(song.bpm, 150)
        && song.tempoChanges.size() == 1 && near(song.tempoChanges.front().bpm, 100)
        && matches(song, 1.4, .5, 2.2, .6));
    if (song.tracks.front().clips.size() != 2) return;
    const auto clipId = song.tracks.front().clips[1].id;
    expect("save_pre_tempo_edit_fixture", model.save(output.getChildFile("midi-before-tempo-edit.hjpx"), error));

    TrackData backing;
    backing.id = "fixed-audio";
    backing.compose = false;
    backing.accompaniment = true;
    ClipData audio;
    audio.id = "fixed-clip";
    audio.startSeconds = 1.4;
    audio.durationSeconds = audio.sourceDurationSeconds = 3;
    backing.clips.push_back(audio);
    song.tracks.push_back(backing);
    model.resetDocument(song);

    const auto original = model.contentFingerprint();
    model.setTempo(75, song.numerator, song.denominator);
    expect("base_tempo_moves_midi_and_preserves_markers", matches(model.snapshot(), 2.8, .7, 3.8, .6));
    expect("base_tempo_edit_undo_redo", model.undo() && model.contentFingerprint() == original
        && model.redo() && matches(model.snapshot(), 2.8, .7, 3.8, .6));
    model.setTempoChange(4, 60);
    const auto markerEdit = model.snapshot();
    expect("editing_existing_marker_keeps_note_beats", matches(markerEdit, 2.8, .9, 4.2, 1));
    const auto rendered = AudioEngine::diagnosticUtauRequestNotes(markerEdit, clipId);
    expect("utau_request_uses_new_durations_and_local_bpm", rendered.size() == 3
        && near(rendered[0].durationSeconds, .9) && near(rendered[0].bpm, 75)
        && near(rendered[1].startSeconds, .9) && near(rendered[1].bpm, 60));
    model.setTempoChange(4, 120, false);
    const auto gridOnly = model.snapshot();
    const auto priorKey = AudioEngine::diagnosticUtauRenderKey(markerEdit, clipId);
    expect("tempo_only_changes_utau_cache_key_even_when_notes_stay_in_place",
        matches(gridOnly, 2.8, .9, 4.2, 1) && !priorKey.empty()
        && AudioEngine::diagnosticUtauRenderKey(gridOnly, clipId) != priorKey);
    model.undo();
    model.setTempoChange(5.5, 180);
    const auto changed = model.snapshot();
    expect("new_marker_inside_note_keeps_both_edges_on_beat", matches(changed, 2.8, .9, 4.2, 2. / 3.));
    const auto& fixed = changed.tracks.back().clips.front();
    expect("tempo_edits_keep_recording_seconds", near(fixed.startSeconds, 1.4) && near(fixed.durationSeconds, 3));

    ProjectModel reopened;
    const auto file = output.getChildFile("midi-conductor.hjpx");
    const bool loaded = model.save(file, error) && reopened.load(file, error);
    expect("saved_midi_timing_reopens", loaded && matches(reopened.snapshot(), 2.8, .9, 4.2, 2. / 3.));
    if (!loaded) return;
    reopened.setTempo(120, song.numerator, song.denominator);
    expect("reopened_midi_still_follows_base_tempo", matches(reopened.snapshot(), 1.75, .75, 3, 2. / 3.));
}
}
