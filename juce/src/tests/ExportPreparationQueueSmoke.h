#pragma once
#include "../MainComponent.h"
#include "SmokeTrace.h"
#include <iostream>

namespace hachi
{
// The export queue: an export asked for while the song's audio is still being
// prepared must be QUEUED (wait for the preparation generation it asked for,
// then write that finished snapshot) instead of refused with "Project audio
// preparation is still running".
//
// One command covers both directions, because the switch is read once per
// process: with HACHI_EXPORT_PREP_QUEUE unset the queued path is asserted (the
// export succeeds and its bytes equal a settled export of the same content);
// with HACHI_EXPORT_PREP_QUEUE=0 the old refusal is asserted (the same call
// fails and writes nothing). Neither mode has a relaxed assertion -- each
// asserts its own contract strictly.
namespace exportQueueSmokeDetail
{
inline juce::String sha256OfFile(const juce::File& file)
{
    juce::MemoryBlock bytes;
    if (!file.existsAsFile() || !file.loadFileAsData(bytes) || bytes.getSize() == 0)
        return {};
    return juce::SHA256(bytes.getData(), bytes.getSize()).toHexString();
}

// A real 440 Hz tone; the same shape the async-preparation fixture uses, so the
// engine really renders this clip instead of skipping an empty one.
inline bool writeTone(const juce::File& file)
{
    juce::AudioBuffer<float> pcm(1, 19200);
    for (int i = 0; i < pcm.getNumSamples(); ++i)
        pcm.setSample(0, i, .16f * std::sin(float(2 * juce::MathConstants<double>::pi * 440 * i / 48000.0)));
    auto stream = file.createOutputStream();
    if (stream == nullptr) return false;
    stream->setPosition(0);
    stream->truncate();
    juce::WavAudioFormat format;
    std::unique_ptr<juce::AudioFormatWriter> writer(
        format.createWriterFor(stream.get(), 48000, 1, 24, {}, 0));
    if (writer == nullptr) return false;
    stream.release();
    return writer->writeFromAudioSampleBuffer(pcm, 0, pcm.getNumSamples());
}

// Polls `ready` on the message thread and then runs `then(ok)`; the real 30 Hz
// window tick keeps running underneath, which is what the heartbeat measures.
struct Wait final : juce::Timer
{
    std::function<bool()> ready;
    std::function<void(bool)> then;
    int remaining = 8000; // 25 ms steps: 200 s
    Wait(std::function<bool()> r, std::function<void(bool)> t)
        : ready(std::move(r)), then(std::move(t)) { startTimer(25); }
    void timerCallback() override
    {
        if (ready()) { stopTimer(); auto next = std::move(then); delete this; next(true); }
        else if (--remaining <= 0) { stopTimer(); auto next = std::move(then); delete this; next(false); }
    }
};
}

inline void MainComponent::diagnosticExportPreparationQueue(const juce::File& folder,
                                                            juce::File projectFile,
                                                            std::function<void(bool)> done)
{
    using namespace exportQueueSmokeDetail;
    folder.createDirectory();
    smokeTraceWrite("diagnosticExportPreparationQueue:start");
    struct Report { bool ok = true; juce::Array<juce::var> checks; juce::var extra; };
    auto report = std::make_shared<Report>();
    report->extra = new juce::DynamicObject();
    const auto queueMode = AudioEngine::exportQueuesForPreparation();
    report->extra.getDynamicObject()->setProperty("queue_enabled", queueMode);
    const auto check = [report](const juce::String& name, bool passed)
    {
        auto* item = new juce::DynamicObject;
        item->setProperty("name", name);
        item->setProperty("passed", passed);
        report->checks.add(item);
        report->ok = report->ok && passed;
        std::cout << name << "=" << passed << std::endl;
    };
    const auto note = [report](const juce::String& name, juce::var value)
    {
        report->extra.getDynamicObject()->setProperty(name, value);
    };
    const auto finish = [report, folder, done]
    {
        smokeTraceWrite("finish:begin");
        auto* result = new juce::DynamicObject;
        result->setProperty("passed", report->ok);
        result->setProperty("extra", report->extra);
        result->setProperty("checks", report->checks);
        folder.getChildFile("export-preparation-queue.json")
            .replaceWithText(juce::JSON::toString(juce::var(result), true));
        done(report->ok);
        smokeTraceWrite("finish:done-called");
    };

    // ---- Part A: engine, deterministic, no window -------------------------
    // The synthetic project is two native MLD5 tracks over one 0.4 s tone: the
    // same shape the async-preparation fixture uses, so preparation really
    // renders these clips and "pending when the export was asked for" is a real
    // preparation rather than an empty one.
    {
        const auto source = folder.getChildFile("queue-source.wav");
        if (!writeTone(source)) { check("fixture_tone_written", false); finish(); return; }
        ProjectData base;
        for (int index = 0; index < 2; ++index)
        {
            TrackData track;
            track.id = "queue-track-" + juce::String(index); track.compose = true;
            track.pitchAlgorithm = PitchAlgorithm::mld5;
            track.renderOrder = RenderOrder::processThenSplice;
            track.mergeContiguousSource = false; track.normalizeVolume = false; track.volume = .1f;
            ClipData clip;
            clip.id = "queue-clip-" + juce::String(index); clip.sourceFile = source;
            clip.durationSeconds = clip.sourceDurationSeconds = .4;
            NoteData note_ {};
            note_.id = "queue-note-" + juce::String(index); note_.label = "a";
            note_.durationSeconds = .4; note_.midiNote = 70; note_.sourceMidiCenter = 69;
            note_.sourcePitchMeasured = true; note_.contour = {{0,0,0,true},{.4,0,0,true}};
            note_.pitchControlPoints = {{0,70},{.4,70}};
            clip.notes = { note_ };
            track.clips = { clip };
            base.tracks.push_back(track);
        }
        AudioEngine engine(false);
        engine.prepareToPlay(256, 48000);
        const auto settle = [&engine]
        {
            const auto deadline = juce::Time::getMillisecondCounterHiRes() + 60000;
            while ((engine.preparationPending() || engine.renderProgress())
                   && juce::Time::getMillisecondCounterHiRes() < deadline)
                juce::Thread::sleep(2);
            return !engine.preparationPending() && !engine.renderProgress();
        };
        juce::String exportError;
        engine.syncProject(base);
        check("engine_settled_before_reference_export", settle());
        const auto referenceA = folder.getChildFile("reference-before-edit.wav");
        check("reference_export_of_settled_content",
            engine.exportWav(referenceA, exportError) && referenceA.getSize() > 44);
        const auto shaA = sha256OfFile(referenceA);
        // A real content edit: a 3-semitone target on the existing last control
        // point, plus a second region later in the song. Both change the mixed
        // PCM (pitch and length), so "same bytes" can never be satisfied by a
        // stale generation.
        auto changed = base;
        auto& editedTrack = changed.tracks[0];
        auto& editedNote = editedTrack.clips[0].notes[0];
        editedNote.pitchControlPoints.back().targetMidi += 3.0f;
        editedNote.midiNote += 3;
        {
            auto second = editedTrack.clips.front();
            second.id = "queue-clip-0-late";
            second.startSeconds = .5;
            second.notes.front().id = "queue-note-0-late";
            second.notes.front().startSeconds = 0.0;
            editedTrack.clips.push_back(std::move(second));
        }
        engine.syncProject(changed);
        settle();
        const auto referenceB = folder.getChildFile("reference-after-edit.wav");
        check("reference_export_of_edited_content",
            engine.exportWav(referenceB, exportError) && referenceB.getSize() > 44);
        const auto shaB = sha256OfFile(referenceB);
        check("fixture_edit_changes_the_audio", shaA.isNotEmpty() && shaB.isNotEmpty() && shaA != shaB);

        // The defect window: ask for the export in the same stack that submits
        // the preparation -- exactly what an edit-then-export click does.
        const auto queuedFile = folder.getChildFile("queued-while-pending.wav");
        engine.syncProjectAsync(changed);
        const auto pendingAtRequest = engine.preparationPending();
        double reportedWaitSeconds = -1.0;
        ExportWait wait;
        wait.waited = [&reportedWaitSeconds](double seconds) { reportedWaitSeconds = seconds; };
        const auto waitStartMs = juce::Time::getMillisecondCounterHiRes();
        const auto queuedOk = engine.exportWav(queuedFile, exportError, {}, 0.0, 0.0, {}, wait);
        const auto waitedMs = juce::Time::getMillisecondCounterHiRes() - waitStartMs;
        note("engine_queue_wait_ms", waitedMs);
        note("engine_queue_reported_wait_s", reportedWaitSeconds);
        check("preparation_was_pending_at_export_request", pendingAtRequest);
        if (queueMode)
        {
            check("queued_export_wrote_the_file", queuedOk && queuedFile.getSize() > 44);
            check("queued_export_matches_settled_export_of_same_edit",
                queuedOk && sha256OfFile(queuedFile) == shaB);
            check("queued_export_is_not_the_previous_generation",
                queuedOk && sha256OfFile(queuedFile) == shaB && shaB != shaA);
            check("queued_export_waited_on_the_completion_signal",
                reportedWaitSeconds >= 0.0 && waitedMs >= 0.0
                && engine.completedPreparationGeneration() >= engine.requestedPreparationGeneration()
                && !engine.preparationPending());
            // Cancelling the queued wait must leave it promptly, without a file
            // and without a hanging state.
            engine.syncProjectAsync(changed);
            const auto cancelledFile = folder.getChildFile("cancelled-in-queue.wav");
            ExportWait cancelWait;
            cancelWait.cancelled = [] { return true; };
            juce::String cancelError;
            const auto cancelStartMs = juce::Time::getMillisecondCounterHiRes();
            const auto cancelOk = engine.exportWav(cancelledFile, cancelError, {}, 0.0, 0.0, {}, cancelWait);
            const auto cancelMs = juce::Time::getMillisecondCounterHiRes() - cancelStartMs;
            check("cancel_leaves_the_queue_promptly_without_writing",
                !cancelOk && !cancelledFile.existsAsFile() && cancelMs < 500.0);
            check("cancel_reports_its_specific_reason",
                cancelError.containsIgnoreCase("cancel"));
            settle(); // the still-running preparation finishes; nothing is left hanging
            check("cancel_leaves_the_engine_publishable",
                !engine.preparationPending() && engine.exportWav(cancelledFile, cancelError)
                && sha256OfFile(cancelledFile) == shaB);
        }
        else
        {
            check("old_path_refused_while_preparation_pending",
                !queuedOk && exportError == "Project audio preparation is still running");
            check("old_path_wrote_no_file", !queuedFile.existsAsFile());
            check("old_path_succeeds_once_preparation_is_done",
                settle() && engine.exportWav(queuedFile, exportError)
                && sha256OfFile(queuedFile) == shaB);
        }
        engine.stop();
    }

    // ---- Part B: the real window, when a project is given ----------------
    if (!projectFile.existsAsFile())
    {
        finish();
        return;
    }

    // 30 Hz heartbeat probe. Anything that blocks the message thread -- the
    // "wait for the preparation inside the export" idea included -- stalls this
    // probe and the window's own tick together, so the largest gap between two
    // probes is the freeze metric.
    struct Heartbeat final : juce::Timer
    {
        double last = 0.0, started = 0.0, maxGap = 0.0, maxGapAt = 0.0;
        // Split by phase: the wait for preparation is what the queue adds, the
        // write is the pre-existing offline pass. A stall in one says nothing
        // about the other.
        double maxGapWaiting = 0.0, maxGapWriting = 0.0;
        MainComponent* owner = nullptr;
        int ticks = 0;
        std::function<juce::String()> status;
        juce::String waitingPrefix;
        bool sawWaitingStatus = false;
        juce::String statusAtMaxGap;
        void timerCallback() override
        {
            const auto now = juce::Time::getMillisecondCounterHiRes();
            if (last > 0.0)
            {
                const auto gap = now - last;
                if (owner != nullptr && owner->exportWriting)
                    maxGapWriting = std::max(maxGapWriting, gap);
                else
                    maxGapWaiting = std::max(maxGapWaiting, gap);
                if (gap > maxGap)
                {
                    maxGap = gap;
                    maxGapAt = now - started;
                    statusAtMaxGap = status ? status() : juce::String{};
                }
            }
            last = now; ++ticks;
            if (status && !sawWaitingStatus)
            {
                const auto text = status();
                if (text.isNotEmpty() && waitingPrefix.isNotEmpty() && text.startsWith(waitingPrefix))
                    sawWaitingStatus = true;
            }
        }
        void begin()
        {
            started = last = juce::Time::getMillisecondCounterHiRes();
            maxGap = 0.0; maxGapAt = 0.0; ticks = 0; statusAtMaxGap.clear();
            maxGapWaiting = 0.0; maxGapWriting = 0.0;
            startTimerHz(30);
        }
        void end() { stopTimer(); }
    };
    auto heartbeat = std::make_shared<Heartbeat>();
    heartbeat->owner = this;
    heartbeat->status = [safe = juce::Component::SafePointer<MainComponent>(this)]
    { return safe == nullptr ? juce::String{} : safe->statusLabel.getText(); };
    heartbeat->waitingPrefix = strings.text("status.exportWaitingPreparation")
        .upToFirstOccurrenceOf("{seconds}", false, false);
    const auto wait = [](std::function<bool()> ready, std::function<void(bool)> then)
    { new Wait(std::move(ready), std::move(then)); };

    ProjectModel source;
    juce::String loadError;
    if (!source.load(projectFile, loadError))
    {
        check("project_load_failed", false);
        finish();
        return;
    }
    auto loaded = source.snapshot();
    juce::String trackId;
    for (const auto& track : loaded.tracks)
        if (track.compose && !track.clips.empty()) { trackId = track.id; break; }
    check("window_project_loaded", trackId.isNotEmpty() && !loaded.tracks.empty());
    if (trackId.isEmpty()) { finish(); return; }
    project.replace(loaded);
    project.dispatchPendingMessages();
    heartbeat->begin();
    const auto fileA = folder.getChildFile("window-settled-export.wav");
    const auto fileB1 = folder.getChildFile("window-queued-export.wav");
    const auto fileB2 = folder.getChildFile("window-settled-export-after-edit.wav");
    const WavExportOptions options { 48000, 2, 24 };
    auto shaA = std::make_shared<juce::String>();
    auto shaB = std::make_shared<juce::String>();
    auto shaB2 = std::make_shared<juce::String>();
    auto referenceWriteGap = std::make_shared<double>(0.0);

    // 1) A settled export of the content as loaded. The queued export must not
    //    match its bytes once the content has been edited. Its write is also the
    //    baseline for "does the queued write behave like a plain write".
    wait([this] { return !audio.preparationPending() && !audio.renderProgress(); },
        [=](bool readyA) {
        check("window_settled_before_reference_export", readyA);
        startExport({{trackId, "queue-window", fileA}}, {}, {}, options);
        heartbeat->begin();
        wait([this] { return !exportWaitingForRender; }, [=](bool doneA) {
            heartbeat->end();
            note("window_reference_export_max_gap_ms", heartbeat->maxGap);
            note("window_reference_export_wait_max_gap_ms", heartbeat->maxGapWaiting);
            note("window_reference_export_write_max_gap_ms", heartbeat->maxGapWriting);
            note("window_reference_export_ticks", heartbeat->ticks);
            *referenceWriteGap = std::max(heartbeat->maxGap, heartbeat->maxGapWriting);
            check("window_settled_export_wrote_a_file", doneA && fileA.getSize() > 44);
            *shaA = sha256OfFile(fileA);
            // 2) Edit the content and export in the same stack. The old window
            //    called finishExport() here and failed with "still running"; the
            //    queued one defers and the tick writes once the snapshot is in.
            auto edited = project.snapshot();
            auto editFound = false;
            for (auto& track : edited.tracks)
            {
                if (track.id != trackId) continue;
                // Two guaranteed-audible edits: half the track gain and a
                // 3-semitone target on one note. Either alone already changes
                // the mixed PCM, so an unchanged file can only mean the export
                // used the previous generation.
                track.volume *= 0.5f;
                for (auto& clip : track.clips)
                    for (auto& note_ : clip.notes)
                    {
                        if (editFound) continue;
                        note_.pitchControlPoints.back().targetMidi += 3.0f;
                        note_.midiNote += 3;
                        editFound = true;
                    }
                if (editFound) break;
            }
            check("window_edit_found_a_note", editFound);
            project.replace(edited);
            project.dispatchPendingMessages();
            const auto pendingAtRequest = audio.preparationPending();
            // startExport itself copies the whole project on the message thread
            // (pre-existing, identical in both modes); measure it separately so
            // the heartbeat below covers the queue wait and the write only.
            const auto startClock = juce::Time::getMillisecondCounterHiRes();
            startExport({{trackId, "queue-window", fileB1}}, {}, {}, options);
            const auto startExportMs = juce::Time::getMillisecondCounterHiRes() - startClock;
            // The call the old tick made as soon as it believed the song was
            // ready. On the queued path it must not fail or drop the request.
            finishExport();
            heartbeat->begin(); // the queue wait and the write; no setup cost
            note("window_start_export_ms", startExportMs);
            check("window_edit_leaves_preparation_pending_at_export", pendingAtRequest);
            // Queue-specific: the early finish must not drop the request. On the
            // old path it does, which is exactly the defect the other branch
            // records below.
            if (queueMode)
                check("window_export_survives_the_early_finish",
                    exportWaitingForRender && !pendingExport.empty());
            wait([this] { return !exportWaitingForRender; }, [=](bool doneB) {
                heartbeat->end();
                note("window_queue_heartbeat_ticks", heartbeat->ticks);
                note("window_queue_heartbeat_max_gap_ms", heartbeat->maxGap);
                note("window_queue_max_gap_at_ms", heartbeat->maxGapAt);
                note("window_queue_status_at_max_gap", heartbeat->statusAtMaxGap);
                note("window_queue_wait_max_gap_ms", heartbeat->maxGapWaiting);
                note("window_queue_write_max_gap_ms", heartbeat->maxGapWriting);
                note("window_queue_saw_waiting_status", heartbeat->sawWaitingStatus);
                if (queueMode)
                {
                    check("window_queued_export_wrote_the_file", doneB && fileB1.getSize() > 44);
                    *shaB = sha256OfFile(fileB1);
                    check("window_queued_export_is_not_the_previous_generation",
                        shaB->isNotEmpty() && *shaB != *shaA);
                    check("window_waiting_status_was_shown", heartbeat->sawWaitingStatus);
                    // What the queue adds is the wait: that phase must keep the
                    // 30 Hz heartbeat alive. The write phase is the plain
                    // offline pass, compared against the settled export above.
                    check("window_wait_kept_the_heartbeat_live",
                        heartbeat->ticks >= 10 && heartbeat->maxGapWaiting > 0.0
                        && heartbeat->maxGapWaiting < 250.0);
                    const auto queuedMaxGap = heartbeat->maxGap;
                    // 3) The same edited content exported from a settled engine:
                    //    the queued file must be byte-identical to this one.
                    wait([this] { return !audio.preparationPending() && !audio.renderProgress(); },
                        [=](bool readyB2) {
                        check("window_settled_before_second_reference_export", readyB2);
                        startExport({{trackId, "queue-window", fileB2}}, {}, {}, options);
                        wait([this] { return !exportWaitingForRender; }, [=](bool doneB2) {
                            *shaB2 = sha256OfFile(fileB2);
                            check("window_queued_export_matches_settled_export_of_same_edit",
                                doneB2 && shaB2->isNotEmpty() && *shaB == *shaB2);
                            // 4) The old-code scenario as its own baseline: a
                            //    re-rendering edit, let the song settle, THEN
                            //    export. The first tick after such a preparation
                            //    rebuilds the native waveform snapshot (2.5-3.1 s
                            //    on this project, measured with no export at all),
                            //    so the queue must not make the worst gap worse.
                            auto plainEdit = project.snapshot();
                            auto plainEdited = false;
                            for (auto& track : plainEdit.tracks)
                            {
                                if (track.id != trackId) continue;
                                track.volume *= 0.5f;
                                for (auto& clip : track.clips)
                                    for (auto& note_ : clip.notes)
                                    {
                                        if (plainEdited) continue;
                                        note_.pitchControlPoints.back().targetMidi += 2.0f;
                                        note_.midiNote += 2;
                                        plainEdited = true;
                                    }
                                break;
                            }
                            project.replace(plainEdit);
                            project.dispatchPendingMessages();
                            heartbeat->begin();
                            const auto fileC = folder.getChildFile("window-post-edit-settled-export.wav");
                            wait([this] { return !audio.preparationPending() && !audio.renderProgress(); },
                                [=](bool readyC) {
                                note("window_post_edit_prepare_max_gap_ms", heartbeat->maxGap);
                                check("window_post_edit_settled", readyC);
                                startExport({{trackId, "queue-window", fileC}}, {}, {}, options);
                                wait([this] { return !exportWaitingForRender; }, [=](bool doneC) {
                                    heartbeat->end();
                                    note("window_post_edit_settled_export_max_gap_ms", heartbeat->maxGap);
                                    check("window_post_edit_settled_export_wrote_a_file",
                                        doneC && fileC.getSize() > 44);
                                    check("window_queue_adds_no_stall_to_a_plain_export",
                                        queuedMaxGap < std::max(heartbeat->maxGap, 500.0) * 1.5 + 500.0);
                                    // 5) The queue has to be cancellable from the
                                    //    window itself: ask for an export while
                                    //    preparation runs and press the control.
                                    auto cancelEdit = project.snapshot();
                                    auto cancelledEdit = false;
                                    for (auto& track : cancelEdit.tracks)
                                    {
                                        if (track.id != trackId) continue;
                                        for (auto& clip : track.clips)
                                            for (auto& note_ : clip.notes)
                                            {
                                                if (cancelledEdit) continue;
                                                note_.pitchControlPoints.back().targetMidi += 1.5f;
                                                cancelledEdit = true;
                                            }
                                        break;
                                    }
                                    project.replace(cancelEdit);
                                    project.dispatchPendingMessages();
                                    const auto fileCancel = folder.getChildFile("window-cancelled-export.wav");
                                    startExport({{trackId, "queue-window", fileCancel}}, {}, {}, options);
                                    // The tick owns the control's visibility, so
                                    // wait for the tick that shows it, then press
                                    // it exactly as a user would.
                                    wait([this] { return exportWaitingForRender && cancelExportButton.isVisible(); },
                                        [=](bool buttonShown) {
                                        const auto queuedForCancel = exportWaitingForRender
                                            && audio.preparationPending();
                                        check("window_cancel_control_appears_while_queued",
                                            buttonShown && queuedForCancel);
                                        cancelExportButton.onClick();
                                        wait([this] { return !exportWaitingForRender; }, [=](bool cancelled) {
                                            check("window_cancel_abandons_the_queued_export",
                                                cancelled && queuedForCancel && !fileCancel.existsAsFile());
                                            check("window_cancel_clears_the_queue_state",
                                                pendingExport.empty() && !exportWaitingForRender
                                                && !cancelExportButton.isVisible());
                                            check("window_cancel_reports_cancelled_status",
                                                statusLabel.getText() == strings.text("status.exportCancelled"));
                                            // 6) THE WRITER PHASE. Once the owned
                                            //    writer holds the pass it is the one
                                            //    waiting for the preparation, and the
                                            //    status still says "waiting (n s)". The
                                            //    old state machine hid the control here
                                            //    and cleared the click; the new one
                                            //    keeps it live and honours it.
                                            auto writerEdit = project.snapshot();
                                            auto writerEdited = false;
                                            for (auto& track : writerEdit.tracks)
                                            {
                                                if (track.id != trackId) continue;
                                                for (auto& clip : track.clips)
                                                    for (auto& note_ : clip.notes)
                                                    {
                                                        if (writerEdited) continue;
                                                        note_.pitchControlPoints.back().targetMidi += 2.5f;
                                                        note_.midiNote += 2;
                                                        writerEdited = true;
                                                    }
                                                break;
                                            }
                                            project.replace(writerEdit);
                                            project.dispatchPendingMessages();
                                            const auto fileWriter = folder.getChildFile("window-writer-phase-export.wav");
                                            fileWriter.deleteFile();
                                            startExport({{trackId, "queue-window", fileWriter}}, {}, {}, options);
                                            // Start the writer on purpose while the
                                            // preparation it asked for is still
                                            // running: that is the defect window.
                                            beginAsyncExport();
                                            const auto writerCancelEnabled = uiExportWriterCancelEnabled();
                                            note("window_writer_cancel_switch", writerCancelEnabled);
                                            wait([this, writerCancelEnabled] {
                                                return exportWaitingForRender && exportWriting
                                                    && audio.preparationPending(); }, [=](bool writerWait) {
                                                note("window_writer_phase_seen", writerWait);
                                                check("window_writer_waits_for_preparation", writerWait);
                                                // Give the 30 Hz tick a few frames to
                                                // settle the control, then read it.
                                                const auto settleAt = juce::Time::getMillisecondCounterHiRes() + 250.0;
                                                wait([settleAt] {
                                                    return juce::Time::getMillisecondCounterHiRes() > settleAt; },
                                                    [=](bool) {
                                                    const auto visible = cancelExportButton.isVisible();
                                                    if (writerCancelEnabled)
                                                        check("window_writer_wait_keeps_the_cancel_control_live", visible);
                                                    else
                                                        check("old_path_writer_wait_hides_the_cancel_control",
                                                            !visible && (exportWriting || !exportWaitingForRender));
                                                    cancelExportButton.onClick();
                                                    if (!writerCancelEnabled)
                                                    {
                                                        // Old path, exactly: the click is
                                                        // cleared by the tick and nothing
                                                        // is cancelled. The run is then
                                                        // stopped explicitly, because the
                                                        // old state machine has no way to
                                                        // stop a waiting writer.
                                                        const auto settleClickAt = juce::Time::getMillisecondCounterHiRes() + 250.0;
                                                        wait([settleClickAt] {
                                                            return juce::Time::getMillisecondCounterHiRes() > settleClickAt; },
                                                            [=](bool) {
                                                            check("old_path_writer_click_is_cleared_without_cancelling",
                                                                !exportCancelRequested
                                                                && statusLabel.getText() != strings.text("status.exportCancelled"));
                                                            stopExportWriter();
                                                            exportWaitingForRender = false;
                                                            exportCancelRequested = false;
                                                            exportWaitStartedMs = 0.0;
                                                            exportWaitShownTenths = -1;
                                                            pendingExport.clear();
                                                            pendingExportGeneration = 0;
                                                            check("old_path_writer_has_no_cancel_path",
                                                                !exportWriting && !exportWaitingForRender
                                                                && exportWriteJob == nullptr && pendingExport.empty());
                                                            finish();
                                                        });
                                                        return;
                                                    }
                                                    wait([this] { return !exportWaitingForRender; }, [=](bool ended) {
                                                        check("window_writer_cancel_ends_the_export",
                                                            ended && !exportWriting && exportWriteJob == nullptr);
                                                        check("window_writer_cancel_wrote_no_file",
                                                            !fileWriter.existsAsFile());
                                                        check("window_writer_cancel_shows_cancelled_status",
                                                            statusLabel.getText() == strings.text("status.exportCancelled"));
                                                        check("window_writer_cancel_clears_the_queue_state",
                                                            pendingExport.empty() && !exportWaitingForRender
                                                            && !cancelExportButton.isVisible());
                                                        finish();
                                                    });
                                                });
                                            });
                                        });
                                    });
                                });
                            });
                        });
                    });
                }
                else
                {
                    // Old path: exactly the user-visible defect this task removes.
                    check("window_old_path_refused_the_edit_then_export", !fileB1.existsAsFile());
                    check("window_old_path_cleared_its_pending_export",
                        pendingExport.empty() && !exportWaitingForRender);
                    finish();
                }
            });
        });
    });
    (void)heartbeat;
}
}
