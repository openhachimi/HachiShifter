#pragma once
#if JUCE_WINDOWS
#include <windows.h>
#endif

namespace hachi
{
bool MainComponent::diagnosticNativeAutoMaterialUi(const juce::File& output)
{
#if JUCE_WINDOWS
    const auto settings = juce::SystemStats::getEnvironmentVariable("HACHI_TEST_SETTINGS_DIR", {});
    if (settings.isEmpty() || !preferences || !preferences->getFile().getFullPathName().contains(settings)) return false;
    const auto folder = output.getChildFile("auto-material-ui-" + juce::Uuid().toString());
    const auto library = folder.getChildFile("registered");
    if (library.createDirectory().failed()) return false;
    const auto wav = library.getChildFile("syllable.wav");
    juce::AudioBuffer<float> sample(1, 22050);
    for (int i = 0; i < sample.getNumSamples(); ++i)
        sample.setSample(0, i, .2f * std::sin(static_cast<float>(i * 220.0 * juce::MathConstants<double>::twoPi / 22050.0)));
    {
        auto stream = wav.createOutputStream();
        if (!stream) return false;
        juce::WavAudioFormat format;
        std::unique_ptr<juce::AudioFormatWriter> writer(format.createWriterFor(stream.get(), 22050, 1, 16, {}, 0));
        if (!writer) return false;
        stream.release();
        if (!writer->writeFromAudioSampleBuffer(sample, 0, sample.getNumSamples())) return false;
    }
    if (!library.getChildFile("oto.ini").replaceWithText("syllable.wav=la,0,80,-850,55,20\n")) return false;
    bool ok = true;
    juce::String report;
    auto test = [&](const char* key, bool result)
    {
        report << key << "=" << (result ? "PASS" : "FAIL") << "\n";
        std::cout << key << "=" << result << std::endl; ok &= result;
        return result;
    };
    const auto finish = [&] { nativeAutoMaterialWindows.clear(); return folder.getChildFile("ui.txt").replaceWithText(report) && ok; };
    {
        MaterialPronunciationCandidate own, alias;
        own.audio = library.getChildFile("ni.wav"); own.alias = "ni"; own.regionId = "own";
        alias.audio = wav; alias.alias = "ni"; alias.regionId = "alias";
        PronunciationCandidateBox picker(strings,{own,alias},[](const auto&) {},[] {});
        picker.setQuery("ni");
        test("picker_preselects_other_recordings_alias",picker.diagnosticSelectedId() == "alias");
        picker.diagnosticSelect(1);
        test("picker_still_allows_own_name",picker.diagnosticSelectedId() == "own");
    }
    stopTimer();
    TrackData track;
    track.id = "native"; track.name = "Score"; track.compose = true;
    ClipData clip; clip.id = "phrase"; clip.durationSeconds = 1.2;
    NoteData n; n.id = "first"; n.label = "la"; n.durationSeconds = .5; n.midiNote = 62;
    n.contour = {{0, 0, 0, true}, {.5, 0, 0, true}};
    clip.notes.push_back(n);
    n.id = "second"; n.startSeconds = .5; clip.notes.push_back(n);
    track.clips = {clip}; ProjectData data; data.tracks = {track};
    project.resetDocument(std::move(data));
    project.dispatchPendingMessages(); setAssetManagerVisible(true);
    juce::String error;
    if (!test("registered_fixture_library", assetManager && assetManager->registerMaterialRoot(library, error))) return finish();
    focusClip(clip.id); pianoRoll.setSelectedNoteIds({"first"}); project.dispatchPendingMessages();
    if (!test("native_edit_menu_enabled", diagnosticEditMenuItemEnabled(867).value_or(false))) return finish();
    diagnosticChooseMenuItem(867);
    auto* window = nativeAutoMaterialWindows.findVisible<NativeAutoMaterialPanel>();
    if (!test("native_edit_menu_opens_panel", window != nullptr)) return finish();
    auto* panel = static_cast<NativeAutoMaterialPanel*>(window->getContentComponent());
    juce::ComboBox* scope = nullptr; juce::TextButton* preview = nullptr; juce::TextButton* apply = nullptr;
    juce::TextButton* inspect = nullptr;
    juce::TextEditor* details = nullptr;
    for (int i = 0; i < panel->getNumChildComponents(); ++i)
    {
        auto* c = panel->getChildComponent(i);
        if (auto* combo = dynamic_cast<juce::ComboBox*>(c); combo && combo->getTitle() == strings.text("autoMaterial.scope")) scope = combo;
        if (auto* b = dynamic_cast<juce::TextButton*>(c))
        {
            if (b->getButtonText() == strings.text("autoMaterial.preview")) preview = b;
            if (b->getButtonText() == strings.text("autoMaterial.apply")) apply = b;
            if (b->getButtonText() == strings.text("autoMaterial.inspect")) inspect = b;
        }
        if (auto* editor = dynamic_cast<juce::TextEditor*>(c)) details = editor;
    }
    if (!test("selection_default_requires_preview", scope && scope->getSelectedId() == 1 && preview && preview->isEnabled() && apply && !apply->isEnabled() && details)) return finish();
    auto wait = [&](const std::function<bool()>& ready)
    {
        const auto until = juce::Time::getMillisecondCounterHiRes() + 15000.;
        while (!ready() && juce::Time::getMillisecondCounterHiRes() < until)
        {
            MSG message{};
            for (int i = 0; i < 64 && PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE); ++i)
            {
                if (message.message == WM_QUIT) { PostQuitMessage(static_cast<int>(message.wParam)); return false; }
                TranslateMessage(&message); DispatchMessageW(&message);
            }
            juce::Thread::sleep(5);
        }
        return ready();
    };
    const auto startRevision = project.revisionNumber();
    preview->onClick();
    if (!test("selection_preview_only_one_note", wait([&]{ return apply->isEnabled(); })
        && details->getText().contains(strings.text("autoMaterial.matched") + " 1 "))) { report << details->getText(); return finish(); }
    test("preview_does_not_edit_score", project.revisionNumber() == startRevision);
    if (!test("matched_region_inspection_enabled", inspect && inspect->isEnabled())) return finish();
    inspect->onClick();
    if (!test("matched_recording_opens_source_editor", !otoPreviews.empty() && otoPreviews.back())) return finish();
    auto* editor = otoPreviews.back().getComponent();
    test("matched_pronunciation_and_waveform_ready", editor->diagnosticMaterialRegionId().isNotEmpty()
        && editor->diagnosticTotalMs() > 900 && editor->diagnosticHasPlaybackHost());
    const auto analysisReady = wait([&] { return editor->diagnosticAnalysisReady(); });
    const auto sourceAnalysis = editor->diagnosticAnalysis();
    test("measured_pitch_matches_220hz_source", analysisReady && sourceAnalysis && std::any_of(
        sourceAnalysis->pitch.begin(), sourceAnalysis->pitch.end(),
        [](const auto& frame) { return frame.voiced && std::abs(frame.midi - 57.0f) < 1.0f; }));
    {
        juce::AudioDeviceManager sink;
        editor->setPlaybackHost({[&] { return &sink; }, [] { return true; }});
        editor->diagnosticPressPlay();
        juce::AudioBuffer<float> buffer;
        test("source_audition_produces_pcm", editor->diagnosticPreviewAttached() && editor->diagnosticPullPreview(buffer,48000,.1) > 0
            && buffer.getMagnitude(0,0,buffer.getNumSamples()) > .02f);
        editor->stopPlaybackPreview(); attachOtoPlayback(*editor);
    }
    std::vector<SampleRegionSetting> rows;
    if (!test("fixture_pronunciation_read", OttoMaterialMigration::readAudioAnnotations(wav, library, UtauMode::classic, rows, error))) return finish();
    materialPublicationCompleted(wav, rows);
    test("source_publication_invalidates_preview", !apply->isEnabled() && details->getText() == strings.text("autoMaterial.changedSource"));
    scope->setSelectedId(2, juce::sendNotificationSync);
    test("changing_scope_invalidates_preview", !apply->isEnabled());
    preview->onClick();
    if (!test("whole_track_matches_two_notes", wait([&]{ return apply->isEnabled(); })
        && details->getText().contains(strings.text("autoMaterial.matched") + " 2 "))) { report << details->getText(); return finish(); }
    project.setTrackName(track.id, "Renamed");
    if (!test("stale_preview_cannot_apply", wait([&]{ return !apply->isEnabled(); }))) return finish();
    scope->setSelectedId(1, juce::sendNotificationSync);
    preview->onClick();
    if (!test("selection_can_preview_again", wait([&]{ return apply->isEnabled(); }))) return finish();
    apply->onClick();
    if (!test("apply_completed", wait([&]{ return details->getText().startsWith(strings.text("autoMaterial.applied")); })))
    { report << details->getText(); return finish(); }
    juce::String first, second;
    for (const auto& t : project.snapshot().tracks) for (const auto& c : t.clips) for (const auto& note : c.notes)
    {
        if (note.id == "first") first = note.materialRegionId;
        if (note.id == "second") second = note.materialRegionId;
    }
    test("only_selected_note_bound", first.isNotEmpty() && second.isEmpty());
    return finish();
#else
    juce::ignoreUnused(output); return false;
#endif
}
}
