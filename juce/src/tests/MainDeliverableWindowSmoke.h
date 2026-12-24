#pragma once
#include "../MainComponent.h"
#include "../OtoWaveformEditorComponent.h"
#include <iostream>
#if JUCE_WINDOWS
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#ifdef near
#undef near
#endif
#ifdef far
#undef far
#endif
#ifdef small
#undef small
#endif
#endif
namespace hachi
{
// The DELIVERED project in the real Main inside a real native window:
// reference + tuning lanes, foreground pitch line, favourites menu, the actual
// wrench button opening the registration note view on real registered
// material, and save -> cold reopen. Screenshots are evidence to inspect; they
// are not graded automatically. Input is JUCE event dispatch, not an OS cursor.
bool MainComponent::diagnosticDeliverableWindow(const juce::File& file, const juce::File& output)
{
    if (output.createDirectory().failed()) return false;
    bool ok = true; juce::String log, error;
    const auto check = [&](const char* name, bool pass)
    { ok &= pass; log += juce::String(name) + "=" + (pass ? "PASS" : "FAIL") + " | " + error + "\n"; std::cout << name << "=" << pass << std::endl; error.clear(); };
    const auto finish = [&]
    {
        log += "manual_mouse_and_listening_acceptance=NOT_PERFORMED; screenshots_are_inspected_evidence\n";
        output.getChildFile("verification.txt").replaceWithText(log);
        return ok;
    };
#if !JUCE_WINDOWS
    check("actual_Windows_window_required", false); return finish();
#else
    const auto isolated = juce::SystemStats::getEnvironmentVariable("HACHI_TEST_SETTINGS_DIR", {});
    check("isolated_preferences_and_message_thread", preferences && isolated.isNotEmpty()
        && preferences->getFile().getFullPathName().contains(isolated)
        && juce::MessageManager::getInstance()->isThisTheMessageThread());
    if (!ok) return finish();
    audio.stop(); audio.devices().closeAudioDevice(); stopTimer(); pianoRoll.setReadsVoicebankInBackground(false);
    const auto inputSHA = juce::SHA256(file).toHexString();
    const auto loadStart = juce::Time::getMillisecondCounterHiRes();
    check("delivered_project_loaded", project.load(file, error));
    if (!ok) return finish();
    log += "load_ms=" + juce::String(juce::Time::getMillisecondCounterHiRes() - loadStart, 1) + "\n";
    auto data = project.snapshot();
    int references = 0;
    for (const auto& t : data.tracks) references += t.scoreReferenceOnly ? 1 : 0;
    const auto explicitTrack=juce::SystemStats::getEnvironmentVariable("HACHI_DELIVERABLE_SMOKE_TRACK_ID",{});
    const auto explicitNote=juce::SystemStats::getEnvironmentVariable("HACHI_DELIVERABLE_SMOKE_NOTE_ID",{});
    const bool custom=explicitTrack.isNotEmpty();
    // Two lane shapes are valid and this suite must not care which one it got:
    // a 242-era project pairs every tuning lane with a read-only score picture
    // lane, while a project imported after the Melodyne-model change has one
    // editable lane per part and keeps the score per note. A mixture, or a
    // picture lane that is not paired, is the defect.
    check("lane_topology_is_consistent", references==0
        ? data.tracks.size()>=1
        : (data.tracks.size()==2*std::size_t(references)));
    const TrackData* tuning = nullptr; const TrackData* reference = nullptr;
    for (const auto& t : data.tracks)
        if(!t.scoreReferenceOnly&&(custom?t.id==explicitTrack:t.name=="Main1"))tuning=&t;
    if (!tuning) // any other delivered part: the first editable lane that has notes
        for (const auto& t : data.tracks)
            if(!t.scoreReferenceOnly&&t.compose&&!t.accompaniment&&!t.clips.empty()){tuning=&t;break;}
    if (tuning) reference = project.scoreReferenceFor(data, tuning->id);
    // Either the tuning lane is paired with a grey picture lane, or it is the one
    // editable lane and carries its own imported score.
    check("tuning_lane_is_editable_work_target",
        tuning && tuning->compose && !tuning->scoreReferenceOnly
        && (!reference || (reference->scoreReferenceOnly && !reference->compose)));
    check("fixture_selection_complete", custom==explicitNote.isNotEmpty());
    if (!ok) return finish();
    // The 199.31 s note is a tt11 regression anchor (a formerly uncovered
    // shi->ki seam). A project that has nothing there uses the note nearest the
    // middle of the part instead, so this real-window check is not tt11-only.
    struct FocusCandidate { juce::String id; double start=0; float midi=60; };
    std::vector<FocusCandidate> candidates; double partEnd = 0;
    for (const auto& clip : tuning->clips)
    {
        const auto collect = [&](const NoteData& n, double origin)
        {
            if (n.pronunciationKind != PronunciationKind::normal) return;
            const auto start = origin + n.startSeconds;
            partEnd = std::max(partEnd, start + n.durationSeconds);
            candidates.push_back({n.id, start, n.midiNote});
        };
        for (const auto& n : clip.notes) collect(n, clip.startSeconds);
        for (const auto& part : clip.parts) for (const auto& n : part.notes) collect(n, clip.startSeconds + part.startSeconds);
    }
    const auto nearestTo = [&](double target)
    {
        FocusCandidate best; auto bestDistance = std::numeric_limits<double>::max();
        for (const auto& candidate : candidates)
            if (const auto distance = std::abs(candidate.start - target); distance < bestDistance)
            { bestDistance = distance; best = candidate; }
        return best;
    };
    const auto anchor = nearestTo(199.31);
    const auto chosen = custom ? nearestTo(0.0) : anchor;
    juce::String focusNote; double focusStart = 0; float focusMidi = 60;
    if (custom)
        for (const auto& candidate : candidates)
            if (candidate.id == explicitNote) { focusNote = candidate.id; focusStart = candidate.start; focusMidi = candidate.midi; }
    if (focusNote.isEmpty() && !custom && !candidates.empty())
    {
        // Use the anchor when the project really has it; otherwise the middle.
        const auto pick = std::abs(anchor.start - 199.31) < 0.5 ? anchor : nearestTo(partEnd * .5);
        focusNote = pick.id; focusStart = pick.start; focusMidi = pick.midi;
    }
    juce::ignoreUnused(chosen);
    check("focus_note_found", focusNote.isNotEmpty());
    if (!ok) return finish();
    juce::String referenceNoteInView;
    if (reference) for (const auto& clip : reference->clips) for (const auto& n : clip.notes)
        if (std::abs(clip.startSeconds + n.startSeconds - focusStart) < 1.0 && referenceNoteInView.isEmpty()) referenceNoteInView = n.id;
    selectedTrackId = tuning->id;
    pianoRoll.setFocusedTrack(selectedTrackId); pianoRoll.setFocusedClip({});
    setAssetManagerVisible(false);
    zoomSlider.setValue(900, juce::sendNotificationSync); vZoomSlider.setValue(1.6, juce::sendNotificationSync);
    struct Window : juce::DocumentWindow
    {
        Window() : DocumentWindow("Deliverable validation (isolated)", Palette::panel, DocumentWindow::allButtons)
        { setUsingNativeTitleBar(true); setResizable(true, false); }
        void closeButtonPressed() override { setVisible(false); }
    };
    Window host; host.setContentNonOwned(this, false); host.centreWithSize(1400, 860); host.setVisible(true); host.toFront(true); resized();
    const auto pump = [&]
    {
        MSG message {};
        for (int i = 0; i < 128 && PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE); ++i)
        { if (message.message == WM_QUIT) { PostQuitMessage(int(message.wParam)); return false; } TranslateMessage(&message); DispatchMessageW(&message); }
        project.dispatchPendingMessages(); pianoRoll.diagnosticRefresh(); return host.isVisible();
    };
    const auto settle = [&](int milliseconds)
    { const auto until = juce::Time::getMillisecondCounterHiRes() + milliseconds; while (juce::Time::getMillisecondCounterHiRes() < until) { if (!pump()) break; juce::Thread::sleep(5); } };
    settle(1500);
    pianoViewport.setViewPosition(std::max(0, pianoRoll.pixelForSeconds(focusStart - 1.2)),
        std::max(0, int(pianoRoll.diagnosticYForMidi(focusMidi) - pianoViewport.getViewHeight() * .5f)));
    diagnosticPressTool(PianoRollComponent::Tool::note);
    settle(600);
    // Capture any owned top-level window by its own HWND (never the desktop).
    const auto capture = [&](juce::Component& window, const juce::String& name)
    {
        pump(); auto* peer = window.getPeer(); if (!peer) return false;
        window.repaint(); peer->performAnyPendingRepaintsNow();
        const auto native = static_cast<HWND>(peer->getNativeHandle());
        RECT rect {}; if (!native || !GetWindowRect(native, &rect)) return false;
        const int width = rect.right - rect.left, height = rect.bottom - rect.top; if (width <= 0 || height <= 0) return false;
        HDC screen = GetDC(nullptr), memory = CreateCompatibleDC(screen);
        BITMAPINFO info {}; info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER); info.bmiHeader.biWidth = width; info.bmiHeader.biHeight = -height;
        info.bmiHeader.biPlanes = 1; info.bmiHeader.biBitCount = 32; info.bmiHeader.biCompression = BI_RGB; void* pixels = nullptr;
        HBITMAP bitmap = CreateDIBSection(screen, &info, DIB_RGB_COLORS, &pixels, nullptr, 0); HGDIOBJ previous = nullptr; bool captured = false; juce::Image image;
        if (bitmap && pixels)
        {
            previous = SelectObject(memory, bitmap);
            captured = PrintWindow(native, memory, 2 /* PW_RENDERFULLCONTENT */) != 0;
            if (captured)
            {
                image = juce::Image(juce::Image::ARGB, width, height, true, juce::SoftwareImageType {});
                juce::Image::BitmapData dest(image, juce::Image::BitmapData::writeOnly);
                const auto* bytes = static_cast<const unsigned char*>(pixels);
                for (int y = 0; y < height; ++y) for (int x = 0; x < width; ++x)
                { const auto at = std::size_t(y * width + x) * 4; dest.setPixelColour(x, y, juce::Colour(bytes[at + 2], bytes[at + 1], bytes[at])); }
            }
        }
        if (previous) SelectObject(memory, previous); if (bitmap) DeleteObject(bitmap); DeleteDC(memory); ReleaseDC(nullptr, screen);
        if (!captured) return false;
        auto stream = output.getChildFile(name + ".png").createOutputStream();
        return stream && juce::PNGImageFormat().writeImageToStream(image, *stream);
    };
    const auto native = host.getPeer() ? static_cast<HWND>(host.getPeer()->getNativeHandle()) : nullptr;
    check("real_native_window_visible", native && IsWindowVisible(native));
    // A grey picture lane, when the project has one, must be known to the roll
    // and must not be a hit target; with no picture lane there is simply nothing
    // to look up, which is the new model's normal state.
    check("reference_picture_lane_is_orientation_only", reference
        ? (referenceNoteInView.isNotEmpty() && pianoRoll.referenceNote(referenceNoteInView).found)
        : referenceNoteInView.isEmpty());
    check("main_window_reference_and_tuning_captured", capture(host, "01-main1-reference-and-tuning-199s"));
    // Select the focus note so the pitch line is drawn selected (foreground ink).
    pianoRoll.setSelectedNoteIds({focusNote}); selectedNoteId = focusNote; settle(300);
    check("selected_note_pitch_line_captured", capture(host, "02-main1-selected-note-pitch-line"));
    const auto menu = pianoRoll.diagnosticEnabledNoteMenuIds(focusNote);
    // Shown line vs actual render request, over the body (20-80%) of real notes.
    // This is the "what you see is what you hear" check for the 242 limiter.
    const auto compareLine = [&](const juce::String& noteId, const char* tag, double fromFraction = .2, double toFraction = .8)
    {
        const auto request = AudioEngine::diagnosticPreparedNativeTargetMidi(project.snapshot(), noteId);
        double origin = 0, duration = 0; bool found = false;
        for (const auto& t : project.snapshot().tracks) for (const auto& clip : t.clips)
        {
            for (const auto& n : clip.notes) if (n.id == noteId) { origin = clip.startSeconds + n.startSeconds; duration = n.durationSeconds; found = true; }
            for (const auto& part : clip.parts) for (const auto& n : part.notes)
                if (n.id == noteId) { origin = clip.startSeconds + part.startSeconds + n.startSeconds; duration = n.durationSeconds; found = true; }
        }
        std::vector<double> diffs;
        for (const auto& [t, midi] : request)
        {
            if (!(midi > 0) || t < origin + duration * fromFraction || t > origin + duration * toFraction) continue;
            if (const auto shown = pianoRoll.diagnosticPitchLineAt(noteId, t)) diffs.push_back(std::abs(double(*shown) - double(midi)) * 100.);
        }
        std::sort(diffs.begin(), diffs.end());
        const auto at = [&](double q) { return diffs.empty() ? 1.0e9 : diffs[std::min(diffs.size() - 1, std::size_t(diffs.size() * q))]; };
        log += juce::String(tag) + "_line_vs_render_cents: frames=" + juce::String(int(diffs.size()))
            + " median=" + juce::String(at(.5), 2) + " p95=" + juce::String(at(.95), 2) + " max=" + juce::String(diffs.empty() ? 0.0 : diffs.back(), 2) + "\n";
        return found && diffs.size() > 10 && at(.5) < 10. && at(.95) < 50.;
    };
    check("main1_focus_line_matches_render_request", compareLine(focusNote, "main1_focus"));
    // The formerly-overshooting Chorus1 `ha`, found by lane/label/time rather
    // than an id from one particular build: a regenerated project keeps the
    // music but renumbers its notes. This extra oracle only applies to a project
    // that actually has that lane.
    bool hasChorus1 = false;
    for (const auto& t : data.tracks) if (!t.scoreReferenceOnly && t.name == "Chorus1") hasChorus1 = true;
    if (!custom && hasChorus1)
    {
        juce::String chorusHa;
        double best = 1.0e9;
        for (const auto& t : data.tracks)
        {
            if (t.scoreReferenceOnly || t.name != "Chorus1") continue;
            for (const auto& clip : t.clips)
            {
                const auto visit = [&](const NoteData& n, double origin)
                {
                    if (n.pronunciationKind != PronunciationKind::normal) return;
                    const auto start = origin + n.startSeconds;
                    const auto distance = std::abs(start - 139.31);
                    if (distance < best) { best = distance; chorusHa = n.id; }
                };
                for (const auto& n : clip.notes) visit(n, clip.startSeconds);
                for (const auto& part : clip.parts) for (const auto& n : part.notes) visit(n, clip.startSeconds + part.startSeconds);
            }
        }
        log += "chorus1_ha_note=" + chorusHa + " distance_s=" + juce::String(best, 3) + "\n";
        check("chorus1_ha_limited_line_matches_render_request", chorusHa.isNotEmpty() && best < 2.0
            && compareLine(chorusHa, "chorus1_ha"));
    }
    // Diagnostic only (not gated): whole span of the focus note and of the
    // transition note that follows it, so edge glides and VC spans are visible.
    (void) compareLine(focusNote, "main1_focus_fullspan", 0., 1.);
    for (const auto& clip : tuning->clips)
    {
        const auto visit = [&](const NoteData& n, double origin)
        {
            const auto start = origin + n.startSeconds;
            if (n.pronunciationKind == PronunciationKind::transition && start > focusStart && start < focusStart + .3)
            {
                log += "transition_after_focus=" + n.id + " label=" + n.label + " start=" + juce::String(start, 4) + "\n";
                (void) compareLine(n.id, "main1_transition_fullspan", 0., 1.);
            }
        };
        for (const auto& n : clip.notes) visit(n, clip.startSeconds);
        for (const auto& part : clip.parts) for (const auto& n : part.notes) visit(n, clip.startSeconds + part.startSeconds);
    }
    // A real anchor drag in the middle of a delivered Main1 note's dense
    // curve: the curve between the neighbouring handles moves (no 1-sample
    // spike), the user's edit is rendered as drawn (not trimmed by the drift
    // budget), the drawn line equals the render request, one undo restores.
    {
        pianoRoll.setTool(PianoRollComponent::Tool::points); settle(150);
        // Nearest Main1 normal note (to the focus) that offers an interior handle.
        struct Candidate { juce::String id; double origin = 0, duration = 0; float midi = 60; };
        std::vector<Candidate> candidates;
        for (const auto& clip : tuning->clips)
        {
            for (const auto& n : clip.notes) if (n.pronunciationKind == PronunciationKind::normal && !n.nativeUnpitched)
                candidates.push_back({n.id, clip.startSeconds + n.startSeconds, n.durationSeconds, n.midiNote});
            for (const auto& part : clip.parts) for (const auto& n : part.notes)
                if (n.pronunciationKind == PronunciationKind::normal && !n.nativeUnpitched)
                    candidates.push_back({n.id, clip.startSeconds + part.startSeconds + n.startSeconds, n.durationSeconds, n.midiNote});
        }
        std::sort(candidates.begin(), candidates.end(), [&](const auto& a, const auto& b)
        { return std::abs(a.origin - focusStart) < std::abs(b.origin - focusStart); });
        const auto savedView = pianoViewport.getViewPosition();
        juce::String editNote; double origin = 0, duration = 0;
        std::optional<PitchCurveEditPoint> grip; double next = -1; int offeredCount = 0;
        for (const auto& c : candidates)
        {
            if (c.duration < .25) continue;
            pianoViewport.setViewPosition(std::max(0, pianoRoll.pixelForSeconds(c.origin - .2)),
                std::max(0, int(pianoRoll.diagnosticYForMidi(c.midi) - pianoViewport.getViewHeight() * .5f)));
            settle(120);
            const auto offered = pianoRoll.diagnosticOfferedPitchAnchors(c.id);
            grip.reset(); next = -1;
            for (const auto& a : offered)
            {
                if (!grip && a.timeSeconds > c.duration * .2 && a.timeSeconds < c.duration * .8) { grip = a; continue; }
                if (grip && next < 0) next = a.timeSeconds;
            }
            if (grip && next > 0) { editNote = c.id; origin = c.origin; duration = c.duration; offeredCount = int(offered.size()); break; }
            grip.reset();
        }
        log += "anchor_edit_note=" + editNote + " start=" + juce::String(origin, 3) + " duration=" + juce::String(duration, 3)
            + " offered_handles=" + juce::String(offeredCount) + "\n";
        check("delivered_anchor_interior_handle_offered", grip.has_value());
        if (grip)
        {
            const auto at = origin + grip->timeSeconds;
            const auto quarter = origin + grip->timeSeconds + (next - grip->timeSeconds) * .25;
            const auto beforeAt = pianoRoll.diagnosticPitchLineAt(editNote, at), beforeQuarter = pianoRoll.diagnosticPitchLineAt(editNote, quarter);
            const auto beforeState = project.contentFingerprint(); const auto revision = project.revisionNumber();
            const juce::Point<float> down(float(pianoRoll.diagnosticEdgeX(at)), pianoRoll.diagnosticYForMidi(grip->targetMidi));
            const auto target = down.withY(pianoRoll.diagnosticYForMidi(grip->targetMidi + 1.f));
            const auto now = juce::Time::getCurrentTime();
            const auto mouse = [&](juce::Point<float> p, int mods)
            { return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), p, juce::ModifierKeys(mods), 0, 0, 0, 0, 0,
                &pianoRoll, &pianoRoll, juce::Time::getCurrentTime(), down, now, 1, p != down); };
            pianoRoll.mouseDown(mouse(down, juce::ModifierKeys::leftButtonModifier));
            check("delivered_anchor_grabbed", pianoRoll.diagnosticDraggingAnchor());
            for (int i = 1; i <= 6; ++i)
                pianoRoll.mouseDrag(mouse({down.x, down.y + (target.y - down.y) * float(i) / 6.f}, juce::ModifierKeys::leftButtonModifier));
            const auto previewAt = pianoRoll.diagnosticPitchLineAt(editNote, at);
            check("delivered_anchor_drag_screenshot", capture(host, "02b-main1-anchor-curve-edit-dragging"));
            pianoRoll.mouseUp(mouse(target, 0)); settle(400);
            const auto afterAt = pianoRoll.diagnosticPitchLineAt(editNote, at), afterQuarter = pianoRoll.diagnosticPitchLineAt(editNote, quarter);
            const auto centre = beforeAt && afterAt ? *afterAt - *beforeAt : 0.f;
            const auto near = beforeQuarter && afterQuarter ? *afterQuarter - *beforeQuarter : 0.f;
            log += "delivered_anchor_edit: centre_semitones=" + juce::String(centre, 3) + " quarter_semitones=" + juce::String(near, 3)
                + " preview_minus_commit=" + juce::String(previewAt && afterAt ? *previewAt - *afterAt : 99.f, 4) + "\n";
            check("delivered_anchor_one_commit", project.revisionNumber() == revision + 1);
            // Pre-edit line is limited, but the point-tool handle is the raw
            // anchor and the authored result bypasses that automatic budget.
            // Check the intended destination, not its distance from the old line.
            const auto destination = grip->targetMidi + 1.f;
            log += "delivered_anchor_destination: handle=" + juce::String(grip->targetMidi, 4)
                + " before=" + juce::String(beforeAt.value_or(-1.f), 4)
                + " expected=" + juce::String(destination, 4)
                + " actual=" + juce::String(afterAt.value_or(-1.f), 4) + "\n";
            check("delivered_anchor_edit_as_drawn", afterAt && std::abs(*afterAt - destination) < .01f);
            check("delivered_anchor_moves_curve_not_spike", near > .5f * centre);
            // Within 1 cent: the release re-reads the curve through the stored
            // contour path; the exact delta is logged above.
            check("delivered_anchor_preview_equals_commit_within_1_cent", previewAt && afterAt && std::abs(*previewAt - *afterAt) < .01f);
            check("delivered_anchor_line_equals_render", compareLine(editNote, "main1_edited_anchor", .2, .8));
            check("delivered_anchor_screenshot", capture(host, "02c-main1-anchor-curve-edit-committed"));
            check("delivered_anchor_single_undo", project.undo() && project.contentFingerprint() == beforeState);
            settle(300);
        }
        pianoViewport.setViewPosition(savedView);
        pianoRoll.setTool(PianoRollComponent::Tool::note); settle(150);
    }
    // Melodyne 5 pitch sub-tools on a delivered note, through the real roll:
    // F2 cycles Pitch -> Modulation -> Drift; a Drift double-click toggles the
    // recording's drift and actually changes the render request; undo restores.
    {
        const auto noteValue = [&](auto read)
        {
            float value = -1.f;
            for (const auto& t : project.snapshot().tracks) for (const auto& clip : t.clips)
            {
                for (const auto& n : clip.notes) if (n.id == focusNote) value = read(n);
                for (const auto& part : clip.parts) for (const auto& n : part.notes) if (n.id == focusNote) value = read(n);
            }
            return value;
        };
        pianoRoll.setTool(PianoRollComponent::Tool::note);
        const juce::KeyPress f2(juce::KeyPress::F2Key);
        const bool toPitch = pianoRoll.keyPressed(f2) && pianoRoll.currentTool() == PianoRollComponent::Tool::pitchCentre;
        const bool toModulation = pianoRoll.keyPressed(f2) && pianoRoll.currentTool() == PianoRollComponent::Tool::modulation;
        const bool toDrift = pianoRoll.keyPressed(f2) && pianoRoll.currentTool() == PianoRollComponent::Tool::drift;
        check("delivered_F2_cycles_pitch_modulation_drift", toPitch && toModulation && toDrift);
        const auto beforeState = project.contentFingerprint();
        const auto beforeRevision = project.revisionNumber();
        const auto beforeDrift = noteValue([](const NoteData& n) { return n.drift; });
        const auto beforeTarget = AudioEngine::diagnosticPreparedNativeTargetMidi(project.snapshot(), focusNote);
        pianoRoll.diagnosticRefresh();
        const juce::Point<float> at(float(pianoRoll.pixelForSeconds(focusStart + .02)), pianoRoll.diagnosticYForMidi(focusMidi));
        const auto now = juce::Time::getCurrentTime();
        pianoRoll.mouseDoubleClick(juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), at,
            juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier), 0, 0, 0, 0, 0, &pianoRoll, &pianoRoll, now, at, now, 2, false));
        settle(400);
        const auto afterDrift = noteValue([](const NoteData& n) { return n.drift; });
        const auto afterTarget = AudioEngine::diagnosticPreparedNativeTargetMidi(project.snapshot(), focusNote);
        double moved = 0;
        for (std::size_t i = 0; i < std::min(beforeTarget.size(), afterTarget.size()); ++i)
            if (beforeTarget[i].second > 0 && afterTarget[i].second > 0)
                moved = std::max(moved, std::abs(double(afterTarget[i].second - beforeTarget[i].second)) * 100.);
        log += "drift_double_click: before=" + juce::String(beforeDrift, 3) + " after=" + juce::String(afterDrift, 3)
            + " max_render_change_cents=" + juce::String(moved, 2) + " revisions=" + juce::String(int(project.revisionNumber() - beforeRevision)) + "\n";
        check("delivered_drift_double_click_one_commit", project.revisionNumber() == beforeRevision + 1
            && std::abs(afterDrift - (std::abs(beforeDrift - 1.f) < 1.e-5f ? 0.f : 1.f)) < 1.e-5f);
        check("delivered_drift_toggle_reaches_render_request", moved > 1.0);
        check("delivered_drift_screenshot", capture(host, "04-drift-tool-after-double-click"));
        check("delivered_drift_single_undo", project.undo() && project.contentFingerprint() == beforeState);
        pianoRoll.setTool(PianoRollComponent::Tool::note);
        settle(200);
    }
    // Tuning favourite on the delivered project: capture the real focus note
    // through Main (real library file), reload it from the store, place it on
    // the empty Track1 lane, and check the placed copy renders the SAME tuning.
    {
        juce::String why;
        const auto beforeState = project.contentFingerprint();
        const bool captured = captureTuningFragmentNamed({focusNote}, "deliverable ki", why);
        check("delivered_favourite_captured", captured);
        std::vector<TuningFragment> stored;
        const bool loaded = TuningFragmentStore(tuningFragmentLibraryFile()).load(stored, why) && !stored.empty();
        check("delivered_favourite_in_library_without_missing_recordings", loaded
            && TuningFragmentStore::missingSources(stored.back()).isEmpty());
        const auto menuAfter = pianoRoll.diagnosticEnabledNoteMenuIds(focusNote);
        check("delivered_favourite_apply_item_in_menu",
            std::find(menuAfter.begin(), menuAfter.end(), PianoRollComponent::applyTuningFragmentMenuItemBase) != menuAfter.end());
        juce::String emptyLane;
        for (const auto& t : project.snapshot().tracks)
            if (!t.scoreReferenceOnly && !t.accompaniment && trackShowsAllNativeRegions(t)
                && (custom || t.name == "Track1") && t.clips.empty()) { emptyLane = t.id; break; }
        // A favourite can only land on an empty lane. tt11 has one; other
        // delivered projects may not, and manufacturing one here would change
        // what the cold-reopen comparison later in this suite measures. Report
        // the skip instead of turning it into a false pass.
        if (emptyLane.isEmpty()) log += "favourite_placement_skipped=no_empty_lane\n";
        juce::String placedClip;
        if (loaded && emptyLane.isNotEmpty())
        {
            juce::MemoryBlock bytes; ProjectModel reader;
            if (TuningFragmentStore::payloadBytes(stored.back(), bytes) && reader.loadSerializedState(bytes, juce::File{}, why))
                placedClip = project.applyTuningFragment(reader.snapshot(), emptyLane, focusStart, why);
        }
        juce::String placedNote;
        for (const auto& t : project.snapshot().tracks) for (const auto& clip : t.clips) if (clip.id == placedClip)
        {
            for (const auto& n : clip.notes) if (n.label == "ki" || placedNote.isEmpty()) placedNote = n.id;
            for (const auto& part : clip.parts) for (const auto& n : part.notes) if (placedNote.isEmpty()) placedNote = n.id;
        }
        check("delivered_favourite_applied_to_empty_lane", emptyLane.isEmpty() || placedNote.isNotEmpty());
        // The placed copy must render the same tuning over the note body. Edges
        // are excluded: the copy is placed alone, without the original's VC
        // neighbours, so its shared glide into/out of them is legitimately absent.
        const auto span = [&](const juce::String& id) -> std::pair<double, double>
        {
            for (const auto& t : project.snapshot().tracks) for (const auto& clip : t.clips)
            {
                for (const auto& n : clip.notes) if (n.id == id) return {clip.startSeconds + n.startSeconds, n.durationSeconds};
                for (const auto& part : clip.parts) for (const auto& n : part.notes)
                    if (n.id == id) return {clip.startSeconds + part.startSeconds + n.startSeconds, n.durationSeconds};
            }
            return {0., 0.};
        };
        const auto [originalStart, originalLength] = span(focusNote);
        const auto [copyStart, copyLength] = span(placedNote);
        const auto original = AudioEngine::diagnosticPreparedNativeTargetMidi(project.snapshot(), focusNote);
        const auto copy = AudioEngine::diagnosticPreparedNativeTargetMidi(project.snapshot(), placedNote);
        std::vector<double> diffs;
        for (const auto& [t, midi] : original)
        {
            const auto local = t - originalStart;
            if (!(midi > 0) || local < originalLength * .2 || local > originalLength * .8) continue;
            const auto nearest = std::min_element(copy.begin(), copy.end(), [&](const auto& a, const auto& b)
                { return std::abs(a.first - copyStart - local) < std::abs(b.first - copyStart - local); });
            if (nearest == copy.end() || std::abs(nearest->first - copyStart - local) > .003 || !(nearest->second > 0)) continue;
            diffs.push_back(std::abs(double(nearest->second - midi)) * 100.);
        }
        std::sort(diffs.begin(), diffs.end());
        const auto median = diffs.empty() ? 1.e9 : diffs[diffs.size() / 2];
        log += "favourite_copy_vs_original_cents (body): frames=" + juce::String(int(diffs.size())) + " median=" + juce::String(median, 2)
            + " max=" + juce::String(diffs.empty() ? 0.0 : diffs.back(), 2) + " length=" + juce::String(originalLength, 3)
            + "/" + juce::String(copyLength, 3) + " start=" + juce::String(originalStart, 3) + "/" + juce::String(copyStart, 3) + " why=" + why + "\n";
        check("delivered_favourite_keeps_length",
            emptyLane.isEmpty() || std::abs(copyLength - originalLength) < 1.e-6);
        check("delivered_favourite_reproduces_body_tuning",
            emptyLane.isEmpty() || (diffs.size() > 5 && median < 5.0));
        check("delivered_favourite_screenshot", capture(host, "05-favourite-placed-on-track1"));
        check("delivered_favourite_single_undo",
            emptyLane.isEmpty() || (project.undo() && project.contentFingerprint() == beforeState));
    }
    check("favourite_capture_item_enabled_on_delivered_note",
        std::find(menu.begin(), menu.end(), PianoRollComponent::captureTuningFragmentMenuItem) != menu.end());
    // The ACTUAL wrench button: registration editing opens IN the piano roll
    // (Melodyne Note Assignment style), not in a separate window. Real mouse
    // and key events go through the roll; the UTAU-style view opens on request
    // and shows the same registered data.
    {
        pianoRoll.setSelectedNoteIds({focusNote}); selectedNoteId = focusNote;
        juce::String region;
        for (const auto& t : project.snapshot().tracks) for (const auto& clip : t.clips)
            for (const auto& n : clip.notes) if (n.id == focusNote) region = n.materialRegionId;
        const auto projectBefore = project.contentFingerprint();
        wrenchButton.onClick(); settle(600);
        check("wrench_opens_registration_in_piano_roll", pianoRoll.registrationViewActive()
            && noteOtoWindows.findVisible<OtoWaveformEditorComponent>() == nullptr && wrenchButton.getToggleState());
        const auto until = juce::Time::getMillisecondCounterHiRes() + 20000;
        while (!pianoRoll.diagnosticRegistrationMeasured() && juce::Time::getMillisecondCounterHiRes() < until) { pump(); juce::Thread::sleep(10); }
        check("registration_reads_registered_pitch", pianoRoll.diagnosticRegistrationMeasured());
        const auto blobs = pianoRoll.diagnosticRegistrationBlobCount();
        log += "registration_blobs=" + juce::String(blobs) + " region=" + region + "\n";
        check("registration_has_blobs", blobs > 0);
        const auto session = pianoRoll.registrationSession();
        const auto blob = pianoRoll.diagnosticRegistrationBlob(region);
        check("registration_focus_pronunciation_shown", session && blob.has_value());
        settle(400);
        check("registration_in_piano_roll_captured", capture(host, "03-wrench-registration-in-piano-roll"));
        if (session && blob)
        {
            const auto rowsBefore = session->rows();
            const auto rowOf = [&](const std::vector<SampleRegionSetting>& rows) -> const SampleRegionSetting*
            { for (const auto& r : rows) if (r.materialRegionId == region) return &r; return nullptr; };
            const auto pps = float(pianoRoll.pixelForSeconds(10.0) - pianoRoll.pixelForSeconds(0.0)) / 10.f;
            const auto p = pianoRoll.diagnosticRegistrationPMarkerX(region);
            const auto startX = p ? *p : blob->getRight();
            const juce::Point<float> from(startX, blob->getCentreY()), to(startX + pps * .010f, blob->getCentreY());
            const auto now = juce::Time::getCurrentTime();
            const auto mouse = [&](juce::Point<float> at, int mods, int clicks, bool dragged)
            { return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), at, juce::ModifierKeys(mods), 0, 0, 0, 0, 0,
                &pianoRoll, &pianoRoll, juce::Time::getCurrentTime(), from, now, clicks, dragged); };
            pianoRoll.mouseDown(mouse(from, juce::ModifierKeys::leftButtonModifier, 1, false));
            pianoRoll.mouseDrag(mouse(to, juce::ModifierKeys::leftButtonModifier, 1, true));
            pianoRoll.mouseUp(mouse(to, 0, 1, true));
            settle(200);
            const auto* before = rowOf(rowsBefore); const auto* after = rowOf(session->rows());
            const auto moved = before && after ? (p ? after->alignmentSeconds - before->alignmentSeconds : after->regionEndSeconds - before->regionEndSeconds) : 0.0;
            log += juce::String("registration_drag: ") + (p ? "P" : "end") + " moved_ms=" + juce::String(moved * 1000.0, 2) + "\n";
            check("registration_drag_edits_shared_draft", std::abs(moved - .010) < .003 && session->dirty());
            check("registration_never_edits_project", project.contentFingerprint() == projectBefore);
            check("registration_drag_screenshot", capture(host, "04b-registration-after-P-drag"));
            pianoRoll.keyPressed(juce::KeyPress('Z', juce::ModifierKeys::ctrlModifier, 0));
            const auto* undone = rowOf(session->rows());
            check("registration_ctrl_z_restores", undone && before && std::abs(undone->alignmentSeconds - before->alignmentSeconds) < 1.e-9
                && std::abs(undone->regionEndSeconds - before->regionEndSeconds) < 1.e-9 && !session->dirty());
            // UTAU-style view on request: same recording, same registered rows.
            pianoRoll.onRegistrationOpenClassic(); settle(1200);
            auto* quickWindow = noteOtoWindows.findVisible<NativeMaterialWaveformEditor>();
            auto* editor = quickWindow ? dynamic_cast<NativeMaterialWaveformEditor*>(quickWindow->getContentComponent()) : nullptr;
            check("classic_view_on_request_same_recording", editor && editor->materialSourceAudio() == session->sourceAudio());
            if (editor)
            {
                editor->diagnosticSetNoteView(true);
                const auto wait = juce::Time::getMillisecondCounterHiRes() + 20000;
                while (!editor->diagnosticNoteViewMeasured() && juce::Time::getMillisecondCounterHiRes() < wait) { pump(); juce::Thread::sleep(10); }
                log += "classic_blobs=" + juce::String(editor->diagnosticNoteViewBlobCount()) + "\n";
                check("classic_view_shares_rows", editor->diagnosticNoteViewBlobCount() == blobs);
                check("classic_view_captured", capture(*quickWindow, "03b-classic-utau-view-same-material"));
                quickWindow->setVisible(false); noteOtoWindows.removeClosed();
            }
        }
        pianoRoll.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)); settle(200);
        check("registration_esc_returns_to_notes", !pianoRoll.registrationViewActive() && noteEditButton.getToggleState()
            && project.contentFingerprint() == projectBefore);
    }    // Exercise publication on a separate recording so the delivered library
    // and the input project's acoustic bindings stay intact.
    {
        const auto fixture = output.getNonexistentChildFile("registration-fixture", {}, false);
        const auto source = fixture.getChildFile("bare.wav");
        const auto manifest = fixture.getChildFile("otto.ini");
        const bool madeDirectory = fixture.createDirectory().wasOk();
        juce::WavAudioFormat format;
        auto stream = madeDirectory ? source.createOutputStream() : nullptr;
        std::unique_ptr<juce::AudioFormatWriter> writer(stream ? format.createWriterFor(stream.release(), 48000, 1, 16, {}, 0) : nullptr);
        juce::AudioBuffer<float> silence(1, 48000); silence.clear();
        const bool ready = writer && writer->writeFromAudioSampleBuffer(silence, 0, silence.getNumSamples());
        writer.reset();
        check("registration_bare_recording_fixture", ready);
        if (ready)
        {
            enterRegistrationView(source, manifest, {}, {});
            const auto before = pianoRoll.registrationSession();
            check("registration_opens_empty_recording", before && before->rows().empty());
            if (before)
            {
                const juce::Point<float> from(float(pianoRoll.pixelForSeconds(.2)), pianoRoll.diagnosticYForMidi(60));
                const auto to = from.withX(float(pianoRoll.pixelForSeconds(.6)));
                const auto down = juce::Time::getCurrentTime();
                const auto mouse = [&](juce::Point<float> at, int mods)
                {
                    return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), at,
                        juce::ModifierKeys(mods), 0, 0, 0, 0, 0, &pianoRoll, &pianoRoll,
                        juce::Time::getCurrentTime(), from, down, 1, at != from);
                };
                settle(100);
                pianoRoll.mouseDown(mouse(from, juce::ModifierKeys::leftButtonModifier));
                pianoRoll.mouseDrag(mouse(to, juce::ModifierKeys::leftButtonModifier));
                pianoRoll.mouseUp(mouse(to, 0));
                auto* dialog = dynamic_cast<juce::AlertWindow*>(juce::Component::getCurrentlyModalComponent());
                const bool namedRange = dialog && dialog->getComponentID() == "registration.createRange" && dialog->getTextEditor("alias");
                check("registration_range_drag_opens_alias_dialog", namedRange);
                if (namedRange)
                {
                    dialog->getTextEditor("alias")->setText("ka");
                    dialog->exitModalState(1);
                    settle(250);
                }
                check("registration_creates_unsaved_pronunciation", before->rows().size() == 1
                    && before->rows().front().name == "ka" && before->dirty() && !manifest.existsAsFile());
                juce::String issue;
                check("registration_publishes_new_pronunciation", before->dirty() && saveRegistration(issue) && manifest.existsAsFile());
                settle(250);
                openRegistrationInClassicView(); settle(200);
                auto* window = noteOtoWindows.findVisible<OtoWaveformEditorComponent>();
                auto* classic = window ? dynamic_cast<OtoWaveformEditorComponent*>(window->getContentComponent()) : nullptr;
                const auto rows = classic ? classic->diagnosticMaterialRows() : std::vector<SampleRegionSetting>{};
                check("classic_reads_piano_roll_publication", rows.size() == 1 && rows.front().name == "ka");
                if (classic)
                {
                    const bool added = classic->diagnosticCreateMaterialAlias(.7, .9, "sa", issue);
                    if (added) classic->diagnosticSave();
                    settle(300);
                    const auto after = pianoRoll.registrationSession();
                    check("piano_roll_reads_classic_publication", added && after && after->rows().size() == 2
                        && std::any_of(after->rows().begin(), after->rows().end(), [](const auto& row) { return row.name == "sa"; }));
                }
                if (window) window->setVisible(false);
                noteOtoWindows.removeClosed();
                finishRegistrationExit();
            }
        }
    }
    // Save -> cold reopen through the real codec; the input file is untouched.
    const auto saved = output.getChildFile("saved-reopen.hjpx");
    saved.deleteFile();
    const auto before = ProjectModel::canonicalStateFingerprint(project.snapshot());
    check("save_as_new_file", project.save(saved, error));
    ProjectModel cold;
    check("cold_reopen", cold.load(saved, error));
    check("cold_reopen_identical_state", ProjectModel::canonicalStateFingerprint(cold.snapshot()) == before);
    int coldReferences = 0; bool coldPaired = false;
    const auto coldData = cold.snapshot();
    for (const auto& t : coldData.tracks) coldReferences += t.scoreReferenceOnly ? 1 : 0;
    const auto* reopenedReference=cold.scoreReferenceFor(coldData,tuning->id);
    coldPaired = reference ? (reopenedReference && reopenedReference->id==reference->id
            && reopenedReference->scoreReferenceOnly && !reopenedReference->compose)
                           : (reopenedReference==nullptr);
    check("cold_reopen_keeps_reference_pairing", coldReferences == references && coldPaired);
    check("input_project_bytes_unchanged", juce::SHA256(file).toHexString() == inputSHA);
    saved.deleteFile(); // 250 MB copy is evidence only for this run
    host.setVisible(false); host.clearContentComponent();
    return finish();
#endif
}
}
