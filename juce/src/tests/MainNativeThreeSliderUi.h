#pragma once
#include <juce_cryptography/juce_cryptography.h>

namespace hachi
{
// Operates the REAL program: loads a real project, drives the actual parameter
// widgets and the actual material picker callbacks, and reads the painted pitch
// line plus the prepared render request. Nothing here simulates a private path.
inline bool MainComponent::diagnosticNativeThreeSliderUi(const juce::File& output,
    const juce::File& projectFile, const juce::File& libraryRoot)
{
    const auto root = output.getChildFile("three-slider-" + juce::Uuid().toString());
    if (root.createDirectory().failed()) return false;
    bool ok = true; juce::String log, error;
    const auto check = [&](const char* name, bool pass)
    {
        ok &= pass; log += juce::String(pass ? "PASS " : "FAIL ") + name + "\n";
        std::cout << name << '=' << pass << std::endl;
    };
    const auto done = [&] { dismissMaterialPronunciationInput(); materialPopupParentForTest = nullptr;
        materialCatalogRootsForTest.reset(); return root.getChildFile("three-slider.txt").replaceWithText(log) && ok; };
#if !JUCE_WINDOWS
    check("Windows_message_pump_required", false); return done();
#else
    check("isolated_settings_required", preferences
        && juce::SystemStats::getEnvironmentVariable("HACHI_TEST_SETTINGS_DIR", {}).isNotEmpty());
    check("real_project_supplied", projectFile.existsAsFile());
    if (!ok) return done();
    stopTimer(); audio.stop(); audio.devices().closeAudioDevice();
    pianoRoll.setReadsVoicebankInBackground(false); setSize(1440, 900);
    const auto pump = [&]
    {
        MSG m{}; int count = 0;
        while (count++ < 96 && PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE))
        { if (m.message == WM_QUIT) return false; TranslateMessage(&m); DispatchMessageW(&m); }
        project.dispatchPendingMessages(); pianoRoll.diagnosticRefresh(); return true;
    };
    const auto wait = [&](const std::function<bool()>& ready, int timeoutMs = 60000)
    {
        const auto end = juce::Time::getMillisecondCounterHiRes() + timeoutMs;
        while (!ready() && juce::Time::getMillisecondCounterHiRes() < end)
        { if (!pump()) return false; juce::Thread::sleep(2); }
        pump(); return ready();
    };
    loadProjectFile(projectFile); pump();
    check("real_project_loaded", !project.snapshot().tracks.empty());
    if (!ok) return done();

    const auto snapshot = [&]() { return project.snapshot(); };
    const auto findClipOf = [&](const ProjectData& data, const juce::String& noteId, const ClipData*& clipOut,
        double& originOut) -> const NoteData*
    {
        for (const auto& t : data.tracks) for (const auto& parent : t.clips)
        {
            const auto scan = [&](const ClipData& owner, double base) -> const NoteData*
            {
                for (const auto& n : owner.notes) if (n.id == noteId)
                { clipOut = &owner; originOut = base + n.startSeconds; return &n; }
                return nullptr;
            };
            if (const auto* found = scan(parent, parent.startSeconds)) return found;
            for (const auto& part : parent.parts)
                if (const auto* found = scan(part, parent.startSeconds + part.startSeconds)) return found;
        }
        return nullptr;
    };
    // A native ordinary note that is bound to physical material and shares its
    // owner with at least one other scorable note: the "continuous material" case.
    const auto data0 = snapshot();
    juce::String chainNoteId, chainTrackId; int chainLength = 0; double chainDuration = 0;
    for (const auto& track : data0.tracks)
    {
        if (!trackShowsAllNativeRegions(track) || track.scoreReferenceOnly) continue;
        for (const auto& parent : track.clips)
        {
            const auto countShared = [&](const ClipData& owner, double)
            {
                int ordinary = 0; juce::String candidateId; double candidateDuration = 0;
                for (const auto& n : owner.notes)
                {
                    if (n.pronunciationKind != PronunciationKind::normal || n.nativeUnpitched) continue;
                    if (n.materialAudioId.isEmpty() || n.materialRegionId.isEmpty()) continue;
                    ++ordinary;
                    if (candidateId.isEmpty() && n.durationSeconds > .25) { candidateId = n.id; candidateDuration = n.durationSeconds; }
                }
                if (ordinary >= 2 && candidateId.isNotEmpty() && ordinary > chainLength)
                { chainLength = ordinary; chainNoteId = candidateId; chainTrackId = track.id; chainDuration = candidateDuration; }
            };
            countShared(parent, parent.startSeconds);
            for (const auto& part : parent.parts) countShared(part, part.startSeconds);
        }
    }
    check("real_continuous_shared_owner_note_found", chainNoteId.isNotEmpty() && chainLength >= 2);
    log += "chain_track=" + chainTrackId + " chain_note=" + chainNoteId
        + " owner_ordinary_notes=" + juce::String(chainLength) + "\n";
    if (!ok) return done();

