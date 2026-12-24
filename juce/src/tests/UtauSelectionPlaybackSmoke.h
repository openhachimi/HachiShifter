#pragma once

namespace hachi
{
inline bool MainComponent::diagnosticUtauSelectionPlayback(const juce::File& folder, const juce::File& probe)
{
    if(folder.exists()&&(!folder.isDirectory()||folder.isSymbolicLink()))return false;
    if(folder.isDirectory())for(const auto& item:folder.findChildFiles(juce::File::findFilesAndDirectories,false,"*"))
        if(item!=probe)return false;
    if(folder.createDirectory().failed())return false;
    stopTimer();
    setSize(1280, 850);
    constexpr int rate = 44100;
    const auto backingFile = folder.getChildFile("continuous-backing.wav");
    const auto writeConstant = [&](const juce::File& file, int frames)
    {
        juce::AudioBuffer<float> pcm(1, frames);
        juce::FloatVectorOperations::fill(pcm.getWritePointer(0), 0.2f, pcm.getNumSamples());
        auto stream = file.createOutputStream();
        if (!stream) return false;
        stream->setPosition(0);
        stream->truncate();
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatWriter> writer(wav.createWriterFor(stream.release(), rate, 1, 16, {}, 0));
        return writer && writer->writeFromAudioSampleBuffer(pcm, 0, pcm.getNumSamples());
    };
    if (!writeConstant(backingFile, 3 * rate)) return false;
    if (!probe.existsAsFile())
    {
        std::cout << "Missing resampler fixture. Compile juce/tests/priority_resampler_probe.cs and pass "
                     "the resulting executable after the output directory." << std::endl;
        return false;
    }
    juce::String error;
    if (!audio.ensureOutputDevice(error)) { std::cout << error << std::endl; return false; }
    audio.devices().getCurrentAudioDevice()->stop();
    audio.prepareToPlay(512, rate);

    bool ok = true;
    juce::String modeName;
    const auto check = [&](const char* name, bool pass)
    {
        std::cout << modeName << "/" << name << "=" << pass << std::endl;
        ok &= pass;
    };
    const auto start = [&](bool space)
    {
        if (space) check("space_handled", keyPressed(juce::KeyPress(juce::KeyPress::spaceKey)));
        else playButton.onClick();
        const auto deadline = juce::Time::getMillisecondCounterHiRes() + 15000.0;
        while ((audio.preparationPending()||audio.renderProgress()) && juce::Time::getMillisecondCounterHiRes() < deadline)
            juce::Thread::sleep(10);
        timerCallback();
        stopTimer();
        check("transport_started", !audio.renderProgress() && !playWhenRenderReady && audio.isPlaying());
    };
    const auto positionIs = [&](double at) { return std::abs(audio.position() - at) < 0.51 / rate; };
    const auto samplePiano = [&](double at)
    {
        audio.setPosition(at);
        juce::AudioBuffer<float> pcm(2, 512);
        audio.getNextAudioBlock({&pcm, 0, 512});
        return pcm.getMagnitude(0, 0, 512);
    };
    for (const auto mode : {UtauMode::classic, UtauMode::jie, UtauMode::mou})
    {
        modeName = mode == UtauMode::classic ? "classic" : mode == UtauMode::jie ? "jie" : "mou";
        TrackData voice;
        voice.id = modeName + "-voice";
        voice.trackType = TrackType::utau;
        voice.pitchAlgorithm = PitchAlgorithm::utau;
        voice.utauMode = mode;
        voice.outputEngine = UtauOutputEngine::resampler;
        voice.pan = -1;
        ClipData clip;
        clip.id = modeName + "-phrase";
        clip.startSeconds = 0.25;
        clip.durationSeconds = clip.sourceDurationSeconds = 2.5;
        for (const double offset : {0.25, 0.625, 1.0, 1.75})
        {
            NoteData note;
            note.id = modeName + juce::String(static_cast<int>(clip.notes.size()));
            note.startSeconds = offset;
            note.durationSeconds = 0.25;
            note.label = "";
            note.midiNote = 60;
            clip.notes.push_back(note);
        }
        voice.clips = {clip};
        ClipData bed;
        bed.id = modeName + "-backing-clip";
        bed.sourceFile = backingFile;
        bed.durationSeconds = bed.sourceDurationSeconds = 3.0;
        TrackData backing;
        backing.id = modeName + "-backing";
        backing.accompaniment = true;
        backing.compose = false;
        backing.pan = 1;
        backing.clips = {bed};
        ProjectData data;
        data.tracks = {voice, backing};
        audio.stop();
        project.resetDocument(data);
        project.dispatchPendingMessages();
        stopTimer();
        focusClip(clip.id);
        pianoRoll.setSelectedNoteIds({clip.notes[2].id, clip.notes[0].id});
        updateUtauRenderSelection();
        audio.setPosition(2.5);
        start(true);
        check("selection_starts_at_first_note_after_backward_selection", positionIs(0.5));
        check("first_selected_note_sounds", samplePiano(0.56) > 0.003f);
        check("unselected_inner_note_silent", samplePiano(0.94) < 1e-6f);
        check("last_selected_note_sounds", samplePiano(1.31) > 0.003f);

        // 37 samples of audible backing lie before the exclusive end. Offsetting the
        // region also catches clears or writes outside the device's requested slice.
        const auto lastWave = pianoRoll.diagnosticWaveformSpan(clip.notes[2].id);
        const auto endTime = lastWave ? std::max(1.5, lastWave->first + lastWave->second) : 1.5;
        const auto endSample = static_cast<int>(std::ceil(endTime * rate - 1e-7));
        audio.setPosition((endSample - 37 + 0.1) / rate);
        juce::AudioBuffer<float> pcm(2, 160);
        for (int ch = 0; ch < 2; ++ch)
            juce::FloatVectorOperations::fill(pcm.getWritePointer(ch), -0.8f, pcm.getNumSamples());
        audio.getNextAudioBlock({&pcm, 11, 128});
        const auto* right = pcm.getReadPointer(1);
        check("audible_through_last_sample", std::all_of(right + 11, right + 48, [](float v) { return v > 0.01f; }));
        check("silence_after_end", pcm.getMagnitude(48, 91) == 0);
        check("surrounding_buffer_untouched", right[10] == -0.8f && right[139] == -0.8f);
        check("paused_exactly_at_end", !audio.isPlaying() && positionIs(double(endSample) / rate));
        audio.getNextAudioBlock({&pcm, 11, 128});
        check("stays_paused", positionIs(double(endSample) / rate) && pcm.getMagnitude(11, 128) == 0);

        start(false);
        check("button_replays_selection", positionIs(0.5) && samplePiano(0.56) > 0.003f);
        playButton.onClick();
        check("manual_pause", !audio.isPlaying());
        pianoRoll.setSelectedNoteIds({});
        updateUtauRenderSelection();
        const auto cursor = endTime - 0.002;
        audio.setPosition(cursor);
        start(true);
        check("empty_selection_uses_cursor", std::abs(audio.position() - cursor) <= 1.0 / rate);
        audio.getNextAudioBlock({&pcm, 0, 128});
        check("empty_selection_plays_past_former_end", audio.isPlaying() && audio.position() > endTime
            && pcm.getMagnitude(1, 100, 28) > 0.01f);
        audio.stop();
    }

    modeName = "oto";
    const auto bank = folder.getNonexistentChildFile("timing-bank", {}, false);
    bank.createDirectory();
    const auto gatedProbe = bank.getChildFile("priority_resampler_probe.exe");
    if (!probe.copyFileTo(gatedProbe) || !writeConstant(bank.getChildFile("a.wav"), rate * 39 / 100)
        || !bank.getChildFile("oto.ini").replaceWithText("a.wav=a,0,150,-390,120,40\r\n")) return false;
    audio.setUtauResamplerFile(gatedProbe);
    auto timed = project.snapshot();
    auto& voice = timed.tracks.front();
    voice.utauMode = UtauMode::classic;
    voice.voicebankDirectory = bank;
    auto& phrase = voice.clips.front();
    auto note = phrase.notes[2];
    note.label = "a";
    note.utauFlags = "g0WAIT";
    phrase.notes = {note};
    project.resetDocument(timed);
    project.dispatchPendingMessages();
    stopTimer();
    focusClip(phrase.id);
    pianoRoll.setSelectedNoteIds({note.id});
    updateUtauRenderSelection();
    audio.setPosition(2.5);
    playButton.onClick();
    const auto launched = gatedProbe.getSiblingFile(gatedProbe.getFileName() + ".order");
    const auto release = gatedProbe.getSiblingFile(gatedProbe.getFileName() + ".release");
    const auto launchDeadline = juce::Time::getMillisecondCounterHiRes() + 7000;
    while (!launched.existsAsFile() && juce::Time::getMillisecondCounterHiRes() < launchDeadline)
        juce::Thread::sleep(10);
    check("rendering_explicit_selection", launched.loadFileAsString().contains("WAIT")
        && playWhenRenderReady && !audio.isPlaying());
    juce::AudioBuffer<float> block(2, 512);
    const auto beforeRelease = audio.position();
    audio.getNextAudioBlock({&block, 0, 512});
    check("wait_keeps_cursor_and_backing_silent", audio.position() == beforeRelease
        && block.getMagnitude(0, 512) == 0);
    keyPressed(juce::KeyPress(juce::KeyPress::spaceKey));
    timerCallback();
    check("pending_play_can_be_cancelled", !playWhenRenderReady && !audio.isPlaying());
    playButton.onClick();
    check("pending_selection_can_be_restarted", playWhenRenderReady && !audio.isPlaying());
    release.replaceWithText("ready");
    const auto renderDeadline = juce::Time::getMillisecondCounterHiRes() + 15000;
    while ((audio.preparationPending()||audio.renderProgress()) && juce::Time::getMillisecondCounterHiRes() < renderDeadline)
        juce::Thread::sleep(10);
    timerCallback();
    stopTimer();
    check("ready_starts_selection", audio.isPlaying() && !playWhenRenderReady);
    const auto wave = pianoRoll.diagnosticWaveformSpan(note.id);
    check("real_oto_preutterance_and_tail", wave && std::abs(wave->first - 1.13) < 0.001
        && wave->first + wave->second > 1.509);
    if (wave)
    {
        const bool startsAtAttack = std::abs(audio.position() - wave->first) <= 1.000001 / rate;
        if (!startsAtAttack)
            std::cout << "oto/observed_cursor=" << audio.position() << " expected_onset=" << wave->first
                      << " delta_samples=" << (audio.position() - wave->first) * rate << std::endl;
        check("starts_at_real_preutterance", startsAtAttack);
        check("consonant_audible_before_score", samplePiano(1.18) > 0.003f);
        const auto tail = wave->first + wave->second;
        check("tail_audible_after_score", samplePiano(1.502) > 0.003f);
        audio.setPosition(tail - 0.001);
        audio.getNextAudioBlock({&block, 0, 512});
        check("pauses_at_actual_tail", !audio.isPlaying() && std::abs(audio.position() - tail) <= 1.0 / rate
            && block.getMagnitude(1, 0, 40) > 0.01f && block.getMagnitude(48, 464) == 0);
    }
    // The export should contain the backing well after the last selected note.
    const auto exported = folder.getChildFile("after-selection.wav");
    check("backing_exported", audio.exportWav(exported, error, timed.tracks.back().id, 0.0, 2.75));
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(exported));
    check("export_continues_after_audition", reader && reader->read(&block, 0, 512,
        static_cast<juce::int64>(reader->sampleRate * 2.5), true, true) && block.getMagnitude(0, 512) > 0.01f);

    // A native track in the same document keeps its established cursor behaviour.
    TrackData native;
    native.id = "native-selection";
    native.compose = false;
    native.pitchAlgorithm = PitchAlgorithm::mld5;
    auto nativeClip = phrase;
    nativeClip.id = "native-phrase";
    nativeClip.notes.front().id = "native-note";
    native.clips = {nativeClip};
    timed.tracks.push_back(native);
    project.resetDocument(timed);
    project.dispatchPendingMessages();
    stopTimer();
    focusClip(nativeClip.id);
    pianoRoll.setSelectedNoteIds({nativeClip.notes.front().id});
    updateUtauRenderSelection();
    audio.setPosition(2.125);
    start(false);
    check("native_selection_keeps_cursor_after_range", audio.isPlaying() && positionIs(2.125));
    audio.stop();
    return ok;
}
}
