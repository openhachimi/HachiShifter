#pragma once
#include "../AudioEngine.h"
#include "../ProjectFileIO.h"
#include <iostream>

namespace hachi
{
inline bool runReferencePitchMenuSmoke()
{
#if JUCE_WINDOWS
    MainComponent main;
    const auto item = MainComponent::projectReferencePitchMenuItem;
    if (!main.diagnosticEditMenuItemEnabled(item).value_or(false)) return false;
    main.diagnosticChooseMenuItem(item);
    auto* dialog = dynamic_cast<juce::AlertWindow*>(juce::Component::getCurrentlyModalComponent());
    if (!dialog || !dialog->getTextEditor("hz")) return false;
    const auto until = [](auto ready)
    {
        const auto deadline = juce::Time::getMillisecondCounterHiRes() + 3000.;
        do
        {
            MSG msg{};
            for (int n = 0; n < 64 && PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE); ++n)
            {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
            if (ready()) return true;
            juce::Thread::sleep(5);
        } while (juce::Time::getMillisecondCounterHiRes() < deadline);
        return false;
    };
    auto* editor = dialog->getTextEditor("hz");
    editor->setText("220");
    const auto rejectsInvalid = until([&] { return !dialog->getButton(0)->isEnabled(); });
    editor->setText("442,5");
    const auto acceptsDecimal = until([&] { return dialog->getButton(0)->isEnabled(); });
    dialog->exitModalState(1);
    const auto applied = until([&] { return main.diagnosticProject().currentReferencePitchHz() == 442.5; });
    std::cout << "reference_pitch_edit_menu=" << (rejectsInvalid && acceptsDecimal && applied) << std::endl;
    return rejectsInvalid && acceptsDecimal && applied;
#else
    return true;
#endif
}

inline bool runNativeReferencePitchSmoke(const juce::File& folder)
{
    if (!folder.createDirectory().wasOk()) return false;
    constexpr int rate = 48000;
    constexpr double length = .8;
    constexpr int samples = 38400;
    auto wav = folder.getChildFile("tone-440.wav");
    juce::AudioBuffer<float> tone(1, samples);
    for (int i = 0; i < samples; ++i)
    {
        const auto phase = juce::MathConstants<double>::twoPi * 440.0 * i / rate;
        // A band-limited glottal pulse has broadband harmonic support for
        // WORLD's acoustic voicing detector; a lone sine may be classified UV.
        double voice = 0.;
        for (int harmonic = 1; harmonic < 45; ++harmonic)
            voice += std::sin(harmonic * phase) / harmonic;
        tone.setSample(0, i, float(.28 * voice));
    }
    juce::WavAudioFormat format;
    {
        auto stream = wav.createOutputStream();
        if (!stream || !stream->setPosition(0) || stream->truncate().failed()) return false;
        std::unique_ptr<juce::AudioFormatWriter> writer(format.createWriterFor(stream.get(), rate, 1, 24, {}, 0));
        if (!writer) return false;
        stream.release();
        if (!writer->writeFromAudioSampleBuffer(tone, 0, samples)) return false;
    }
    NoteData note;
    note.id = "note"; note.midiNote = note.sourceMidiCenter = 69; note.sourcePitchMeasured = true;
    note.durationSeconds = length;
    for (int i = 0; i <= 160; ++i) note.contour.push_back({i * .005, 0, 0, true});
    ClipData clip;
    clip.id = "clip"; clip.sourceFile = wav; clip.durationSeconds = clip.sourceDurationSeconds = length;
    clip.notes = {note};
    TrackData track;
    track.id = "native"; track.trackType = TrackType::hachi; track.compose = true; track.clips = {clip};
    bool passed = true;
    const auto check = [&](const char* label, bool value)
    {
        std::cout << label << "=" << value << std::endl;
        passed = passed && value;
    };
    const auto delta = 12.0 * std::log2(442.0 / 440.0);
    const auto marked = [&] {
        auto withUv = clip;
        for (auto& frame : withUv.notes.front().contour)
            if (frame.timeSeconds > .6) frame.voiced = false;
        return withUv;
    }();
    for (const auto kernel : {PitchAlgorithm::world, PitchAlgorithm::nsfHifigan, PitchAlgorithm::mld5,
             PitchAlgorithm::mld3, PitchAlgorithm::mld3Smooth, PitchAlgorithm::psola,
             PitchAlgorithm::llsm2, PitchAlgorithm::vocalShifter, PitchAlgorithm::wcsK0,
             PitchAlgorithm::wcsK1, PitchAlgorithm::wcsK2, PitchAlgorithm::wcsHF})
    {
        track.pitchAlgorithm = kernel;
        track.referencePitchHz = 440.0;
        const auto old = AudioEngine::diagnosticNativeRequest(marked, track);
        const auto before = AudioEngine::nativeClipWaveformHash(marked, track);
        track.referencePitchHz = 442.0;
        const auto tuned = AudioEngine::diagnosticNativeRequest(marked, track);
        bool correct = old.sourceMidi == tuned.sourceMidi && tuned.targetMidi.size() == old.targetMidi.size()
            && before != AudioEngine::nativeClipWaveformHash(marked, track);
        if (correct)
            for (size_t i = 0; i < tuned.targetMidi.size(); ++i)
            {
                double expected = old.targetMidi[i] > 0 ? old.targetMidi[i] + delta : 0;
                correct &= std::abs(tuned.targetMidi[i] - expected) < 1.e-5;
            }
        check("native_backend_target_uv_and_waveform_key", correct);
        if (kernel == PitchAlgorithm::mld5 || isMld3Pitch(kernel))
        {
            check("mld_source_hints_unchanged_target_intent_tuned",
                old.mld5SourceMidiHint == tuned.mld5SourceMidiHint &&
                std::abs(tuned.mld5TargetMidiIntent.at(60) - 69.0 - delta) < 1.e-5);
            auto gap = marked;
            auto& owner = gap.notes.front();
            for (auto& point : owner.contour)
                if (point.timeSeconds < .05) point.voiced = false;
            owner.contour[4].hasManualTarget = true;
            owner.contour[4].manualTargetCents = 100.f;
            const auto request = AudioEngine::diagnosticNativeRequest(gap, track);
            check("mld_missing_onset_preserves_manual_intent_and_mask",
                request.sourceMidi.at(4) == 0 && request.targetMidi.at(4) == 0
                && request.mld5SourceMidiHint.at(4) == 69.f
                && std::abs(request.mld5TargetMidiIntent.at(4)-70.-delta) < 1.e-5);
            for (auto role : {NativeSegmentRole::breath, NativeSegmentRole::noise, NativeSegmentRole::silence})
            {
                owner.nativeRole = role;
                const auto blocked = AudioEngine::diagnosticNativeRequest(gap, track);
                check("mld_explicit_uv_forbids_recovery", blocked.mld5SourceMidiHint.at(4) == 0
                    && blocked.mld5TargetMidiIntent.at(4) == 0);
            }
        }
    }
    {
        auto joined = track;
        joined.pitchAlgorithm = PitchAlgorithm::llsm2;
        joined.referencePitchHz = 440.;
        joined.clips = {clip, clip};
        auto& left = joined.clips[0];
        auto& right = joined.clips[1];
        right.id = "following";
        right.startSeconds = length;
        right.notes.front().id = "following-note";
        for (auto& part : joined.clips)
        {
            auto& n = part.notes.front();
            n.nativeIndependentPitch = true;
            n.midiNote += 5.f;
        }
        auto& onset = right.notes.front().contour.front();
        onset = {0., -6900.f, -6900.f, false};
        const auto a = AudioEngine::diagnosticNativeRequest(left, joined);
        const auto b = AudioEngine::diagnosticNativeRequest(right, joined);
        check("llsm_shared_edge_ignores_transposed_uv_sentinel",
              std::abs(a.targetMidi.back()-74.f) < .01f && b.targetMidi.front() == 0.f);
        onset.hasManualTarget = true;
        onset.manualTargetCents = 200.f;
        check("explicit_uv_handle_survives", ownPitchPoints(right.notes.front()).front().targetMidi == 76.f);
    }
    track.pitchAlgorithm = PitchAlgorithm::nsfHifigan;
    const auto chain = AudioEngine::mergedRequestFor({&clip}, track, {}, {});
    check("merged_neural_request_tuned_once", std::abs(chain.targetMidi.at(60) - 69.0 - delta) < 1.e-5);
    auto timing = clip;
    auto& placeholder = timing.notes.front();
    placeholder.materialRegionId = "timing-only";
    placeholder.midiNote = 60; placeholder.sourceMidiCenter = -1; placeholder.sourcePitchMeasured = false;
    placeholder.nativeSourceStartSeconds = 0.; placeholder.nativeSourceEndSeconds = length;
    placeholder.contour = {{0.,0,0,true},{length,0,0,true}};
    const auto pending = AudioEngine::diagnosticNativeRequest(timing, track);
    check("pending_import_keeps_original_pcm_at_custom_reference",
        std::none_of(pending.targetMidi.begin(), pending.targetMidi.end(), [](float midi){return midi > 0.f;})
            && backend::canPreserveNativeSource(pending, rate, samples, samples));

    // Test normal sync/export on the SAME engine, changing ONLY the project A4.
    // Estimate the period directly from the exported waveform, away from
    // attack and release. No renderer's pitch estimate enters the check.
    track.pitchAlgorithm = PitchAlgorithm::world;
    track.referencePitchHz = 440.;
    ProjectData project; project.tracks = {track};
    juce::String error;
    ProjectModel saved; saved.resetDocument(project);
    auto standard = folder.getChildFile("world-440.hjpx");
    juce::MemoryBlock legacyBytes;
    if (!saved.save(standard, error) || !standard.loadFileAsData(legacyBytes)) return false;
    const auto legacy = projectio::validatedTree(legacyBytes);
    check("default_project_has_no_reference_override", legacy.isValid() && !legacy.hasProperty("referencePitchHz"));
    ProjectModel cold;
    if (!cold.load(standard, error)) return false;
    check("legacy_load_uses_440", cold.currentReferencePitchHz() == 440.);
    check("invalid_reference_rejected", !cold.setReferencePitchHz(299.) && !cold.setReferencePitchHz(601.)
        && !cold.setReferencePitchHz(std::numeric_limits<double>::quiet_NaN()) && cold.currentReferencePitchHz() == 440.);
    check("set_reference", cold.setReferencePitchHz(442.));
    check("undo_reference", cold.undo() && cold.currentReferencePitchHz() == 440.);
    check("redo_reference", cold.redo() && cold.currentReferencePitchHz() == 442.);
    const auto changed = folder.getChildFile("world-442.hjpx");
    if (!cold.save(changed, error) || !saved.load(changed, error)) return false;
    check("reopen_reference", saved.currentReferencePitchHz() == 442. && saved.snapshot().tracks.front().referencePitchHz == 442.);
    for (const auto algorithm : {PitchAlgorithm::mld5, PitchAlgorithm::wcsK2})
    {
        auto alternate = saved.snapshot();
        alternate.tracks.front().pitchAlgorithm = algorithm;
        ProjectModel fixture; fixture.resetDocument(std::move(alternate));
        const auto name = algorithm == PitchAlgorithm::mld5 ? "mld5-442.hjpx" : "wcsK2-442.hjpx";
        if (!fixture.save(folder.getChildFile(name), error)) return false;
    }
    const auto newTrackId = saved.addTrack("New native track", true);
    const auto inherited = saved.snapshot();
    check("new_track_inherits_project_reference", std::any_of(inherited.tracks.begin(), inherited.tracks.end(),
        [&](const auto& lane){return lane.id == newTrackId && lane.referencePitchHz == 442.;}));
    AudioEngine engine(false);
    auto wait = [&]
    {
        const auto until = juce::Time::getMillisecondCounterHiRes() + 30000.0;
        while (engine.renderProgress() && juce::Time::getMillisecondCounterHiRes() < until)
            juce::Thread::sleep(5);
        return !engine.renderProgress();
    };
    const auto measure = [&](const juce::File& file) -> double
    {
        juce::AudioFormatManager formats; formats.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
        if (!reader) return 0.;
        const auto size = int(.4 * reader->sampleRate);
        juce::AudioBuffer<float> data(1, size);
        if (!reader->read(&data, 0, size, int(.2 * reader->sampleRate), true, false)) return 0.;
        const auto* audio = data.getReadPointer(0);
        const int minLag = int(reader->sampleRate / 560.), maxLag = int(reader->sampleRate / 340.);
        std::vector<double> correlation(maxLag + 1);
        for (int lag = minLag; lag <= maxLag; ++lag)
            for (int i = 0; i < size - maxLag; ++i)
                correlation[lag] += double(audio[i]) * audio[i + lag];
        const int peak = int(std::max_element(correlation.begin() + minLag, correlation.end()) - correlation.begin());
        if (peak == minLag || peak == maxLag) return 0.;
        const auto left = correlation[peak-1], middle = correlation[peak], right = correlation[peak+1];
        if (middle <= 0. || 2 * middle <= left + right) return 0.;
        const double displacement = .5 * (right - left) / (2 * middle - left - right);
        return reader->sampleRate / (peak + displacement);
    };
    for (int hz : {440, 442, 432, 440})
    {
        project.referencePitchHz = hz;
        engine.syncProject(project, true);
        const auto output = folder.getChildFile("world-" + juce::String(hz) + ".wav");
        if (!wait() || !engine.exportWav(output, error)) { std::cout << error << std::endl; return false; }
        const auto actual = measure(output);
        std::cout << "reference_hz=" << hz << " measured_hz=" << actual << std::endl;
        check("world_export_matches_project_reference", std::abs(actual - hz) < .7);
    }
    auto next = clip;
    next.id = "second-clip"; next.notes.front().id = "second-note"; next.startSeconds = .7;
    next.sourceFile = folder.getChildFile("second-source.wav");
    if (!wav.copyFileTo(next.sourceFile)) return false;
    project.tracks.front().clips.push_back(next);
    ProjectModel model; model.resetDocument(project);
    if (!model.setNativeVirtualConnection({"note", "second-note"}, true, error))
    { std::cout << error << std::endl; return false; }
    auto group = model.snapshot();
    std::vector<float> before;
    for (int hz : {440, 442})
    {
        group.referencePitchHz = hz;
        engine.syncProject(group, true);
        const auto traces = engine.diagnosticVirtualTargets();
        if (traces.size() != 1 || traces.front().targetMidi.empty() || !wait()) return false;
        const auto& target = traces.front().targetMidi;
        if (hz == 440) before = target;
        else
        {
            bool correct = target.size() == before.size();
            if (correct)
                for (size_t i = 0; i < target.size(); ++i)
                    correct &= std::abs(target[i] - before[i] - delta) < 1.e-5;
            check("virtual_group_retuned_once", correct);
        }
    }
    return passed;
}
}

