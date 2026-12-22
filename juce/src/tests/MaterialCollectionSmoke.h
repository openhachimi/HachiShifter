#pragma once
#include <iostream>
namespace hachi
{
void MainComponent::diagnosticMaterialCollection(const juce::File& folder, std::function<void(bool)> done)
{
    if (juce::SystemStats::getEnvironmentVariable("HACHI_TEST_SETTINGS_DIR", {}).isEmpty()
        || folder.createDirectory().failed() || !preferences) return done(false);
    const auto library = tuningFragmentLibraryFile();
    if (library.exists() || !library.isAChildOf(folder)) return done(false);
    const auto dir = folder.getChildFile("voice");
    if (dir.createDirectory().failed()) return done(false);
    const auto audioFile = dir.getChildFile("tone.wav");
    {
        constexpr int rate = 44100;
        juce::AudioBuffer<float> pcm(1, rate);
        for (int i = 0; i < rate; ++i)
            pcm.setSample(0, i, float(.44 * std::sin(juce::MathConstants<double>::twoPi * 220. * i / rate)));
        juce::WavAudioFormat wav;
        auto stream = audioFile.createOutputStream();
        if (!stream) return done(false);
        std::unique_ptr<juce::AudioFormatWriter> writer(wav.createWriterFor(stream.release(), rate, 1, 16, {}, 0));
        if (!writer || !writer->writeFromAudioSampleBuffer(pcm, 0, rate)) return done(false);
    }
    juce::String error;
    auto fail = [&](const char* what)
    {
        std::cout << "collection_failed=" << what << " " << error << std::endl;
        done(false);
    };
    ProjectData raw;
    if (!collection::fromRecording(audioFile, dir, {}, {}, raw, error)) return fail("raw");
    TuningFragment managed, linked, tuned;
    if (!collection::store(library, raw, "raw", "raw", true, {}, managed, error)
        || !collection::store(library, raw, "link", "raw", false, {}, linked, error))
        return fail("raw-store");
    std::vector<SampleRegionSetting> regions;
    for (int i = 0; i < 2; ++i)
    {
        auto& row = regions.emplace_back();
        row.name = i == 0 ? "ma" : "mi";
        row.materialAudioId = "voice";
        row.materialRegionId = row.name;
        row.regionStartSeconds = row.alignmentSeconds = .5 * i;
        row.regionEndSeconds = .5 * (i + 1);
        row.fixedDurationSeconds = 0.;
        row.role = NativeSegmentRole::vowel;
        if (!applyPronunciationTiming(row, pronunciationTimingFor(row), error)) return fail("timing");
    }
    regions.front().connectedNextRegionId = "mi";
    if (!OttoMaterialIO::saveAudio(dir.getChildFile("otto.ini"), audioFile, regions, error, {}, "voice"))
        return fail("manifest");
    ProjectData original, phrase;
    if (!collection::fromRecording(audioFile, dir, "voice", {"ma", "mi"}, original, error))
        return fail("segmented");
    auto& track = original.tracks.at(0);
    auto& notes = track.clips.at(0).notes;
    if (notes.size() != 2 || original.nativeConnections.size() != 1) return fail("linked regions");
    notes.front().pitchControlPoints = {{0., 61.f}, {.24, 63.f}, {.5, 61.f}};
    notes.front().amplitudeEnvelope = {{0., -7.f}, {.5, -3.f}};
    if (!ProjectModel::captureTuningFragment(original, track.id, {notes[0].id, notes[1].id}, phrase, error)
        || !collection::store(library, phrase, "tuned", "performance", true, "test", tuned, error)
        || tuned.sourceFiles != managed.sourceFiles || tuned.noteCount != 2) return fail("capture and deduplication");
    ProjectData partial;
    if (!ProjectModel::captureTuningFragment(original, track.id, {notes[1].id}, partial, error)
        || partial.tracks[0].clips.size() != 1 || partial.tracks[0].clips[0].notes.size() != 1
        || partial.tracks[0].clips[0].notes.front().connectedToPrevious || !partial.nativeConnections.empty()
        || std::abs(partial.tracks[0].clips[0].sourceOffsetSeconds - .5) > 1.e-6
        || std::abs(partial.tracks[0].clips[0].durationSeconds - .5) > 1.e-6)
        return fail("subset kept unrelated audio");
    std::cout << "collection_subset_trimmed=1" << std::endl;
    ProjectData restored;
    if (!collection::restore(library, linked.id, restored, error)) return fail("reference");
    if (!audioFile.appendText("modified") || collection::restore(library, linked.id, restored, error))
        return fail("reference change");
    error.clear();
    if (!audioFile.moveFileTo(dir.getChildFile("moved.wav")) || !collection::restore(library, tuned.id, restored, error))
        return fail("managed restore");
    if (!TuningFragmentStore(library).remove(linked.id, error) || !dir.getChildFile("moved.wav").existsAsFile())
        return fail("remove");
    std::cout << "collection_raw_segmented_tuned=1 reference_change_rejected=1 managed_survives_move=1" << std::endl;
    ProjectModel other;
    const auto lane = other.addTypedTrack(TrackType::hachi, "target");
    const auto first = other.applyTuningFragment(restored, lane, 1., error);
    const auto second = other.applyTuningFragment(restored, lane, 3., error);
    if (first.isEmpty() || second.isEmpty() || first == second) return fail("place");
    const auto data = other.readSnapshot();
    const auto& clips = data->tracks.front().clips;
    if (clips.size() != 2 || data->nativeConnections.size() != 2 || clips[0].notes.size() != 2
        || clips[0].notes[0].pitchControlPoints.size() != 3 || clips[0].notes[0].amplitudeEnvelope.size() != 2
        || clips[0].notes[0].pitchControlPoints[1].targetMidi != 63.f
        || clips[0].notes[0].amplitudeEnvelope.front().gainDb != -7.f
        || data->nativeConnections[1].leftNoteId != clips[1].notes[0].id
        || clips[0].notes[0].id == clips[1].notes[0].id || !other.undo()
        || other.readSnapshot()->tracks.front().clips.size() != 1 || !other.redo()
        || other.readSnapshot()->tracks.front().clips.size() != 2) return fail("remap, tuning or undo");
    std::cout << "collection_cross_project=1 remap=1 undo_redo=1" << std::endl;
    project.resetDocument();
    const auto target = project.addTypedTrack(TrackType::hachi, "target");
    project.dispatchPendingMessages();
    diagnosticSelectTrack(target);
    setAssetManagerVisible(true);
    if (!assetManager || !assetManager->onPlaceCollection || !assetManager->onPreviewCollection
        || !assetManager->onCollectSelection || !assetManager->onCollectRecording) return fail("UI callbacks");
    assetManager->showCollections(true);
    assetManager->onPlaceCollection(tuned.id);
    collectionWorkers.addJob([this, library, managed, done]
    {
        juce::String message;
        juce::TemporaryFile preview(".wav");
        const auto ok = collection::audition(library, managed.id, preview.getFile(), message)
            && preview.getFile().getSize() > 1000;
        std::cout << "collection_audition=" << ok << " " << message << std::endl;
        juce::MessageManager::callAsync([this, ok, done]
        {
            const auto count = assetManager->diagnosticCollectionList().getModel()->getNumRows();
            const auto state = project.readSnapshot();
            const auto placed = state->tracks.size() == 1 && state->tracks.front().clips.size() == 1;
            std::cout << "collection_list=" << count << " placed=" << placed << " status=" << statusLabel.getText() << std::endl;
            done(ok && count == 2 && placed);
        });
    });
}
}
