#pragma once
#include "../backend/AnalysisService.h"

namespace hachi
{
inline bool MainComponent::diagnosticNativeImportDisplay(const juce::File& output, const juce::File& input)
{
#if JUCE_WINDOWS
    const auto settings = juce::SystemStats::getEnvironmentVariable("HACHI_TEST_SETTINGS_DIR", {});
    if (settings.isEmpty() || !preferences || !preferences->getFile().getFullPathName().contains(settings))
        return false;
    const auto folder = output.getChildFile("import-display-" + juce::Uuid().toString());
    if (!folder.createDirectory().wasOk()) return false;
    // Exercise a plain recording even if the original has an HJM/OTO sidecar.
    const auto wav = folder.getChildFile(input.getFileName());
    if (!input.copyFileTo(wav)) return false;
    const auto models = backend::AnalysisService::status(backend::AnalysisService::configFromEnvironment());
    if (!models.gameModelReady || !models.fcpeModelReady || !models.onnxRuntimeReady) return false;
    preferences->setValue("algorithm.gamePath", models.gameModelDirectory.getFullPathName());
    preferences->setValue("algorithm.fcpePath", models.fcpeModelPath.getFullPathName());
    stopTimer();
    setSize(1280, 850);
    project.resetDocument(ProjectData{});
    const auto firstTrack = project.addTrack("Previously active", true);
    const auto vocal = project.addTrack("Vocal", true);
    project.setTrackPitchAlgorithm(vocal, PitchAlgorithm::mld5);
    selectedTrackId = firstTrack;
    project.dispatchPendingMessages();
    timelineViewport.setViewPosition(0, 0);
    const auto drop = timelineViewport.getPosition() + juce::Point<int>(140,
        timeline.getRulerHeight() + timeline.getRowHeight() + 8);
    if (audioDropTarget(drop.x, drop.y).second != vocal || selectedTrackId != firstTrack) return false;
    const auto began = juce::Time::getMillisecondCounterHiRes();
    filesDropped({wav.getFullPathName()}, drop.x, drop.y);
    project.dispatchPendingMessages();
    auto data = project.snapshot();
    if (data.tracks.size() != 2 || data.tracks.back().clips.size() != 1 || !data.tracks.front().clips.empty()) return false;
    const auto& initial = data.tracks.back().clips.front();
    const auto focusChanged = selectedTrackId == vocal && selectedClipId == initial.id;
    std::cout << "drop_focused_target=" << focusChanged << std::endl;
    if (pendingNativeAnalyses == 0 || !initial.notes.empty() || initial.nativeSourcePitch) return false;

    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    auto reader = std::unique_ptr<juce::AudioFormatReader>(formats.createReaderFor(wav));
    if (!reader) return false;
    // Pick an audible window without consulting pitch. Recordings can start silently.
    juce::int64 probe = 0;
    const auto step = juce::jmax<juce::int64>(1, juce::roundToInt(reader->sampleRate * 0.25));
    for (; probe < reader->lengthInSamples; probe += step)
    {
        juce::Range<float> levels;
        reader->readMaxLevels(probe, std::min(step, reader->lengthInSamples - probe), &levels, 1);
        if (std::max(std::abs(levels.getStart()), std::abs(levels.getEnd())) > .06f) break;
    }
    if (probe >= reader->lengthInSamples) return false;
    const auto lookAt = [&](double time, float midi)
    {
        pianoViewport.setViewPosition(std::max(0, pianoRoll.pixelForSeconds(time) - 105), pianoRoll.viewPixelForMidi(midi));
    };
    lookAt(initial.startSeconds + probe / reader->sampleRate, 68.f);
    const auto capture = [&] { return pianoRoll.createComponentSnapshot(pianoViewport.getViewArea()); };
    const auto differences = [](const juce::Image& a, const juce::Image& b)
    {
        if (a.getBounds() != b.getBounds()) return -1;
        int count = 0;
        for (int y = 25; y < a.getHeight(); ++y)
            for (int x = 59; x < a.getWidth(); ++x)
                if (a.getPixelAt(x, y) != b.getPixelAt(x, y)) ++count;
        return count;
    };
    const auto save = [&](const juce::Image& image, const char* name)
    {
        auto out = folder.getChildFile(name).createOutputStream();
        return out && juce::PNGImageFormat().writeImageToStream(image, *out);
    };
    pianoRoll.setShowWaveforms(false);
    pianoRoll.setShowPitchLine(false);
    pianoRoll.setShowOriginalPitchLine(false);
    pianoRoll.setShowNativeWaveforms(false);
    const auto blank = capture();
    pianoRoll.setShowNativeWaveforms(true);
    juce::Image wave;
    int waveformPixels = 0;
    const auto thumbnailDeadline = juce::Time::getMillisecondCounterHiRes() + 15000.;
    // The real thumbnail runs independently; keep the queued pitch publication
    // pending until both pre-analysis frames have been compared.
    do
    {
        wave = capture();
        waveformPixels = differences(blank, wave);
        if (waveformPixels > 100) break;
        juce::Thread::sleep(35);
    } while (juce::Time::getMillisecondCounterHiRes() < thumbnailDeadline);
    pianoRoll.setShowNativeWaveforms(false);
    pianoRoll.setShowPitchLine(true);
    pianoRoll.setShowOriginalPitchLine(true);
    const auto pendingPitchPixels = differences(blank, capture());
    pianoRoll.setShowNativeWaveforms(true);
    const auto pending = capture();
    std::cout << "pending_waveform_pixels=" << waveformPixels << "|pending_pitch_pixels=" << pendingPitchPixels
              << "|elapsed_ms=" << juce::Time::getMillisecondCounterHiRes()-began << std::endl;
    const auto pendingSaved = save(pending, "pending.png");
    const auto deadline = began + 900000.;
    while (pendingNativeAnalyses > 0 && juce::Time::getMillisecondCounterHiRes() < deadline)
    {
        MSG message{};
        for (int n = 0; n < 128 && PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE); ++n)
        {
            if (message.message == WM_QUIT) { PostQuitMessage(static_cast<int>(message.wParam)); return false; }
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
        juce::Thread::sleep(10);
    }
    project.dispatchPendingMessages();
    data = project.snapshot();
    const auto& measured = data.tracks.back().clips.front();
    if (pendingNativeAnalyses != 0 || !measured.nativeSourcePitchComplete || !measured.nativeSourcePitch) return false;
    const auto note = std::find_if(measured.notes.begin(), measured.notes.end(), [](const auto& n)
    {
        return !n.nativeUnpitched && n.sourcePitchMeasured && n.durationSeconds > .04
            && std::any_of(n.contour.begin(), n.contour.end(), [](const auto& p) { return p.voiced; });
    });
    if (note == measured.notes.end()) return false;
    lookAt(measured.startSeconds + note->startSeconds, note->midiNote + 5.f);
    pianoRoll.setShowPitchLine(false);
    pianoRoll.setShowOriginalPitchLine(false);
    const auto noPitch = capture();
    pianoRoll.setShowPitchLine(true);
    pianoRoll.setShowOriginalPitchLine(true);
    const auto complete = capture();
    const auto measuredPitchPixels = differences(noPitch, complete);
    std::cout << "notes=" << measured.notes.size() << "|source_frames=" << measured.nativeSourcePitch->size()
              << "|measured_pitch_pixels=" << measuredPitchPixels << "|output=" << folder.getFullPathName() << std::endl;
    return pendingSaved && save(complete, "complete.png") && focusChanged && waveformPixels > 100
        && pendingPitchPixels == 0 && measuredPitchPixels > 5;
#else
    juce::ignoreUnused(output, input);
    return false;
#endif
}
}
