#pragma once
#include "../ProjectModel.h"
#include "../AudioEngine.h"
#include "NoopHistorySmoke.h"
#include <algorithm>
#include <iostream>
#include <thread>

namespace hachi
{
inline bool projectSharingSmoke(const juce::File& folder)
{
    if (!folder.createDirectory().wasOk()) return false;
    bool ok = true;
    const auto check = [&](const char* label, bool value)
    {
        std::cout << label << '=' << value << std::endl;
        ok &= value;
    };
    check("no_op_history", noopHistorySmoke());
    ProjectData document;
    document.referencePitchHz = 442.0;
    TrackData track;
    track.id = "voice";
    track.name = "Voice";
    ClipData clip;
    clip.id = "clip";
    clip.durationSeconds = 480;
    clip.sourceDurationSeconds = 480;
    for (int n = 0; n < 2400; ++n)
    {
        NoteData note;
        note.id = "n" + juce::String(n);
        note.durationSeconds = .2;
        note.startSeconds = n * .2;
        for (int k = 0; k < 40; ++k) note.contour.push_back({k * .005, static_cast<float>(k)});
        clip.notes.push_back(std::move(note));
    }
    track.clips.push_back(std::move(clip));
    document.tracks.push_back(std::move(track));
    ProjectModel model;
    model.resetDocument(std::move(document));
    const auto first = model.readSnapshot();
    check("shared_readers", model.readSnapshot() == first && first->tracks.front().referencePitchHz == 442.0);
    auto isolated = model.snapshot();
    isolated.tracks[0].clips[0].notes[0].contour[0].relativeCents = 150;
    check("writable_draft_isolated", first->tracks[0].clips[0].notes[0].contour[0].relativeCents == 0);
    const auto now = [] { return juce::Time::getMillisecondCounterHiRes(); };
    constexpr int repeats = 32;
    size_t observed = 0;
    const auto begin = now();
    for (int n = 0; n < repeats; ++n)
        observed += model.snapshot().tracks[0].clips[0].notes.size();
    const auto copied = now();
    for (int n = 0; n < repeats; ++n)
        observed += model.readSnapshot()->tracks[0].clips[0].notes.size();
    const auto shared = now();
    check("benchmark_reads_same_notes", observed == 2 * repeats * 2400);
    std::cout << "reads=" << repeats << " notes=2400 frames=96000 detached_ms=" << copied-begin
              << " shared_ms=" << shared-copied << std::endl;
    const auto initial = model.revisionNumber();
    model.setTrackVolume("voice", 1.0f);
    model.setTrackMuted("unknown", true);
    model.setNoteModulation("n0", 1.0f);
    model.setTrackPan("voice", 0.0f);
    check("unchanged_no_history", !model.canUndo() && model.revisionNumber() == initial && model.readSnapshot() == first);
    model.setTrackVolume("voice", .25f);
    model.setTrackPan("voice", -2);
    model.setTrackName("voice", " Renamed ");
    model.setTrackSolo("voice", true);
    model.setTrackMuted("voice", true);
    const auto mixed = model.readSnapshot();
    const auto& controls = mixed->tracks[0];
    check("pinned_view_not_mutated", first->tracks[0].volume == 1.0f && controls.volume == .25f
        && controls.pan == -1 && controls.solo && controls.muted && controls.name == "Renamed");
    const auto beforeBatch = model.revisionNumber();
    check("atomic_missing_note", !model.setNoteGains({{"n0",.5f},{"missing",.5f}}, beforeBatch)
        && model.readSnapshot() == mixed && beforeBatch == model.revisionNumber());
    check("batch_gains", model.setNoteGains({{"n0",.25f},{"n2399",.75f}}, beforeBatch)
        && !model.setNoteGains({{"n0",.7f}}, beforeBatch));
    model.setNoteTension("n0", .5f);
    const auto edited = model.readSnapshot();
    const auto session = edited->materialBrowserSessionId;
    model.setLastActiveTrack("voice");
    model.setTrackEditorView("voice", {200,1,3,77}, session);
    const auto view = model.readSnapshot();
    model.setLastActiveTrack("voice");
    model.setTrackEditorView("voice", {200,1,3,77}, session);
    check("view_metadata_no_stale_read", view != edited && view == model.readSnapshot()
        && edited->lastActiveTrackId.isEmpty() && view->trackEditorViews.at("voice").leftSeconds == 3
        && model.revisionNumber() == beforeBatch + 2);
    model.replace(ProjectData{});
    model.setAssetManagerVisible(true);
    check("structure_undo_preserves_view", model.undo() && model.readSnapshot()->tracks.size() == 1
        && model.readSnapshot()->assetManagerVisible && model.readSnapshot()->lastActiveTrackId == "voice");
    bool undone = true;
    for (int k = 0; k < 7; ++k) undone &= model.undo();
    const auto original = model.readSnapshot();
    const auto& restored = original->tracks.front();
    check("mixed_history_undo", undone && !model.canUndo() && restored.name == "Voice" && restored.volume == 1
        && restored.pan == 0 && !restored.muted && !restored.solo && restored.clips[0].notes[0].tension == 0
        && restored.clips[0].notes[0].gain == 1 && restored.clips[0].notes.back().gain == 1);
    for (int k = 0; k < 7; ++k) undone &= model.redo();
    const auto redone = model.readSnapshot();
    const auto& notes = redone->tracks.front().clips[0].notes;
    check("mixed_history_redo", undone && redone->tracks[0].muted && redone->tracks[0].volume == .25f
        && notes[0].gain == .25f && notes.back().gain == .75f && notes[0].tension == .5f
        && model.redo() && model.readSnapshot()->tracks.empty() && model.undo());
    model.setNoteBreath("n0", .4f);
    check("new_edit_clears_redo", !model.canRedo());
    const auto editStart = now();
    for (int k = 0; k < 30; ++k) model.setTrackVolume("voice", .5f + k * .01f);
    std::cout << "volume_30_edits_ms=" << now() - editStart << std::endl;
    int depth = 0;
    while (model.undo()) ++depth;
    check("undo_depth_24", depth == 24);
    // Exercise structural and scalar history on the same long document.
    const auto baseline = model.contentFingerprint();
    const auto duplicate = model.duplicateTrack("voice");
    const bool moved = model.moveTrackBefore(duplicate,"voice");
    model.moveClip("clip",1.25);
    model.resizeNote("n2399",479.8,.32);
    model.setNoteGain("n0",.62f);
    model.removeTrack(duplicate);
    const auto changed = model.contentFingerprint();
    bool rolled = moved && duplicate.isNotEmpty() && changed != baseline;
    for (int k = 0; k < 6; ++k) rolled &= model.undo();
    check("structural_undo",rolled && model.contentFingerprint() == baseline);
    for (int k = 0; k < 6; ++k) rolled &= model.redo();
    check("structural_redo",rolled && model.contentFingerprint() == changed);
    auto beforeSplit = model.contentFingerprint();
    const auto split = model.splitNote("n42",.1);
    const auto afterSplit = model.contentFingerprint();
    check("split_history", split.isNotEmpty() && beforeSplit != afterSplit && model.undo()
        && model.contentFingerprint() == beforeSplit && model.redo() && model.contentFingerprint() == afterSplit);
    const auto moveStart = now();
    for (int k = 0; k < 24; ++k) model.moveClips({"clip"}, .01);
    const auto moveEnd = now();
    bool timeRestored = true;
    for (int k = 0; k < 24; ++k) timeRestored &= model.undo();
    const auto undoEnd = now();
    check("clip_time_round_trip",timeRestored && model.contentFingerprint() == afterSplit);
    std::cout << "clip_moves=24 move_ms=" << moveEnd-moveStart << " undo_ms=" << undoEnd-moveEnd << std::endl;

    const auto extra = model.addTrack("Extra");
    const auto originalRows = model.contentFingerprint();
    model.moveClips({"clip"},.25,1);
    const auto movedRows = model.contentFingerprint();
    check("row_move_history", extra.isNotEmpty() && movedRows != originalRows && model.undo() &&
        model.contentFingerprint()==originalRows && model.redo() && model.contentFingerprint()==movedRows
        && model.undo() && model.undo() && model.contentFingerprint()==afterSplit);
    ProjectModel::PointCurveEdit curve;
    curve.kind = ProjectModel::PointCurveEdit::amplitude;
    curve.noteId = "n0";
    curve.amplitudePoints = {{0.,-6.f},{.2,0.f}};
    const auto curveStart = now();
    const bool authored = model.setPointCurves({curve},model.revisionNumber());
    const auto curveMs = now()-curveStart;
    const auto curveState = model.contentFingerprint();
    check("curve_undo_redo",authored && curveState!=afterSplit && model.undo()
        && model.contentFingerprint()==afterSplit && model.redo() && model.contentFingerprint()==curveState);
    check("curve_repeat_noop",!model.setPointCurves({curve},model.revisionNumber()));
    std::cout << "single_curve_ms=" << curveMs << std::endl;

    ProjectData empty;
    TrackData input;
    input.id = "input";
    ClipData pending;
    pending.id = "pending";
    pending.durationSeconds = pending.sourceDurationSeconds = 1;
    input.clips.push_back(pending);
    empty.tracks.push_back(input);
    model.resetDocument(std::move(empty));
    const auto waiting = model.readSnapshot();
    const auto pendingRevision = model.revisionNumber();
    NoteData analysed;
    analysed.id = "analysed";
    analysed.durationSeconds = .15;
    check("analysis_republishes_without_undo", model.setClipNotesIfEmpty("pending", {analysed})
        && pendingRevision == model.revisionNumber() && !model.canUndo()
        && waiting->tracks[0].clips[0].notes.empty() && model.readSnapshot()->tracks[0].clips[0].notes.size() == 1);

    // Cross-clip pitch editing must still invalidate a neighbouring clip,
    // without appending that neighbour's note fields to every cache key.
    auto score = model.snapshot();
    auto& singer = score.tracks[0];
    singer.pitchAlgorithm = PitchAlgorithm::utau;
    singer.trackType = TrackType::utau;
    const auto key = [&]{ return AudioEngine::diagnosticUtauRenderKey(score, "pending"); };
    const auto shortKey = key();
    singer.clips.push_back(first->tracks.front().clips.front());
    singer.clips.back().startSeconds = 1.0;
    check("disjoint_clip_reused",key() == shortKey);
    singer.clips.back().startSeconds = .15;
    const auto longKey = key();
    check("bounded_neighbour_key", shortKey != longKey && shortKey.size() == longKey.size());
    singer.clips.back().notes.back().midiNote += 1;
    check("neighbour_pitch_invalidates", key() != longKey);
    singer.clips.back().notes.back().midiNote -= 1;
    check("neighbour_restore_reuses", key() == longKey);
    singer.clips.back().notes.back().utauFlags = "Mo35";
    check("neighbour_flags_invalidate", key() != longKey);
    std::cout << "key_bytes_single=" << shortKey.size() << " key_bytes_with_2400_neighbours=" << longKey.size() << std::endl;

    singer.clips.back().startSeconds = 1.;
    check("distant_pitch_flags_reused",key() == shortKey);
    singer.clips.back().startSeconds = .149;
    check("overlap_invalidates", key() != shortKey);
    singer.clips.back().startSeconds = .151;
    check("small_join_invalidates", key() != shortKey);

    // This fixture also runs through --render-project on the preceding build.
    const auto recording = folder.getChildFile("tone.wav");
    {
        juce::AudioBuffer<float> samples(2, 96000);
        for (int c = 0; c < 2; ++c)
            for (int k = 0; k < samples.getNumSamples(); ++k)
                samples.setSample(c, k, static_cast<float>(.09 * std::sin((191 + c * 80) * k * juce::MathConstants<double>::twoPi / 48000)));
        auto out = recording.createOutputStream();
        if (!out) return false;
        out->setPosition(0); out->truncate();
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatWriter> writer(wav.createWriterFor(out.release(),48000,2,24,{},0));
        if (!writer || !writer->writeFromAudioSampleBuffer(samples,0,samples.getNumSamples())) return false;
    }
    ProjectData mix;
    for (int t = 0; t < 3; ++t)
    {
        TrackData row;
        row.id = "row" + juce::String(t);
        row.name = row.id;
        row.compose = false;
        row.accompaniment = true;
        row.smoothOverlaps = t != 2;
        row.pan = .5f * (t - 1);
        for (int k = 0; k < 3; ++k)
        {
            ClipData sound;
            sound.id = row.id + "-" + juce::String(k);
            sound.sourceFile = recording;
            sound.durationSeconds = sound.sourceDurationSeconds = 1.123;
            sound.startSeconds = .135 * t + .433 * k;
            sound.fadeInSeconds = .031;
            sound.fadeOutSeconds = .058;
            row.clips.push_back(sound);
        }
        mix.tracks.push_back(std::move(row));
    }
    // Hold the same lock as a slow score rebuild. The callback must still
    // produce real PCM, and publication must expose the entire next mix.
    {
        AudioEngine audio(false);
        audio.prepareToPlay(512,48000.);
        audio.syncProject(mix);
        audio.play();
        juce::AudioBuffer<float> samples(2,512);
        juce::AudioSourceChannelInfo block(&samples,0,512);
        juce::WaitableEvent rebuilding, release;
        bool timeout = false;
        std::thread control([&] {
            const juce::ScopedWriteLock building(audio.renderLock);
            rebuilding.signal();
            timeout = !release.wait(2500);
        });
        const auto locked = rebuilding.wait(3000);
        const auto startBlock = now();
        audio.getNextAudioBlock(block);
        const auto callbackMs = now()-startBlock;
        release.signal();
        control.join();
        check("audio_during_rebuild",locked && !timeout && samples.getMagnitude(0,512)>.001f && audio.position()>0.);
        std::cout << "callback_frames=512 callback_ms=" << callbackMs << std::endl;
        for (auto& trackRow : mix.tracks) trackRow.volume = 0.f;
        audio.syncProject(mix);
        audio.getNextAudioBlock(block);
        check("new_mix_published", samples.getMagnitude(0,512)==0.f);
        audio.stop();
        for (auto& trackRow : mix.tracks) trackRow.volume = 1.f;
    }
    // No device is needed. Pause the callback sequence mid-selection to
    // export, then compare every subsequent sample to an uninterrupted pass.
    {
        AudioEngine live(false), uninterrupted(false);
        constexpr int frames = 512;
        constexpr double deviceRate = 44100.;
        constexpr double end = .5 + (3 * frames + 125) / deviceRate;
        for (auto* engine : { &live, &uninterrupted })
        {
            engine->prepareToPlay(frames, deviceRate);
            engine->syncProject(mix);
            engine->setUtauRenderNoteSelection({ "previous" });
            engine->setUtauRenderNoteSelection({ "current" });
            engine->diffSingerPlaybackHistory["singer"].contextKey = "previous-take";
            engine->setPosition(.5);
            engine->setPlayUntil(end);
            engine->masterLimiterGain.store(.4f); // Simulate recovery after a loud transient.
            engine->play();
        }
        juce::AudioBuffer<float> actual(2, frames), expected(2, frames);
        const auto matchingBlock = [&]
        {
            live.getNextAudioBlock({ &actual, 0, frames });
            uninterrupted.getNextAudioBlock({ &expected, 0, frames });
            for (int c = 0; c < 2; ++c)
                if (!std::equal(actual.getReadPointer(c), actual.getReadPointer(c) + frames,
                                expected.getReadPointer(c))) return false;
            return actual.getMagnitude(0, frames) > .001f && live.position() == uninterrupted.position()
                && live.isPlaying() == uninterrupted.isPlaying();
        };
        const auto unchanged = [&]
        {
            for (const auto& row : mix.tracks)
                if (live.trackPeak(row.id) <= 0.f || live.trackPeak(row.id) != uninterrupted.trackPeak(row.id))
                    return false;
            const auto history = live.diffSingerPlaybackHistory.find("singer");
            return live.isPlaying() && live.position() == uninterrupted.position()
                && live.playUntilSeconds.load() == end && live.playbackSampleRate() == deviceRate
                && live.diagnosticRenderPriorityPosition() == uninterrupted.diagnosticRenderPriorityPosition()
                && live.masterLimiterGain.load() == uninterrupted.masterLimiterGain.load()
                && live.utauRenderedNoteHistory == uninterrupted.utauRenderedNoteHistory
                && live.utauRenderNoteSelection == uninterrupted.utauRenderNoteSelection
                && live.utauRenderRequestGeneration == uninterrupted.utauRenderRequestGeneration
                && history != live.diffSingerPlaybackHistory.end() && history->second.contextKey == "previous-take";
        };
        check("export_transport_primed", matchingBlock() && live.position() > .5
              && live.masterLimiterGain.load() < 1.f && unchanged());

        juce::String exportError;
        const auto writeStem = [&](AudioEngine& engine, const juce::File& path)
        {
            return engine.exportWav(path, exportError, "row1", .25, .75, { 32000, 1, 24 });
        };
        const auto currentWav = folder.getChildFile("during-playback.wav");
        check("export_while_playing", writeStem(live, currentWav) && exportError.isEmpty() && unchanged());
        // A regular file cannot be the parent directory of another WAV.
        check("failed_export_while_playing", currentWav.existsAsFile()
              && !writeStem(live, currentWav.getChildFile("blocked.wav")) && exportError.isNotEmpty() && unchanged());

        auto offline = live.createExportSession();
        if (!offline) return false;
        check("export_session_clean", !offline->isPlaying() && offline->position() == 0.
              && offline->devices().getCurrentAudioDevice() == nullptr && offline->playbackSampleRate() == deviceRate
              && offline->playUntilSeconds.load() == 0. && offline->masterLimiterGain.load() == 1.f
              && offline->utauRenderedNoteHistory.empty() && offline->utauRenderNoteSelection.empty()
              && offline->diffSingerPlaybackHistory.empty());
        auto snapshot = mix;
        offline->syncProject(snapshot, true);
        check("export_preparation_preserves_transport", unchanged());
        check("playback_after_export_sample_exact", matchingBlock() && live.isPlaying()
              && matchingBlock() && live.isPlaying() && matchingBlock() && !live.isPlaying()
              && std::abs(live.position() - end) < 1.e-9 && actual.getMagnitude(125, frames - 125) == 0.f);

        // Rebuild the live plan from a modified document while the old plan
        // is pinned in the export session. Only the live stem should be silent.
        for (auto& row : snapshot.tracks) row.volume = 0.f;
        live.syncProject(snapshot);
        const auto offlineWav = folder.getChildFile("frozen-stem.wav");
        const auto silentWav = folder.getChildFile("muted-stem.wav");
        const auto readStem = [](const juce::File& path, juce::AudioBuffer<float>& pcm)
        {
            auto stream = path.createInputStream();
            if (!stream) return false;
            juce::WavAudioFormat wav;
            std::unique_ptr<juce::AudioFormatReader> reader(wav.createReaderFor(stream.release(), true));
            return reader && reader->sampleRate == 32000. && reader->numChannels == 1 && reader->bitsPerSample == 24
                && reader->lengthInSamples == pcm.getNumSamples()
                && reader->read(&pcm, 0, pcm.getNumSamples(), 0, true, false);
        };
        juce::AudioBuffer<float> before(1, 16000), frozen(1, 16000), muted(1, 16000);
        check("export_session_independent_after_resync", writeStem(*offline, offlineWav)
              && readStem(currentWav, before) && before.getMagnitude(0, 16000) > .001f
              && readStem(offlineWav, frozen)
              && std::equal(before.getReadPointer(0), before.getReadPointer(0) + 16000, frozen.getReadPointer(0)));
        check("live_export_uses_new_mix", writeStem(live, silentWav) && readStem(silentWav, muted)
              && muted.getMagnitude(0, 16000) == 0.f);
    }
    model.resetDocument(std::move(mix));
    juce::String error;
    check("mix_fixture_saved", model.save(folder.getChildFile("mix.hjpx"), error));
    return ok;
}
}
