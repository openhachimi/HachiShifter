#pragma once
#include "../AudioEngine.h"
#include <iostream>

namespace hachi
{
inline bool runAsyncAudioRebuildSmoke(const juce::File& out)
{
    bool ok = true;
    juce::String log;
    const auto check = [&](const char* name, bool pass)
    {
        ok &= pass;
        log << name << "=" << (pass ? "PASS" : "FAIL") << "\n";
        std::cout << name << "=" << pass << std::endl;
    };

    AudioEngine engine(false);
    engine.enableAsyncCoordinator();
    ProjectData stale;
    TrackData oldTrack;
    oldTrack.id = "old-generation";
    oldTrack.pitchAlgorithm = PitchAlgorithm::mld5;
    oldTrack.compose = true;
    oldTrack.clips.reserve(20000);
    for (int i = 0; i < 20000; ++i)
    {
        ClipData clip;
        clip.id = "old-clip-" + juce::String(i);
        clip.startSeconds = i * 0.01;
        clip.durationSeconds = clip.sourceDurationSeconds = 0.01;
        clip.sourceFile = juce::File::getCurrentWorkingDirectory().getChildFile("missing-async-source.wav");
        NoteData note;
        note.id = "old-note-" + juce::String(i);
        note.durationSeconds = 0.01;
        clip.notes.push_back(std::move(note));
        oldTrack.clips.push_back(std::move(clip));
    }
    stale.tracks.push_back(std::move(oldTrack));
    NativeVirtualGroup invalid;
    invalid.id = "stale-invalid-group";
    invalid.trackId = "old-generation";
    invalid.orderedNoteIds = { "missing-note" };
    stale.nativeVirtualGroups.push_back(std::move(invalid));

    const auto queuedAt = juce::Time::getMillisecondCounterHiRes();
    const auto staleGeneration = engine.syncProjectAsync(std::move(stale));
    const auto queueMs = juce::Time::getMillisecondCounterHiRes() - queuedAt;
    log << "queue_ms=" << juce::String(queueMs, 3) << "\n";
    check("large_rebuild_is_accepted_without_waiting", queueMs < 100.0);
    const auto staleStartDeadline = juce::Time::getMillisecondCounterHiRes() + 10000.0;
    while (engine.asyncBuildRunningGenerationForDiagnostics() != staleGeneration
        && juce::Time::getMillisecondCounterHiRes() < staleStartDeadline)
        juce::Thread::sleep(1);
    check("stale_generation_enters_background_build",
        engine.asyncBuildRunningGenerationForDiagnostics() == staleGeneration);

    engine.play();
    juce::AudioBuffer<float> block(2, 256);
    block.clear();
    const auto positionBefore = engine.position();
    const auto callbackAt = juce::Time::getMillisecondCounterHiRes();
    engine.getNextAudioBlock({ &block, 0, block.getNumSamples() });
    const auto callbackMs = juce::Time::getMillisecondCounterHiRes() - callbackAt;
    log << "pending_callback_ms=" << juce::String(callbackMs, 3) << "\n";
    check("audio_block_does_not_wait_for_project_rebuild", callbackMs < 10.0
        && block.getMagnitude(0, block.getNumSamples()) == 0.f
        && engine.position() == positionBefore);

    ProjectData latest;
    const auto latestGeneration = engine.syncProjectAsync(std::move(latest));
    check("newer_rebuild_gets_newer_generation", latestGeneration > staleGeneration);
    const auto deadline = juce::Time::getMillisecondCounterHiRes() + 15000.0;
    bool published = false;
    while (juce::Time::getMillisecondCounterHiRes() < deadline)
    {
        if (!engine.renderProgress()) { published = true; break; }
        juce::Thread::sleep(2);
    }
    check("latest_generation_publishes", published);
    check("stale_generation_is_not_published", engine.activeRenderWarnings().isEmpty());
    check("transport_state_survives_publish", engine.isPlaying());

    if (out.createDirectory().failed()) return false;
    juce::String exportError;
    check("delegated_engine_exports_without_live_callback_race",
        engine.exportWav(out.getChildFile("delegated-empty.wav"), exportError) && exportError.isEmpty());

    AudioEngine cancelledEngine(false);
    cancelledEngine.enableAsyncCoordinator();
    ProjectData cancelProject;
    TrackData cancelTrack;
    cancelTrack.id = "cancel-generation";
    cancelTrack.clips.reserve(20000);
    for (int i = 0; i < 20000; ++i)
    {
        ClipData clip;
        clip.id = "cancel-clip-" + juce::String(i);
        clip.startSeconds = i * 0.01;
        clip.durationSeconds = clip.sourceDurationSeconds = 0.01;
        clip.sourceFile = juce::File::getCurrentWorkingDirectory().getChildFile("missing-cancel-source.wav");
        cancelTrack.clips.push_back(std::move(clip));
    }
    cancelProject.tracks.push_back(std::move(cancelTrack));
    const auto cancelGeneration = cancelledEngine.syncProjectAsync(std::move(cancelProject));
    const auto cancelStartDeadline = juce::Time::getMillisecondCounterHiRes() + 10000.0;
    while (cancelledEngine.asyncBuildRunningGenerationForDiagnostics() != cancelGeneration
        && juce::Time::getMillisecondCounterHiRes() < cancelStartDeadline)
        juce::Thread::sleep(1);
    const auto cancellationWasInFlight =
        cancelledEngine.asyncBuildRunningGenerationForDiagnostics() == cancelGeneration;
    const auto cancelAt = juce::Time::getMillisecondCounterHiRes();
    cancelledEngine.cancelProjectBuild(cancelGeneration);
    const auto cancelMs = juce::Time::getMillisecondCounterHiRes() - cancelAt;
    log << "cancel_request_ms=" << juce::String(cancelMs, 3) << "\n";
    const auto cancelFinishDeadline = juce::Time::getMillisecondCounterHiRes() + 10000.0;
    while (cancelledEngine.asyncBuildRunningGenerationForDiagnostics() == cancelGeneration
        && juce::Time::getMillisecondCounterHiRes() < cancelFinishDeadline)
        juce::Thread::sleep(1);
    check("cancel_stops_an_in_flight_build_without_publishing", cancellationWasInFlight
        && cancelledEngine.asyncBuildRunningGenerationForDiagnostics() != cancelGeneration
        && cancelMs < 100.0 && !cancelledEngine.renderProgress());

    return out.getChildFile("verification.txt").replaceWithText(log) && ok;
}
}
