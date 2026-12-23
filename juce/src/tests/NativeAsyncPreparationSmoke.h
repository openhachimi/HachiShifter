#pragma once
#include "../AudioEngine.h"
#include <iostream>

namespace hachi
{
// Real engine/cache/mixer exercise. Optional real project reports timings only;
// no alternate renderer, project writer or inferred cache-hit instrumentation.
inline bool runNativeAsyncPreparationSmoke(const juce::File& folder,
                                           const juce::File& realProject = {})
{
    if (folder.createDirectory().failed()) return false;
    bool ok = true;
    juce::Array<juce::var> checks;
    const auto check = [&](const char* name, bool pass)
    {
        ok &= pass;
        std::cout << name << '=' << pass << std::endl;
        auto* row = new juce::DynamicObject;
        row->setProperty("name", name); row->setProperty("pass", pass);
        checks.add(juce::var(row));
    };
    const auto source = folder.getChildFile("async-source.wav");
    juce::AudioBuffer<float> pcm(1, 14400);
    for (int i = 0; i < pcm.getNumSamples(); ++i)
        pcm.setSample(0, i, .16f * std::sin(float(2 * juce::MathConstants<double>::pi * 440 * i / 48000.0)));
    auto stream = source.createOutputStream();
    if (!stream) return false;
    stream->setPosition(0); stream->truncate();
    juce::WavAudioFormat format;
    std::unique_ptr<juce::AudioFormatWriter> writer(format.createWriterFor(stream.get(), 48000, 1, 24, {}, 0));
    if (!writer) return false;
    stream.release();
    if (!writer->writeFromAudioSampleBuffer(pcm, 0, pcm.getNumSamples())) return false;
    writer.reset();

    ProjectData base;
    for (int index = 0; index < 2; ++index)
    {
        TrackData track;
        track.id = "async-track-" + juce::String(index); track.compose = true;
        track.pitchAlgorithm = PitchAlgorithm::mld5; track.renderOrder = RenderOrder::processThenSplice;
        track.mergeContiguousSource = false; track.normalizeVolume = false; track.volume = .1f;
        ClipData clip;
        clip.id = "async-clip-" + juce::String(index); clip.sourceFile = source;
        clip.durationSeconds = clip.sourceDurationSeconds = .3;
        NoteData note;
        note.id = "async-note-" + juce::String(index); note.label = "a";
        note.durationSeconds = .3; note.midiNote = 70; note.sourceMidiCenter = 69;
        note.sourcePitchMeasured = true; note.contour = {{0,0,0,true},{.3,0,0,true}};
        note.pitchControlPoints = {{0,70},{.3,70}};
        clip.notes = { note }; track.clips = { clip }; base.tracks.push_back(track);
    }
    AudioEngine engine(false); engine.prepareToPlay(256, 48000);
    const auto wait = [&]
    {
        const auto until = juce::Time::getMillisecondCounterHiRes() + 30000;
        while (engine.renderProgress() && juce::Time::getMillisecondCounterHiRes() < until)
            juce::Thread::sleep(2);
        return !engine.preparationPending() && !engine.renderProgress();
    };
    engine.syncProject(base);
    check("synchronous_api_prepares_and_renders", wait() && engine.hasCurrentRenderedAudio()
        && engine.activeRenderWarnings().isEmpty());
    const auto firstHash = engine.diagnosticLoadedNativeWaveformHash("async-clip-0");
    engine.syncProject(base);
    check("unchanged_native_tracks_reuse_prepared_artifacts", wait()
        && engine.diagnosticReusedPreparationTracks() == 2 && engine.diagnosticBuiltPreparationTracks() == 0);

    auto changed = base;
    changed.tracks[0].clips[0].notes[0].pitchControlPoints[1].targetMidi += .75f;
    engine.syncProject(changed);
    check("same_count_pitch_y_edit_rebuilds_only_affected_track", wait()
        && engine.diagnosticBuiltPreparationTracks() == 1 && engine.diagnosticReusedPreparationTracks() == 1
        && engine.diagnosticLoadedNativeWaveformHash("async-clip-0") != firstHash);
    engine.syncProject(base);
    check("undo_restores_exact_loaded_waveform_identity", wait()
        && engine.diagnosticLoadedNativeWaveformHash("async-clip-0") == firstHash);

    auto late = base;
    auto reference = std::make_shared<std::vector<NativeSourcePitchPoint>>();
    reference->push_back({0,69,69,true}); reference->push_back({.3,69,69,true});
    late.tracks[0].clips[0].nativeSourcePitch = reference;
    late.tracks[0].clips[0].nativeSourcePitchComplete = true;
    engine.syncProject(late);
    check("late_source_reference_without_music_revision_invalidates_preparation", wait()
        && engine.diagnosticBuiltPreparationTracks() == 1 && engine.diagnosticReusedPreparationTracks() == 1);
    auto nextReference = std::make_shared<std::vector<NativeSourcePitchPoint>>(*reference);
    nextReference->back().midi += .25f;
    late.tracks[0].clips[0].nativeSourcePitch = nextReference;
    engine.syncProject(late);
    check("same_count_source_reference_content_is_not_a_pointer_or_size_key", wait()
        && engine.diagnosticBuiltPreparationTracks() == 1 && engine.diagnosticReusedPreparationTracks() == 1);
    engine.syncProject(late);
    check("identical_late_analysis_reuses_again", wait() && engine.diagnosticReusedPreparationTracks() == 2);

    {
        auto local=late;auto second=local.tracks[0].clips[0];second.id="local-peer";
        second.startSeconds=.2;second.notes.front().id="local-peer-note";
        local.tracks[0].clips.push_back(std::move(second));
        engine.syncProject(local);const auto ready=wait();
        NativeVirtualGroup group;group.id="local-group";group.trackId=local.tracks[0].id;
        group.orderedNoteIds={"async-note-0","local-peer-note"};local.nativeVirtualGroups={group};
        engine.syncProject(local);
        check("local_bridge_graph_change_keeps_other_track_artifacts",ready&&wait()
            &&engine.diagnosticBuiltPreparationTracks()==1&&engine.diagnosticReusedPreparationTracks()==1
            &&engine.activeRenderWarnings().isEmpty());
        engine.syncProject(late);check("removing_local_graph_invalidates_only_its_track",wait()
            &&engine.diagnosticBuiltPreparationTracks()==1&&engine.diagnosticReusedPreparationTracks()==1);
    }

    // Queue many immutable snapshots before waiting. The final scope must win;
    // status and audio callback calls may not inherit a seconds-long prep lock.
    auto load = base;
    for (auto& track : load.tracks)
    {
        const auto prototype = track.clips.front();
        for (int i = 1; i < 48; ++i)
        {
            auto clip = prototype; clip.id += "-" + juce::String(i); clip.startSeconds = i * .31;
            clip.notes.front().id += "-" + juce::String(i); track.clips.push_back(std::move(clip));
        }
    }
    const auto before = engine.completedPreparationGeneration();
    const auto dispatchStart = juce::Time::getMillisecondCounterHiRes();
    engine.syncProjectAsync(std::move(load));
    const auto dispatchMs = juce::Time::getMillisecondCounterHiRes() - dispatchStart;
    auto latest = changed;
    for (int i = 0; i < 8; ++i)
    {
        latest.tracks[0].clips[0].notes[0].pitchControlPoints[1].targetMidi = 70.1f + i * .1f;
        engine.syncProjectAsync(latest);
    }
    double maxControlMs = 0, maxCallbackMs = 0;
    const auto deadline = juce::Time::getMillisecondCounterHiRes() + 30000;
    juce::AudioBuffer<float> block(2,256);
    while (engine.preparationPending() && juce::Time::getMillisecondCounterHiRes() < deadline)
    {
        auto start = juce::Time::getMillisecondCounterHiRes();
        juce::ignoreUnused(engine.trackPeak("async-track-0"), engine.renderProgress(), engine.hasCurrentRenderedAudio());
        maxControlMs = std::max(maxControlMs, juce::Time::getMillisecondCounterHiRes() - start);
        engine.setPosition(0); engine.play();
        start = juce::Time::getMillisecondCounterHiRes();
        engine.getNextAudioBlock({&block,0,256});
        maxCallbackMs = std::max(maxCallbackMs, juce::Time::getMillisecondCounterHiRes() - start);
        juce::Thread::sleep(1);
    }
    engine.stop();
    check("async_mailbox_finishes_latest_requested_generation", wait()
        && engine.completedPreparationGeneration() == before + 9);
    check("async_publication_matches_latest_pitch_not_superseded_snapshot",
        engine.diagnosticLoadedNativeWaveformHash("async-clip-0") == AudioEngine::nativeClipWaveformHash(
            latest.tracks[0].clips[0], latest.tracks[0]));
    check("async_submission_does_not_run_preparation_inline", dispatchMs < 250);
    check("controls_and_audio_callback_do_not_wait_for_full_preparation", maxControlMs < 250 && maxCallbackMs < 250);

    // Exact offline sync must supersede outstanding GUI work and export that
    // snapshot, not the former mailbox contents.
    engine.syncProjectAsync(changed);
    engine.syncProject(base);
    check("synchronous_barrier_supersedes_queued_async_snapshot", wait()
        && engine.diagnosticLoadedNativeWaveformHash("async-clip-0") == firstHash);
    juce::String exportError;
    check("prepared_snapshot_exports_through_existing_mixer", engine.exportWav(folder.getChildFile("async-final.wav"), exportError));

    auto* result = new juce::DynamicObject;
    result->setProperty("ok", ok); result->setProperty("checks", checks);
    result->setProperty("async_dispatch_ms", dispatchMs);
    result->setProperty("max_control_query_ms", maxControlMs);
    result->setProperty("max_audio_callback_ms", maxCallbackMs);
    if (realProject.existsAsFile())
    {
        ProjectModel model; juce::String error;
        if (model.load(realProject, error))
        {
            auto real = model.snapshot();
            AudioEngine actual(false); actual.prepareToPlay(256,48000);
            auto start = juce::Time::getMillisecondCounterHiRes(); actual.syncProject(real);
            result->setProperty("real_first_prepare_ms", juce::Time::getMillisecondCounterHiRes()-start);
            start = juce::Time::getMillisecondCounterHiRes(); actual.syncProject(real);
            result->setProperty("real_repeat_prepare_ms", juce::Time::getMillisecondCounterHiRes()-start);
            result->setProperty("real_repeat_reused_tracks", int(actual.diagnosticReusedPreparationTracks()));
            result->setProperty("real_repeat_built_tracks", int(actual.diagnosticBuiltPreparationTracks()));
        }
        else result->setProperty("real_load_error", error);
    }
    return folder.getChildFile("native-async-preparation.json").replaceWithText(juce::JSON::toString(juce::var(result),true)) && ok;
}
}