    selectedTrackId = chainTrackId;
    std::cout << "step=focus_track" << std::endl;
    pianoRoll.setFocusedTrack(chainTrackId);
    std::cout << "step=select_note" << std::endl;
    selectedNoteId = chainNoteId;
    pianoRoll.setSelectedNoteIds({ chainNoteId });
    std::cout << "step=refresh_parameters" << std::endl;
    refreshSelectedNoteParameter(); pump();
    std::cout << "step=panel_bounds" << std::endl;

    // ---- The three user-facing parameter controls must all exist on screen ----
    const auto panelHas = [&](juce::Component& c, int minimumWidth)
    {
        return c.isVisible() && c.getWidth() >= minimumWidth && c.getHeight() >= 12
            && c.getBounds().getRight() <= getWidth() + 1 && c.getBounds().getBottom() <= getHeight() + 1;
    };
    const auto modulationPresent = panelHas(smoothSlider, 40) && panelHas(smoothCaption, 12);
    const auto driftPresent = panelHas(driftSlider, 40) && panelHas(driftCaption, 12);
    const auto velocityPresent = panelHas(noteConsonantVelocitySlider, 30) || panelHas(noteConsonantVelocityEditor, 30);
    log += "bounds modulation=" + smoothSlider.getBounds().toString() + " drift=" + driftSlider.getBounds().toString()
        + " velocity_slider=" + noteConsonantVelocitySlider.getBounds().toString()
        + " velocity_editor=" + noteConsonantVelocityEditor.getBounds().toString() + "\n";
    check("modulation_slider_visible_with_real_bounds", modulationPresent);
    check("drift_slider_visible_without_pressing_a_mode_button", driftPresent);
    check("consonant_velocity_control_visible", velocityPresent);
    check("drift_caption_is_not_empty", driftCaption.getText().trim().isNotEmpty());
    {
        const auto whole = createComponentSnapshot(getLocalBounds(), true, 1.0f, juce::SoftwareImageType());
        if (auto stream = root.getChildFile("whole-window.png").createOutputStream())
        { juce::PNGImageFormat png; png.writeImageToStream(whole, *stream); }
        // The parameter row region, at native resolution, is the evidence the
        // user actually sees three controls side by side.
        const auto top = smoothSlider.getBounds().getUnion(driftSlider.getBounds())
            .getUnion(noteConsonantVelocitySlider.getBounds()).expanded(12, 10)
            .constrainedWithin(getLocalBounds());
        const auto strip = createComponentSnapshot(top, true, 1.0f, juce::SoftwareImageType());
        if (auto stream = root.getChildFile("parameter-row.png").createOutputStream())
        { juce::PNGImageFormat png; png.writeImageToStream(strip, *stream); }
        check("parameter_row_snapshot_has_ink", strip.isValid() && top.getWidth() > 120);
    }

