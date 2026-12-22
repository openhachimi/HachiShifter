#pragma once
namespace hachi
{
void MainComponent::diagnosticTrackSourcePitch(const juce::File& folder, std::function<void(bool)> done)
{
    if (juce::SystemStats::getEnvironmentVariable("HACHI_TEST_SETTINGS_DIR", {}).isEmpty()
        || folder.createDirectory().failed()) return done(false);
    stopTimer();
    const auto source = folder.getChildFile("source-pitch-220.wav");
    {
        constexpr int rate = 44100;
        juce::AudioBuffer<float> pcm(1, rate);
        for (int i = 0; i < rate; ++i)
        {
            const auto phase = juce::MathConstants<double>::twoPi * 220.0 * i / rate;
            pcm.setSample(0, i, static_cast<float>(0.5 * std::sin(phase) + 0.15 * std::sin(2 * phase)));
        }
        auto stream = source.createOutputStream();
        if (!stream) return done(false);
        stream->setPosition(0); stream->truncate();
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatWriter> writer(wav.createWriterFor(stream.release(), rate, 1, 16, {}, 0));
        if (!writer || !writer->writeFromAudioSampleBuffer(pcm, 0, rate)) return done(false);
    }

    ProjectData data;
    for (int trackIndex = 0; trackIndex < 2; ++trackIndex)
    {
        TrackData track;
        track.id = track.name = "lane" + juce::String(trackIndex);
        track.trackType = TrackType::hachi;
        track.pitchAlgorithm = PitchAlgorithm::mld5;
        track.muted = true;
        ClipData clip;
        clip.id = track.id + "-parent";
        for (int i = 0; i < 2; ++i)
        {
            ClipData part;
            part.id = clip.id + "-part" + juce::String(i);
            part.sourceFile = source;
            part.startSeconds = part.sourceOffsetSeconds = i * 0.5;
            part.sourceDurationSeconds = part.durationSeconds = 0.5;
            part.nativeSourcePitchComplete = true;
            part.nativeSourcePitch = std::make_shared<const std::vector<NativeSourcePitchPoint>>(
                std::vector<NativeSourcePitchPoint>{{0.0, 91, 91, true}, {1.0, 91, 91, true}});
            clip.parts.push_back(part);
            NoteData note;
            note.id = part.id + "-note"; note.clipPartId = part.id;
            note.label = "kept"; note.startSeconds = part.startSeconds + 0.05; note.durationSeconds = 0.4;
            note.sourceMidiCenter = 91; note.sourcePitchMeasured = true; note.midiNote = 63;
            note.pitchControlPoints = {{0, 63.0f}, {0.4, 64.0f}};
            note.contour = {{0, 0, 0, true}, {0.193, 0, 0, true, 42.0f, true}, {0.4, 0, 0, true}};
            note.nativeSegments = {{"first", "ke", NativeSegmentRole::unknown, 0.0, 0.1},
                                   {"last", "pt", NativeSegmentRole::unknown, 0.1, 0.4}};
            clip.notes.push_back(note);
        }
        track.clips.push_back(std::move(clip));
        data.tracks.push_back(std::move(track));
    }
    TrackData ref;
    ref.id = "ref"; ref.referenceOnly = true;
    data.tracks.push_back(ref);
    project.resetDocument(std::move(data)); project.dispatchPendingMessages();
    const auto enabled = [this]
    {
        auto menu = getMenuForIndex(2, {});
        for (juce::PopupMenu::MenuItemIterator item(menu); item.next();)
            if (item.getItem().itemID == reanalyseSourcePitchMenuItem) return item.getItem().isEnabled;
        return false;
    };
    diagnosticSelectTrack("ref");
    if (enabled()) return done(false);
    diagnosticSelectTrack("lane0");
    const auto revision = project.revisionNumber();
    std::cout << "source_pitch_menu=" << enabled() << std::endl;
    if (!enabled()) return done(false);
    preferences->setValue("operation.confirmDestructive", true);
    menuItemSelected(reanalyseSourcePitchMenuItem, 2);
    auto* alert = dynamic_cast<juce::AlertWindow*>(juce::Component::getCurrentlyModalComponent());
    if (!alert) return done(false);
    alert->exitModalState(0);

    const auto start = juce::Time::getMillisecondCounterHiRes();
    auto poll = std::make_shared<std::function<void()>>();
    *poll = [this, enabled, done, start, revision, stage = 0,
             weak = std::weak_ptr<std::function<void()>>(poll)]() mutable
    {
        if (juce::Time::getMillisecondCounterHiRes() - start > 180000) return done(false);
        if (stage == 0)
        {
            const bool cancelled = project.revisionNumber() == revision && pendingNativeAnalyses == 0;
            std::cout << "source_pitch_cancelled=" << cancelled << std::endl;
            if (!cancelled) return done(false);
            menuItemSelected(reanalyseSourcePitchMenuItem, 2);
            auto* dialog = dynamic_cast<juce::AlertWindow*>(juce::Component::getCurrentlyModalComponent());
            if (!dialog) return done(false);
            dialog->exitModalState(1);
            ++stage;
        }
        else if (stage == 1 && pendingNativeAnalyses == 0)
        {
            std::cout << "source_pitch_trace=" << lastNativeAnalysisTrace << std::endl;
            const auto result = project.readSnapshot();
            const auto& clip = result->tracks[0].clips.front();
            const bool measured = clip.parts.size() == 2 && clip.notes.size() == 2
                && std::all_of(clip.parts.begin(), clip.parts.end(), [](const auto& part)
                    { return part.nativeSourcePitchComplete && part.nativeSourcePitch && part.nativeSourcePitch->size() > 2; })
                && std::all_of(clip.notes.begin(), clip.notes.end(), [](const auto& n)
                    { return n.sourcePitchMeasured && std::abs(n.sourceMidiCenter - 57.0f) < 1.0f; });
            const bool preserved = result->tracks[1].clips.front().notes.front().sourceMidiCenter == 91
                && std::all_of(clip.notes.begin(), clip.notes.end(), [](const auto& n)
                {
                    return n.midiNote == 63 && n.label == "kept" && n.durationSeconds == 0.4
                        && n.nativeSegments.size() == 2 && n.nativeSegments.back().sourceStartSeconds == 0.1
                        && n.pitchControlPoints.size() == 2 && n.pitchControlPoints.back().targetMidi == 64
                        && std::any_of(n.contour.begin(), n.contour.end(), [](const auto& p)
                            { return p.hasManualTarget && p.manualTargetCents == 42 && p.timeSeconds == 0.193; });
                });
            const bool undoRedo = project.undo()
                && project.readSnapshot()->tracks[0].clips.front().notes.front().sourceMidiCenter == 91
                && project.redo()
                && project.readSnapshot()->tracks[0].clips.front().notes.front().sourceMidiCenter != 91;
            std::cout << "source_pitch_measured=" << measured << "|preserved=" << preserved
                      << "|undo_redo=" << undoRedo << std::endl;
            if (!measured || !preserved || !undoRedo) return done(false);
            preferences->setValue("operation.confirmDestructive", false);
            menuItemSelected(reanalyseSourcePitchMenuItem, 2);
            preferences->setValue("operation.confirmDestructive", true);
            if (pendingNativeAnalyses != 1 || enabled()) return done(false);
            project.setTrackName("lane0", "newer edit");
            ++stage;
        }
        else if (stage == 2 && pendingNativeAnalyses == 0)
        {
            const bool stale = project.readSnapshot()->tracks[0].name == "newer edit"
                && statusLabel.getText() == strings.text("track.reanalyseSourcePitch.stale")
                && project.undo() && project.readSnapshot()->tracks[0].name == "lane0";
            std::cout << "source_pitch_stale_rejected=" << stale << std::endl;
            return done(stale);
        }
        if (auto next = weak.lock()) juce::Timer::callAfterDelay(40, [next] { (*next)(); });
    };
    juce::Timer::callAfterDelay(40, [poll] { (*poll)(); });
}
}
