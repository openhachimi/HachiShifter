#pragma once
#include "../AudioEngine.h"
#include <iostream>

namespace hachi
{
inline bool runNativeOverlapCacheSmoke(const juce::File& root)
{
    if (root.createDirectory().failed()) return false;
    bool ok = true;
    juce::String log;
    const auto check = [&](const char* name, bool pass)
    {
        ok &= pass;
        log << name << "=" << (pass ? "PASS" : "FAIL") << "\n";
        std::cout << name << "=" << pass << std::endl;
    };
    const auto file = root.getChildFile("source.wav");
    {
        juce::AudioBuffer<float> pcm(1, 28800);
        for (int i = 0; i < pcm.getNumSamples(); ++i)
            pcm.setSample(0, i, static_cast<float>(.08 * std::sin(2 * juce::MathConstants<double>::pi * 261.6255653 * i / 48000.)));
        juce::WavAudioFormat wav;
        auto stream = file.createOutputStream();
        if (!stream) return false;
        stream->setPosition(0); stream->truncate();
        std::unique_ptr<juce::AudioFormatWriter> writer(wav.createWriterFor(stream.release(), 48000, 1, 24, {}, 0));
        if (!writer || !writer->writeFromAudioSampleBuffer(pcm, 0, pcm.getNumSamples())) return false;
    }
    ClipData clip;
    clip.id = "overhang"; clip.sourceFile = file;
    clip.durationSeconds = clip.sourceDurationSeconds = .6;
    clip.sourceTimeMap = {{0, 0}, {.6, .6}};
    NoteData a;
    a.id = "first"; a.label = "a"; a.durationSeconds = .6;
    a.midiNote = 65; a.sourceMidiCenter = 60; a.sourcePitchMeasured = true;
    a.contour = {{0, 0, 0, true}, {.6, 0, 0, true}};
    auto b = a;
    b.id = "next"; b.label = "i"; b.startSeconds = .3; b.durationSeconds = .3;
    b.midiNote = 72; b.contour = {{0, 0, 0, true}, {.3, 0, 0, true}};
    clip.notes = {a, b};
    TrackData track;
    track.id = "native"; track.trackType = TrackType::hachi; track.compose = true;
    track.pitchAlgorithm = PitchAlgorithm::mld5; track.normalizeVolume = false;
    track.mergeContiguousSource = false; track.mld5RenderPolicyInitialized = true;
    track.volume = .5f; track.clips = {clip};
    ProjectData closed; closed.tracks = {track};
    auto opened = closed; opened.tracks[0].allowNativeAudioOverlap = true;
    const auto coldKey = AudioEngine::diagnosticUtauRenderKey(closed, clip.id);
    const auto openKey = AudioEngine::diagnosticUtauRenderKey(opened, clip.id);
    check("overlap_changes_render_cache_identity", coldKey != openKey);
    check("overlap_changes_waveform_identity",
        AudioEngine::nativeClipWaveformHash(clip, closed.tracks[0])
            != AudioEngine::nativeClipWaveformHash(clip, opened.tracks[0]));
    const auto render = [&](AudioEngine& engine, const ProjectData& data, juce::AudioBuffer<float>& out)
    {
        engine.syncProject(data);
        const auto deadline = juce::Time::getMillisecondCounterHiRes() + 15000.;
        while (engine.renderProgress() && juce::Time::getMillisecondCounterHiRes() < deadline)
            juce::Thread::sleep(2);
        if (engine.renderProgress() || !engine.activeRenderWarnings().isEmpty()) return false;
        out.setSize(2, 28800); out.clear(); engine.setPosition(0); engine.play();
        for (int i = 0; i < out.getNumSamples(); i += 257)
            engine.getNextAudioBlock({&out, i, std::min(257, out.getNumSamples() - i)});
        engine.stop();
        return out.getMagnitude(0, out.getNumSamples()) > 1.e-6f;
    };
    const auto difference = [](const juce::AudioBuffer<float>& x, const juce::AudioBuffer<float>& y)
    {
        if (x.getNumSamples() != y.getNumSamples()) return 1.;
        double delta = 0;
        for (int ch = 0; ch < 2; ++ch) for (int i = 0; i < x.getNumSamples(); ++i)
            delta = std::max(delta, std::abs(double(x.getSample(ch, i) - y.getSample(ch, i))));
        return delta;
    };
    AudioEngine warm(false), fresh(false);
    warm.prepareToPlay(257, 48000); fresh.prepareToPlay(257, 48000);
    juce::AudioBuffer<float> off, onWarm, onFresh, offAgain;
    // This compact fixture does not prove that the overlap tail itself is
    // audible. The identity checks above prove that the option participates
    // in both cache domains; the renders below only prove that switching
    // identities cannot reuse the wrong cached PCM.
    const bool rendered = render(warm, closed, off) && render(warm, opened, onWarm)
        && render(fresh, opened, onFresh) && render(warm, closed, offAgain);
    check("same_engine_switch_and_fresh_engine_render", rendered);
    if (rendered)
    {
        check("warm_switch_matches_fresh_render_exactly", difference(onWarm, onFresh) == 0);
        check("switch_back_restores_original_PCM_exactly", difference(off, offAgain) == 0);
    }
    return root.getChildFile("verification.txt").replaceWithText(log) && ok;
}
}
