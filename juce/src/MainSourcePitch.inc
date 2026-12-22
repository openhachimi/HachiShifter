// Included by MainComponent.cpp inside namespace hachi.
namespace
{
bool uiReanalyseSourcePitchEnabled()
{
    static const auto value = juce::SystemStats::getEnvironmentVariable(
        "HACHI_UI_REANALYSE_SOURCE_PITCH", {}).trim().toLowerCase();
    return value != "0" && value != "off" && value != "false";
}

bool sourcePitchTrackEligible(const TrackData& track)
{
    return !track.accompaniment && !track.referenceOnly && !trackUsesVoicebankSynthesis(track)
        && std::any_of(track.clips.begin(), track.clips.end(), backend::AnalysisService::canRefreshSourcePitch);
}
}

bool MainComponent::sourcePitchReanalysisBusy() const
{
    return closingUI || sourceEditActive || importInProgress || projectRegistrationOperation
        || japaneseAnnotationPublishing || communityDatasetImportBlocksProjectEdits()
        || exportWaitingForRender || exportWriter.valid() || mcpExportInProgress()
        || pendingNativeAnalyses > 0 || !nativeAnalysisTasks.empty();
}

void MainComponent::holdSourcePitchStatus(const juce::String& message)
{
    sourcePitchStatusUntil = juce::Time::getMillisecondCounterHiRes() + 6000.0;
    statusLabel.setText(message, juce::dontSendNotification);
}

void MainComponent::reanalyseSelectedTrackSourcePitch()
{
    if (!uiReanalyseSourcePitchEnabled()) return;
    if (sourcePitchReanalysisBusy())
    {
        holdSourcePitchStatus(strings.text("track.reanalyseSourcePitch.busy"));
        return;
    }
    const auto data = project.readSnapshot();
    const auto selected = std::find_if(data->tracks.begin(), data->tracks.end(),
        [this](const auto& track) { return track.id == selectedTrackId; });
    if (selected == data->tracks.end() || !sourcePitchTrackEligible(*selected)) return;
    int clips = 0, notes = 0;
    for (const auto& clip : selected->clips)
        if (backend::AnalysisService::canRefreshSourcePitch(clip))
        {
            ++clips;
            notes += static_cast<int>(clip.notes.size());
        }
    const auto body = strings.text("track.reanalyseSourcePitch.body")
        .replace("{clips}", juce::String(clips)).replace("{notes}", juce::String(notes));
    const auto trackId = selected->id;
    const auto session = data->materialBrowserSessionId;
    const auto revision = project.revisionNumber();
    const auto stale = [session, revision](MainComponent& main)
    {
        return main.project.revisionNumber() != revision
            || main.project.readSnapshot()->materialBrowserSessionId != session;
    };
    juce::Component::SafePointer<MainComponent> safe(this);
    confirmDestructive(strings.text("track.reanalyseSourcePitch"), [safe, trackId, stale, notes]
    {
        if (!safe || safe->closingUI) return;
        if (stale(*safe))
            return safe->holdSourcePitchStatus(safe->strings.text("track.reanalyseSourcePitch.stale"));
        if (safe->sourcePitchReanalysisBusy())
            return safe->holdSourcePitchStatus(safe->strings.text("track.reanalyseSourcePitch.busy"));
        const auto snapshot = safe->project.readSnapshot();
        const auto found = std::find_if(snapshot->tracks.begin(), snapshot->tracks.end(),
            [&](const auto& track) { return track.id == trackId; });
        if (found == snapshot->tracks.end()) return;
        const auto config = backend::AnalysisService::configFromProperties(safe->preferences.get());
        const auto index = static_cast<std::size_t>(found - snapshot->tracks.begin());
        ++safe->pendingNativeAnalyses;
        safe->nativeAnalysisName = found->name;
        safe->nativeAnalysisProgress = 0.0;
        safe->sourcePitchStatusUntil = 0.0;
        safe->statusLabel.setText(safe->strings.text("status.analyzing") + "  " + found->name
            + "  0%", juce::dontSendNotification);

        // This owned queue drains before MainComponent is destroyed. Copy only
        // the selected track, on the worker, from the immutable project view.
        safe->japaneseAnnotationWorkers.addJob([safe, snapshot, index, config, stale, notes]
        {
            ProjectData staged;
            backend::AnalysisStatus status;
            juce::String error;
            bool ok = false;
            try
            {
                staged.tracks.push_back(snapshot->tracks[index]);
                ok = backend::AnalysisService::reanalyseProjectSourcePitch(staged, config, error,
                    [safe, last = -1](double progress) mutable
                    {
                        const int percent = juce::roundToInt(100.0 * progress);
                        if (percent <= last) return;
                        last = percent;
                        juce::MessageManager::callAsync([safe, progress]
                        {
                            if (safe && !safe->closingUI && safe->pendingNativeAnalyses > 0)
                                safe->nativeAnalysisProgress = progress;
                        });
                    }, &status, true);
            }
            catch (const std::exception& exception) { error = juce::String::fromUTF8(exception.what()); }
            catch (...) { error = "Unexpected source pitch analysis error"; }
            juce::MessageManager::callAsync([safe, index, config, stale, notes, ok, error, status,
                                              staged = std::move(staged)]() mutable
            {
                if (!safe || safe->closingUI) return;
                --safe->pendingNativeAnalyses;
                safe->nativeAnalysisProgress = ok ? 1.0 : 0.0;
                const auto current = backend::AnalysisService::configFromProperties(safe->preferences.get());
                if (stale(*safe) || safe->sourcePitchReanalysisBusy()
                    || current.gameModelDirectory != config.gameModelDirectory || current.gameModel != config.gameModel
                    || current.fcpeModelPath != config.fcpeModelPath || current.inference != config.inference
                    || current.deviceIndex != config.deviceIndex)
                    return safe->holdSourcePitchStatus(safe->strings.text("track.reanalyseSourcePitch.stale"));
                if (!ok)
                {
                    if (error.isEmpty()) safe->holdSourcePitchStatus(safe->strings.text("status.analysisSkipped"));
                    else safe->showError(safe->strings.text("track.reanalyseSourcePitch.failed").replace("{error}", error));
                    return;
                }
                // The revision check and publication run in the same message
                // callback. Keep view changes made while the worker was active.
                auto merged = safe->project.snapshot();
                auto& measured = staged.tracks.front();
                if (index >= merged.tracks.size() || merged.tracks[index].id != measured.id)
                    return safe->holdSourcePitchStatus(safe->strings.text("track.reanalyseSourcePitch.stale"));
                merged.tracks[index].clips = std::move(measured.clips);
                safe->project.replace(std::move(merged));
                safe->lastNativeAnalysisBackend = backend::AnalysisService::backendText(status);
                safe->lastNativeAnalysisTrace = "source_pitch_reanalysis track=" + measured.id
                    + "\nactive=" + status.activeBackend + "\nnotes=" + juce::String(notes);
                safe->holdSourcePitchStatus(safe->strings.text("track.reanalyseSourcePitch.done")
                    .replace("{notes}", juce::String(notes)) + utf8(" · ") + safe->lastNativeAnalysisBackend);
            });
        });
    }, body, strings.text("track.reanalyseSourcePitch.confirm"));
}
