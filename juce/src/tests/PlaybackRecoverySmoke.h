#pragma once
#include "../AudioEngine.h"
#include <iostream>

namespace hachi
{
// A real output stream in the test process only. Silence the source player
// before the first transport start. Never change the OS volume or devices.
inline bool playbackRecoverySmoke(const juce::File& file, const juce::File& resampler)
{
    using State = AudioEngine::OutputState;
    bool ok = true;
    const auto check = [&](const char* name, bool value)
    {
        std::cout << name << "=" << value << std::endl;
        ok &= value;
    };
    ProjectModel model;
    juce::String error;
    if (!model.load(file, error)) { std::cout << error << std::endl; return false; }
    const auto project = model.readSnapshot();
    if (project->tracks.empty() || project->tracks.front().clips.empty()) return false;
    const auto& clip = project->tracks.front().clips.front();
    if (clip.notes.empty()) return false;
    const auto& endNote = clip.notes.back();
    const auto until = clip.startSeconds + endNote.startSeconds + endNote.durationSeconds;
    auto owner = std::make_unique<AudioEngine>();
    auto& engine = *owner;
    if (!engine.ensureOutputDevice(error)) { std::cout << error << std::endl; return false; }
    engine.sourcePlayer.setGain(0.0f);
    const auto before = engine.outputPulls.load();
    for (int n = 0; n < 200 && engine.outputPulls.load() - before < 3; ++n)
        juce::Thread::sleep(10);
    check("live_output_callbacks", engine.outputPulls.load() - before >= 3);
    if (!ok) return false;
    engine.setUtauResamplerFile(resampler);
    engine.selectEveryUtauNote(*project);
    engine.syncProject(*project);
    for (int n = 0; n < 1200 && engine.renderProgress(); ++n) juce::Thread::sleep(100);
    engine.refreshUtauWaveforms();
    const auto waves = engine.utauNoteWaveforms();
    check("selection_rendered", !engine.renderProgress() && engine.hasCurrentRenderedAudio()
        && waves && waves->size() == clip.notes.size() && engine.activeRenderWarnings().isEmpty()
        && engine.activeRenderBackends().contains("utau-resampler"));
    if (!ok) { std::cout << engine.activeRenderWarnings() << std::endl; return false; }
    auto start = until;
    for (const auto& note : *waves) start = std::min(start, note.startSeconds - note.leadInSeconds);
    std::cout << "selection=" << start << ".." << until << std::endl;
    auto& devices = engine.devices();
    const auto setup = devices.getAudioDeviceSetup();
    devices.getCurrentAudioDevice()->stop();
    engine.setPosition(start);
    engine.setPlayUntil(until);
    engine.play();
    const auto simulateTimeout = [&]
    {
        engine.outputWatch.lastAdvanceMs -= 30000.;
        engine.outputWatch.lastPullMs -= 30000.;
    };
    // The source is still open. Explicitly waiting for real media must not
    // be mistaken for stalled audio. The next lost callback must be noticed.
    juce::AudioBuffer<float> scratch(2, 512);
    auto pull = [&] { engine.getNextAudioBlock({ &scratch, 0, 512 }); };
    engine.playbackWaiting = true;
    simulateTimeout();
    pull();
    check("media_wait_exempt", engine.pollPlaybackOutput() == State::normal
          && std::abs(engine.position() - start) < 0.0001);
    engine.playbackWaiting = false;
    check("grace_period", engine.pollPlaybackOutput() == State::normal);
    const auto finish = [&]
    {
        bool moved = false;
        for (int n = 0; n < 500 && engine.isPlaying(); ++n)
        {
            juce::Thread::sleep(10);
            if (engine.pollPlaybackOutput() == State::failed) break;
            moved |= engine.position() > start && !engine.outputReconnecting();
        }
        return moved && !engine.isPlaying() && std::abs(engine.position() - until) < 1.1 / engine.playbackSampleRate();
    };
    juce::Thread::sleep(950);
    check("missing_callback_detected", engine.pollPlaybackOutput() == State::reconnecting);
    check("resumed_to_selection_end", finish());
    check("same_output", devices.getAudioDeviceSetup() == setup);
    if (!ok) return false;

    devices.getCurrentAudioDevice()->stop();
    engine.setPosition(start + (until - start) * 0.4);
    engine.play();
    const auto middle = engine.position();
    engine.playbackComponent = WavExportComponent::breath;
    pull(); // a callback arrives, but the project cursor did not move
    engine.playbackComponent = WavExportComponent::full;
    simulateTimeout();
    check("stuck_cursor_detected", engine.pollPlaybackOutput() == State::reconnecting);
    check("no_rewind", engine.position() >= middle - 0.0001);
    check("mid_selection_end", finish());
    if (!ok) return false;

    devices.closeAudioDevice();
    engine.setPosition(middle);
    engine.projectTimelineSample.store(std::llround(start * engine.playbackSampleRate()));
    engine.prepareToPlay(512, 44100.);
    check("rate_change_preserves_both_clocks", std::abs(engine.position() - middle) < 0.0001
          && std::abs(engine.projectTimelineSample.load() / 44100. - start) < 0.0001);
    auto retry = [&] { simulateTimeout(); return engine.pollPlaybackOutput(); };
    check("paused_stays_paused", retry() == State::normal && !devices.getCurrentAudioDevice());
    engine.lastOutputSetup->outputDeviceName = "HachiShifter absent test endpoint 358";
    engine.play();
    check("first_retry", retry() == State::reconnecting);
    engine.setPosition(middle - 0.1);
    check("seeking_is_not_recovery", engine.pollPlaybackOutput() == State::reconnecting);
    engine.setPosition(middle);
    const auto noLoop = engine.pollPlaybackOutput();
    check("limited_frequency", noLoop == State::reconnecting && engine.outputWatch.attempts == 1);
    engine.stop();
    check("stop_cancels_retry", retry() == State::normal && !engine.isPlaying());
    engine.play();
    for (int n = 0; n < 3; ++n) check("retry_missing_endpoint", retry() == State::reconnecting);
    check("failure_pauses_once", retry() == State::failed && !engine.isPlaying()
        && engine.playUntilSeconds.load() == 0. && retry() == State::normal);
    check("failure_keeps_cursor", std::abs(engine.position() - middle) < 0.0001);
    engine.lastOutputSetup = setup;
    check("device_returns", engine.ensureOutputDevice(error) && devices.getAudioDeviceSetup() == setup);
    check("recovery_does_not_autoplay", !engine.isPlaying());
    return ok;
}
}