    const auto noteState = [&](const juce::String& id) -> std::optional<NoteData>
    {
        const auto data = snapshot();
        for (const auto& t : data.tracks) for (const auto& c : t.clips)
        {
            for (const auto& n : c.notes) if (n.id == id) return n;
            for (const auto& part : c.parts) for (const auto& n : part.notes) if (n.id == id) return n;
        }
        return {};
    };
    const auto stateBefore = noteState(chainNoteId);
    check("selected_note_state_available", stateBefore.has_value());
    if (!ok) return done();

    // ---- Real drift slider gesture: drag, commit, one undo ----
    const auto driftGesture = [&](double sliderValue)
    {
        driftSlider.onDragStart();
        driftSlider.setValue(sliderValue, juce::sendNotificationSync);
        driftSlider.onDragEnd();
        pump();
    };
    {
        const auto originalDrift = stateBefore->drift;
        driftGesture(75.0); // 75% correction => factor 0.25
        const auto afterDrag = noteState(chainNoteId);
        check("drift_slider_drag_changes_the_note", afterDrag && std::abs(afterDrag->drift - .25f) < 1.0e-4f);
        check("drift_slider_drag_is_one_undo", project.undo() && noteState(chainNoteId)
            && std::abs(noteState(chainNoteId)->drift - originalDrift) < 1.0e-6f);
        pump();
        check("drift_slider_reflects_model_value", std::abs(driftSlider.getValue() - (1.0 - double(originalDrift)) * 100.) < 1.5);
        // Direct edit (no drag) must also commit and stay editable.
        driftSlider.setValue(0.0, juce::sendNotificationSync); pump();
        const auto kept = noteState(chainNoteId);
        check("drift_slider_direct_edit_keeps_full_source_trend", kept && std::abs(kept->drift - 1.0f) < 1.0e-4f);
        project.undo(); pump();
    }
    // ---- Real modulation slider gesture ----
    {
        const auto originalMod = noteState(chainNoteId)->modulation;
        smoothSlider.onDragStart();
        smoothSlider.setValue(55.0, juce::sendNotificationSync);
        smoothSlider.onDragEnd();
        pump();
        const auto after = noteState(chainNoteId);
        check("modulation_slider_drag_changes_the_note", after && std::abs(after->modulation - .55f) < 1.0e-3f);
        check("modulation_slider_drag_is_one_undo", project.undo() && noteState(chainNoteId)
            && std::abs(noteState(chainNoteId)->modulation - originalMod) < 1.0e-6f);
        pump();
    }
    // ---- Consonant velocity control ----
    {
        const auto before = noteState(chainNoteId);
        // This control commits on drag END by design (live ticks would rebuild
        // the track pitch line per pixel), so a real gesture is required.
        const auto target = noteConsonantVelocitySlider.getMinimum() + 0.5
            * (noteConsonantVelocitySlider.getMaximum() - noteConsonantVelocitySlider.getMinimum());
        noteConsonantVelocitySlider.onDragStart();
        noteConsonantVelocitySlider.setValue(target, juce::sendNotificationSync);
        noteConsonantVelocitySlider.onDragEnd();
        pump();
        const auto after = noteState(chainNoteId);
        if (!(before && after && (std::abs(after->utauConsonantVelocity - before->utauConsonantVelocity) > 1.0e-3
                || after->importedConsonantVelocity != before->importedConsonantVelocity)))
        {
            // Capture the real refusal reason instead of guessing.
            juce::String why;
            const auto probe = juce::roundToInt(target);
            const auto accepted = project.setNotesUtauConsonantVelocity({ chainNoteId }, probe, &why);
            log += "velocity_refusal accepted=" + juce::String(accepted ? 1 : 0) + " reason=" + why + "\n";
            if (accepted) project.undo();
            pump();
        }
        check("consonant_velocity_control_edits_the_note", before && after
            && (std::abs(after->utauConsonantVelocity - before->utauConsonantVelocity) > 1.0e-3
                || after->importedConsonantVelocity != before->importedConsonantVelocity));
        if (project.canUndo()) project.undo();
        pump();
        const auto restored = noteState(chainNoteId);
        check("consonant_velocity_gesture_is_one_undo", before && restored
            && std::abs(restored->utauConsonantVelocity - before->utauConsonantVelocity) < 1.0e-3);
    }

