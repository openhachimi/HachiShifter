#pragma once
#include "../AudioEngine.h"
#include "../backend/RenderService.h"
#include "../cli/CommandLine.h"
#include <juce_audio_formats/juce_audio_formats.h>

namespace hachi::cli::psolaTest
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

// A diagnostic uses exactly the production RenderService. Like the editor, sample
// both MIDI lanes on the target clock. Only the second map coordinate uses source time.
inline bool readControls(const juce::File& file, backend::Mld5FileRenderRequest& request)
{
    const auto json = juce::JSON::parse(file);
    if (!json.isObject()) return false;
    const auto number = [](const juce::var& value)
    {
        return (value.isDouble() || value.isInt() || value.isInt64()) && std::isfinite(double(value));
    };
    const auto dt = json.getProperty("framePeriodMs", 5.);
    const auto duration = json.getProperty("targetDurationSeconds", request.sourceDurationSeconds);
    if (!number(dt) || !number(duration)) return false;
    request.framePeriodMs = double(dt);
    request.targetDurationSeconds = double(duration);
    if (request.framePeriodMs < 1. || request.framePeriodMs > 20.
        || request.targetDurationSeconds <= 0. || request.targetDurationSeconds > 600.) return false;
    const auto expected = int(std::ceil(request.targetDurationSeconds * 1000. / request.framePeriodMs - 1.e-7));
    const auto lane = [&](const char* name, auto& out, double low, double high, bool optional = false)
    {
        if (!json.hasProperty(name)) return optional;
        auto* values = json[name].getArray();
        if (!values || values->size() < expected || values->size() > expected + 2
            || (!request.sourceMidi.empty() && size_t(values->size()) != request.sourceMidi.size())) return false;
        out.reserve(size_t(values->size()));
        for (const auto& value : *values)
        {
            if (!number(value) || double(value) < low || double(value) > high) return false;
            out.push_back(float(value));
        }
        return true;
    };
    if (!lane("sourceMidi", request.sourceMidi, 0., 135.)
        || !lane("targetMidi", request.targetMidi, 0., 135.)
        || !lane("noteGain", request.noteGain, 0., 8., true)
        || !lane("formantSemitones", request.formantSemitones, -36., 36., true)
        || !lane("tension", request.tension, -1., 1., true)
        || !lane("breath", request.breath, -1., 1., true)) return false;
    const auto component = json.getProperty("component", "full").toString();
    if (component == "breath") request.exportComponent = WavExportComponent::breath;
    else if (component == "nonBreath") request.exportComponent = WavExportComponent::nonBreath;
    else if (component != "full") return false;

    auto& map = request.timeMap;
    if (!json.hasProperty("timeMap"))
        map = {{0., 0.}, {request.targetDurationSeconds, request.sourceDurationSeconds}};
    else
    {
        auto* list = json["timeMap"].getArray();
        if (!list || list->size() < 2) return false;
        for (const auto& row : *list)
        {
            if (row.size() != 2 || !number(row[0]) || !number(row[1])) return false;
            const double t = row[0], s = row[1];
            if (map.empty() ? t != 0. || s != 0. : t <= map.back().targetSeconds || s <= map.back().sourceSeconds)
                return false;
            map.push_back({t, s});
        }
        if (std::abs(map.back().targetSeconds - request.targetDurationSeconds) > 1.e-6
            || std::abs(map.back().sourceSeconds - request.sourceDurationSeconds) > 1.e-4) return false;
    }
    return true;
}

inline void render(const juce::StringArray& args, Session& session)
{
    backend::Mld5FileRenderRequest request;
    request.pitchBackend = backend::PitchRenderBackend::psola;
    request.sourceFile = juce::File(args[1].unquoted());
    const juce::File controls(args[2].unquoted()), output(args[3].unquoted());
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(request.sourceFile));
    if (output.exists() || output.isSymbolicLink() || output == request.sourceFile || output == controls
        || !output.hasFileExtension("wav") || !reader || reader->sampleRate < 8000. || reader->sampleRate > 192000.
        || reader->lengthInSamples <= 0 || reader->lengthInSamples > 600. * reader->sampleRate
        || !controls.existsAsFile() || controls.getSize() > 64 * 1024 * 1024)
    {
        std::cerr << "error=expected_audio_controls_and_new_wav" << std::endl;
        return completeCommand(2);
    }
    request.sourceDurationSeconds = double(reader->lengthInSamples) / reader->sampleRate;
    if (!readControls(controls, request))
    {
        std::cerr << "error=invalid_psola_controls" << std::endl;
        return completeCommand(2);
    }
    session.renderer = std::make_unique<backend::RenderService>();
    session.renderer->renderMld5File(std::move(request), [output](backend::RenderedAudio result)
    {
        std::cout << "backend=" << result.backend << " samples=" << result.buffer.getNumSamples()
                  << " rate=" << result.sampleRate << " warning=" << result.warning << std::endl;
        const bool ok = result.backend.startsWith("psola") && result.buffer.getNumSamples() > 0
            && result.warning.isEmpty() && writeNewWav(output, result.buffer, result.sampleRate);
        completeCommand(ok ? 0 : 4);
    });
}

// The fixture uses 44.1 kHz source PCM, independent 48 kHz playback, a nonlinear
// stretch map and two target plateaus. Verify the actual audio, not renderer metadata.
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
        std::cerr << "psola_project_request=fail" << std::endl;
        return false;
    }
    std::cout << "psola_reopen_uv_pitch_and_cache=pass" << std::endl;
    AudioEngine engine(false);
    engine.prepareToPlay(512, 48000.);
    const auto ready = [](AudioEngine& audio)
    {
        const auto deadline = juce::Time::getMillisecondCounterHiRes() + 30000.;
        while (audio.renderProgress() && juce::Time::getMillisecondCounterHiRes() < deadline)
            juce::Thread::sleep(3);
        std::cout << "backend=" << audio.activeRenderBackends() << " warnings=" << audio.activeRenderWarnings() << std::endl;
        return !audio.renderProgress() && audio.activeRenderWarnings().isEmpty()
            && audio.activeRenderBackends().contains("psola");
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
    const auto audiblePitch = [](const juce::AudioBuffer<float>& audio, double sampleRate)
    {
        for (const auto point : {std::pair{.22, 329.628}, std::pair{.68, 440.}})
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
                if (corr > best + .012) { best = corr; hz = sampleRate / lag; }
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
    return true;
}
}
