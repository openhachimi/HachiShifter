#pragma once
#include "../AudioEngine.h"
#include "../backend/RenderService.h"
#include <juce_audio_formats/juce_audio_formats.h>

namespace hachi::psolaTest
{
inline bool writeNewWav(const juce::File& path, const juce::AudioBuffer<float>& pcm, double rate)
{
    if (path.exists() || path.isSymbolicLink() || !path.hasFileExtension("wav")) return false;
    juce::TemporaryFile staged(path);
    {
        juce::WavAudioFormat wav;
        auto stream = staged.getFile().createOutputStream();
        if (!stream || !stream->openedOk()) return false;
        std::unique_ptr<juce::AudioFormatWriter> writer(wav.createWriterFor(
            stream.get(), rate, static_cast<unsigned>(pcm.getNumChannels()), 32, {}, 0));
        if (!writer) return false;
        stream.release();
        if (!writer->writeFromAudioSampleBuffer(pcm, 0, pcm.getNumSamples())) return false;
    }
    return !path.exists() && !path.isSymbolicLink() && staged.overwriteTargetFileWithTemporary();
}

inline bool smoke(const juce::File& folder)
{
    if (folder.createDirectory().failed()) return false;
    const auto source = folder.getNonexistentChildFile("psola-source", ".wav");
    constexpr int rate = 44100, length = rate * 8 / 10;
    juce::AudioBuffer<float> pcm(1, length);
    juce::Random rng(367);
    for (int i = 0; i < length; ++i)
    {
        const double phase = juce::MathConstants<double>::twoPi * 220. * i / rate;
        const auto voice = .15 * std::sin(phase) + .06 * std::sin(2. * phase) + .04 * std::sin(3. * phase);
        pcm.setSample(0, i, i < rate / 10 ? .12f * (rng.nextFloat() - .5f) : float(voice));
    }
    if (!writeNewWav(source, pcm, rate)) return false;
    NoteData note;
    note.id = "psola-note"; note.label = "a"; note.durationSeconds = 1.;
    note.midiNote = 64.f; note.sourceMidiCenter = 57.f;
    note.sourcePitchMeasured = true; note.nativeIndependentPitch = true;
    // Match a real editor gesture. Unauthored drift is limited by NativeExpressionBudget.
    note.pitchUserAuthored = true;
    for (int i = 0; i <= 200; ++i)
        note.contour.push_back({i * .005, 0.f, 0.f, i >= 20, i >= 110 ? 500.f : 0.f, i >= 110});
    ClipData clip;
    clip.id = "psola-clip"; clip.sourceFile = source; clip.notes = {note};
    clip.durationSeconds = 1.; clip.sourceDurationSeconds = .8;
    clip.sourceTimeMap = {{0., 0.}, {.1, .1}, {.9, .7}, {1., .8}};
    TrackData track;
    track.id = "psola-track"; track.trackType = TrackType::hachi; track.compose = true;
    track.nativeNsfAudio = true; track.normalizeVolume = false; track.clips = {clip};
    track.pitchAlgorithm = PitchAlgorithm::mld3;
    ProjectData data; data.tracks = {track};
    ProjectModel model;
    model.resetDocument(data);
    const auto previousHash = AudioEngine::nativeClipWaveformHash(clip, track);
    model.setTrackPitchAlgorithm(track.id, PitchAlgorithm::psola);
    juce::String error;
    const auto saved = folder.getChildFile("psola.hjpx");
    ProjectModel cold;
    if (!model.save(saved, error) || !cold.load(saved, error))
    {
        std::cerr << "project=" << error << std::endl;
        return false;
    }
    data = cold.snapshot();
    if (data.tracks.size() != 1 || data.tracks[0].clips.size() != 1
        || data.tracks[0].clips[0].notes.size() != 1) return false;
    const auto& lane = data.tracks[0];
    const auto request = AudioEngine::diagnosticNativeRequest(lane.clips[0], lane);
    if (lane.pitchAlgorithm != PitchAlgorithm::psola || pitchAlgorithmName(lane.pitchAlgorithm) != "psola"
        || AudioEngine::nativeClipWaveformHash(clip, lane) == previousHash
        || request.pitchBackend != backend::PitchRenderBackend::psola
        || request.targetMidi.size() <= 150 || request.targetMidi[8] != 0.f
        || std::abs(request.targetMidi[60] - 64.f) > .01f || std::abs(request.targetMidi[150] - 69.f) > .01f)
    {
        std::cerr << "psola_project_request=fail name=" << pitchAlgorithmName(lane.pitchAlgorithm)
                  << " frames=" << request.targetMidi.size() << " backend=" << int(request.pitchBackend) << std::endl;
        return false;
    }
    std::cout << "psola_reopen_uv_pitch_and_cache=pass" << std::endl;
    AudioEngine engine(false);
    engine.prepareToPlay(512, 48000.);
    const auto ready = [](AudioEngine& audio, const char* expected="psola")
    {
        const auto deadline = juce::Time::getMillisecondCounterHiRes() + 30000.;
        while (audio.renderProgress() && juce::Time::getMillisecondCounterHiRes() < deadline)
            juce::Thread::sleep(3);
        std::cout << "backend=" << audio.activeRenderBackends() << " warnings=" << audio.activeRenderWarnings() << std::endl;
        return !audio.renderProgress() && audio.activeRenderWarnings().isEmpty()
            && audio.activeRenderBackends().contains(expected);
    };
    engine.syncProject(data);
    if (!ready(engine)) return false;
    juce::AudioBuffer<float> live(2, 48000);
    live.clear();
    engine.setPosition(0.); engine.play();
    for (int i = 0; i < 48000; i += 512)
        engine.getNextAudioBlock({&live, i, std::min(512, 48000 - i)});
    engine.stop();

    // Reject both a dry fallback and a one-octave error. Evaluate comparable
    // stretches well inside voiced material and away from the pitch transition.
    const auto audiblePitch = [](const juce::AudioBuffer<float>& audio, double sampleRate, bool speech=false)
    {
        for (const auto point : {std::pair{.22, speech ? 220. : 329.628}, std::pair{.68, speech ? 220. : 440.}})
        {
            const int start = int(sampleRate * point.first), n = int(.20 * sampleRate);
            const auto* input = audio.getReadPointer(0, start);
            if (audio.getRMSLevel(0, start, n) < .005f) return false;
            double best = -1., hz = 0.;
            for (int lag = int(sampleRate / 525.); lag <= int(sampleRate / 187.); ++lag)
            {
                double xy = 0., xx = 0., yy = 0.;
                for (int j = 0; j < n; ++j)
                {
                    const double a = input[j], b = input[j + lag];
                    xy += a * b; xx += a * a; yy += b * b;
                }
                const auto corr = xy / std::sqrt(std::max(1.e-24, xx * yy));
                if (corr > best + .001) { best = corr; hz = sampleRate / lag; }
            }
            std::cout << "target=" << point.second << " measured=" << hz << " correlation=" << best << std::endl;
            if (best < .7 || std::abs(hz / point.second - 1.) > .04) return false;
        }
        return true;
    };
    if (!audiblePitch(live, 48000.)) return false;
    auto exporter = engine.createExportSession();
    juce::AudioFormatManager formats; formats.registerBasicFormats();
    juce::AudioBuffer<float> full(2, rate), noise(2, rate), voiced(2, rate);
    const auto exportPart = [&](WavExportComponent part, const char* name, juce::AudioBuffer<float>& pcmOut)
    {
        const auto wav = folder.getChildFile(name);
        exporter->syncProject(data, true, part);
        if (!ready(*exporter) || !exporter->exportWav(wav, error, {}, 0., 1., {rate, 2, 32, part}))
        {
            std::cerr << name << " export=" << error << std::endl;
            return false;
        }
        std::unique_ptr<juce::AudioFormatReader> file(formats.createReaderFor(wav));
        return file && file->sampleRate == rate && file->lengthInSamples == rate
            && file->read(&pcmOut, 0, rate, 0, true, true);
    };
    if (!exportPart(WavExportComponent::full, "psola.wav", full) || !audiblePitch(full, rate)
        || !exportPart(WavExportComponent::breath, "psola-noise.wav", noise)
        || !exportPart(WavExportComponent::nonBreath, "psola-voiced.wav", voiced)) return false;
    const auto onset = noise.getRMSLevel(0, 600, 2500), body = voiced.getRMSLevel(0, 9000, 9000);
    full.addFrom(0, 0, noise, 0, 0, rate, -1.f);
    full.addFrom(0, 0, voiced, 0, 0, rate, -1.f);
    const auto residual = full.getRMSLevel(0, 0, rate);
    std::cout << "onset=" << onset << " voiced=" << body << " stems_residual=" << residual << std::endl;
    if (!(onset > .001f && body > .005f && residual < 1.e-5f)) return false;
    data.tracks[0].clips[0].notes[0].gain = 0.f;
    if (!exportPart(WavExportComponent::full, "psola-muted.wav", full) || full.getMagnitude(0, rate) > 1.e-6f) return false;
    std::cout << "psola_playback_export_components_mute=pass" << std::endl;
    cold.setTrackPitchAlgorithm(track.id, PitchAlgorithm::speech);
    const auto revision=cold.revisionNumber();
    cold.transposeNote(note.id, 2.f);
    cold.setNotesMidi({note.id}, 81.f);
    cold.quantizeNotesMidi({note.id}, 5.f);
    cold.setNoteDrift(note.id, .3f);
    cold.setNoteModulation(note.id, .2f);
    cold.setNoteFormant(note.id, 4.f);
    cold.flattenNotePitch({note.id});
    std::cout << "speech_pitch_lock_revision=" << revision << "/" << cold.revisionNumber() << std::endl;
    if (cold.moveNativeNotes({note.id}, 0., 5.f, &error)
        || cold.setNotePitchCurve(note.id, {{0.,50.f},{.6,71.f}}, true)
        || cold.revisionNumber()!=revision) return false;
    if (!cold.moveNativeNotes({note.id},.125,4.f,&error)) {std::cerr<<error<<std::endl;return false;}
    const auto moved=cold.snapshot().tracks[0].clips[0];
    if (moved.notes.empty()) return false;
    std::cout << "speech_position=" << moved.startSeconds+moved.notes.front().startSeconds << " midi=" << moved.notes.front().midiNote << std::endl;
    if (std::abs(moved.startSeconds+moved.notes.front().startSeconds-.125)>.0001
        || moved.notes.front().midiNote!=note.midiNote || !cold.undo()) return false;
    std::cout << "speech_vertical_lock_and_horizontal_move=pass" << std::endl;
    ProjectModel speech;
    const auto speechFile=folder.getChildFile("speech.hjpx");
    if (!cold.save(speechFile,error)||!speech.load(speechFile,error)) return false;
    data=speech.snapshot();
    const auto& spoken=data.tracks.front();
    const auto controls=AudioEngine::diagnosticNativeRequest(spoken.clips.front(),spoken);
    if (!trackIsSpeech(spoken) || controls.pitchBackend!=backend::PitchRenderBackend::speech
        || std::any_of(controls.targetMidi.begin(),controls.targetMidi.end(),[](float x){return x!=0.f;})) return false;
    engine.syncProject(data);
    if (!ready(engine,"speech")) return false;
    live.clear();
    engine.setPosition(0.);engine.play();
    for (int i=0;i<48000;i+=512)
        engine.getNextAudioBlock({&live,i,std::min(512,48000-i)});
    engine.stop();
    if (!audiblePitch(live,48000.,true)) return false;
    const auto speechWav=folder.getChildFile("speech.wav");
    exporter->syncProject(data,true);
    if (!ready(*exporter,"speech") || !exporter->exportWav(speechWav,error,{},0.,1.,{rate,2,32,WavExportComponent::full})) return false;
    std::unique_ptr<juce::AudioFormatReader> file(formats.createReaderFor(speechWav));
    if (!file || file->lengthInSamples!=rate || !file->read(&full,0,rate,0,true,true)
        || !audiblePitch(full,rate,true)) return false;
    speech.setTrackPitchAlgorithm(track.id,PitchAlgorithm::psola);
    const auto back=speech.snapshot().tracks.front();
    if (AudioEngine::diagnosticNativeRequest(back.clips.front(),back).targetMidi!=request.targetMidi) return false;
    std::cout << "speech_time_stretch_export_and_return_to_psola=pass" << std::endl;
    return true;
}
}