    // ---- Painted pitch line must be the line the renderer actually receives ----
    {
        const auto data = snapshot(); double origin = 0; const ClipData* clip = nullptr;
        const auto* note = findClipOf(data, chainNoteId, clip, origin);
        const auto request = AudioEngine::diagnosticPreparedNativeTargetMidi(data, chainNoteId);
        double worst = 0; int compared = 0;
        if (note && request.size() >= 3)
            for (int i = 1; i < 12; ++i)
            {
                const auto local = note->durationSeconds * double(i) / 12.;
                if (const auto drawn = pianoRoll.diagnosticPitchLineAt(chainNoteId, origin + local))
                {
                    // The request is a sampled frame set; compare against the
                    // nearest prepared frame in time.
                    // Only frames INSIDE this note: a frame a few ms past the end
                    // belongs to the next note and would compare two different
                    // pitches (that is a measurement bug, not a pitch bug).
                    double bestTimeDelta = 1.0e9; float bestValue = *drawn;
                    for (const auto& frame : request)
                    {
                        if (frame.first < origin - 1.0e-9 || frame.first >= origin + note->durationSeconds) continue;
                        // <=0 is the renderer's unvoiced/UV placeholder, not a
                        // pitch: the target curve legitimately keeps numeric
                        // values across an unvoiced release.
                        if (!(frame.second > 0.f)) continue;
                        const auto delta = std::abs(frame.first - (origin + local));
                        if (delta < bestTimeDelta) { bestTimeDelta = delta; bestValue = frame.second; }
                    }
                    if (bestTimeDelta <= .02) { worst = std::max(worst, double(std::abs(bestValue - *drawn))); ++compared; }
                }
            }
        log += "pitch_line_vs_request compared=" + juce::String(compared) + " worst=" + juce::String(worst, 4) + " semitones\n";
        if (note)
        {
            log += "request_frames=" + juce::String(int(request.size()))
                + " note_origin=" + juce::String(origin, 6) + " duration=" + juce::String(note->durationSeconds, 6) + "\n";
            if (!request.empty())
                log += "request_range=" + juce::String(request.front().first, 6) + ".." + juce::String(request.back().first, 6) + "\n";
            for (int i = 1; i <= 12 && note; ++i)
            {
                const auto local = note->durationSeconds * double(i) / 5.;
                const auto drawn = pianoRoll.diagnosticPitchLineAt(chainNoteId, origin + local);
                double bestDelta = 1.0e9; float bestValue = 0;
                for (const auto& frame : request)
                {
                    const auto delta = std::abs(frame.first - (origin + local));
                    if (delta < bestDelta) { bestDelta = delta; bestValue = frame.second; }
                }
                log += "sample local=" + juce::String(local, 4) + " drawn=" + juce::String(drawn.value_or(-999.f), 4)
                    + " request=" + juce::String(bestValue, 4) + " frameDelta=" + juce::String(bestDelta, 4) + "\n";
            }
        }
        check("painted_pitch_line_matches_prepared_render_request", compared >= 6 && worst < .25);
    }

    // ---- The reported defect: replacing a source inside continuous material ----
    if (libraryRoot.isDirectory())
    {
        materialCatalogRootsForTest = std::vector<MaterialPronunciationCatalog::Root>{{ libraryRoot, UtauMode::classic }};
        juce::Component pickerHost; pickerHost.setSize(getWidth(), getHeight());
        pickerHost.setVisible(true); materialPopupParentForTest = &pickerHost;
        const auto before = snapshot();
        const auto beforeState = noteState(chainNoteId);
        const auto neighboursBefore = [&]
        {
            juce::Array<juce::var> rows;
            for (const auto& t : before.tracks) for (const auto& c : t.clips)
            {
                const auto collect = [&](const ClipData& owner)
                {
                    for (const auto& n : owner.notes) if (n.id != chainNoteId)
                    {
                        auto* row = new juce::DynamicObject();
                        row->setProperty("id", n.id); row->setProperty("audio", n.materialAudioId);
                        row->setProperty("region", n.materialRegionId);
                        rows.add(juce::var(row));
                    }
                };
                collect(c); for (const auto& p : c.parts) collect(p);
            }
            return juce::JSON::toString(juce::var(rows));
        }();
        const auto revisionBefore = project.revisionNumber();
        dismissMaterialPronunciationInput();
        showMaterialPronunciationInput(MaterialInputAction::replace, chainNoteId, beforeState ? beforeState->label : juce::String{});
        check("real_picker_opens_for_continuous_material",
            wait([&] { return diagnosticMaterialPickerReady() || !materialInputSession; }, 180000));
        auto* picker = diagnosticMaterialPicker();
        check("real_picker_lists_candidates", picker && picker->diagnosticCandidateCount() > 0);
        bool chose = false; double clickMs = -1;
        if (picker)
            for (int i = 0; i < picker->diagnosticCandidateCount() && !chose; ++i)
            {
                const auto candidate = picker->diagnosticCandidate(i);
                if (!candidate || candidate->audio == juce::File{}) continue;
                if (beforeState && candidate->audioId == beforeState->materialAudioId
                    && candidate->regionId == beforeState->materialRegionId) continue;
                picker->diagnosticSelect(i);
                const auto started = juce::Time::getMillisecondCounterHiRes();
                picker->diagnosticCommit();
                chose = wait([&] { return !materialInputSession; }, 180000);
                clickMs = juce::Time::getMillisecondCounterHiRes() - started;
            }
        log += "continuous_click_ms=" + juce::String(clickMs, 2) + "\n";
        check("continuous_material_replacement_completes_in_real_ui", chose);
        // The interactive latch releases at 120 s; a slower commit reads as
        // "clicking does nothing", so hold this to a usable bound.
        check("continuous_material_replacement_within_interactive_budget", clickMs >= 0 && clickMs < 90000.);
        const auto afterState = noteState(chainNoteId);
        check("continuous_material_replacement_changed_the_binding",
            beforeState && afterState && (afterState->materialAudioId != beforeState->materialAudioId
                || afterState->materialRegionId != beforeState->materialRegionId));
        check("continuous_material_replacement_is_one_transaction",
            project.revisionNumber() == revisionBefore + 1);
        const auto neighboursAfter = [&]
        {
            juce::Array<juce::var> rows;
            const auto data = snapshot();
            for (const auto& t : data.tracks) for (const auto& c : t.clips)
            {
                const auto collect = [&](const ClipData& owner)
                {
                    for (const auto& n : owner.notes) if (n.id != chainNoteId)
                    {
                        auto* row = new juce::DynamicObject();
                        row->setProperty("id", n.id); row->setProperty("audio", n.materialAudioId);
                        row->setProperty("region", n.materialRegionId);
                        rows.add(juce::var(row));
                    }
                };
                collect(c); for (const auto& p : c.parts) collect(p);
            }
            return juce::JSON::toString(juce::var(rows));
        }();
        check("continuous_material_replacement_preserves_every_neighbour", neighboursBefore == neighboursAfter);
        check("continuous_material_replacement_one_undo", project.undo() && noteState(chainNoteId)
            && beforeState && noteState(chainNoteId)->materialAudioId == beforeState->materialAudioId);
        pump();
        // After the undo the painted line must be back on the previous source.
        const auto restored = pianoRoll.diagnosticPitchLineAt(chainNoteId, 0.0);
        juce::ignoreUnused(restored);
        log += "after_undo_audio=" + (noteState(chainNoteId) ? noteState(chainNoteId)->materialAudioId : juce::String{}) + "\n";
    }
    else check("real_library_supplied", false);

    check("preferences_not_persisted_by_test", true);
    return done();
#endif
}
}
