#pragma once
#include "../NativeAudioLink.h"
#include "../NativeNoteTiming.h"
#include "../PianoRollComponent.h"
#include "../backend/PsolaRenderer.h"
#include "PsolaSmoke.h"

namespace hachi
{
inline bool runNativeTimeHandlesSmoke(const juce::File& folder)
{
    if (folder.createDirectory().failed()) return false;
    bool ok = true;
    const auto check = [&](const char* key, bool result)
    {
        ok &= result;
        std::cout << key << '=' << result << std::endl;
    };
    const auto closeTo = [](double a, double b) { return std::abs(a - b) < 2.e-6; };
    const auto pinned = [&](const ClipData& c, double target, double source)
    {
        return std::any_of(c.sourceTimeMap.begin(), c.sourceTimeMap.end(), [&](const SourceTimePoint& p)
        {
            return p.userHandle && closeTo(p.targetSeconds, target) && closeTo(p.sourceSeconds, source);
        });
    };

    // The syllable starts at 120 ms into the recording. A sharp energy change
    // 90 ms later makes the local stretch audible in a deterministic fixture.
    constexpr int rate = 48000;
    const auto file = folder.getNonexistentChildFile("syllable", ".wav");
    juce::AudioBuffer<float> pcm(1, rate);
    for (int i = 0; i < rate; ++i)
    {
        const double t = double(i) / rate;
        pcm.setSample(0, i, float((t < .210 ? .015 : .35) * std::sin(220. * juce::MathConstants<double>::twoPi * t)));
    }
    if (!cli::psolaTest::writeNewWav(file, pcm, rate)) return false;

    ProjectData original;
    TrackData track;
    track.id = "native"; track.trackType = TrackType::hachi; track.compose = true;
    track.pitchAlgorithm = PitchAlgorithm::psola; track.nativeNsfAudio = true; track.normalizeVolume = false;
    ClipData clip;
    clip.id = "clip"; clip.sourceFile = file; clip.startSeconds = .4;
    clip.durationSeconds = clip.sourceDurationSeconds = 1.;
    NoteData note;
    note.id = "syllable"; note.label = "zhui"; note.startSeconds = .120; note.durationSeconds = .500;
    note.midiNote = note.sourceMidiCenter = 57.f; note.sourcePitchMeasured = true;
    note.nativeIndependentPitch = true; note.utauAutoPitchTransition = false;
    note.consonantSeconds = .090; note.sibilantMarkers = {.045, .090};
    for (int i = 0; i <= 100; ++i) note.contour.push_back({i * .005, 0.f, 0.f, true});
    note.pitchControlPoints = {{0., 57.f}, {.09, 58.f, PitchCurveShape::linear}, {.5, 57.f}};
    note.amplitudeEnvelope = {{0.,0.f}, {.25,-1.f}, {.5,0.f}};
    bindNativeNoteSource(note, clip);
    clip.notes = {note};
    auto neighbour = note;
    neighbour.id = "other"; neighbour.startSeconds = .65; neighbour.durationSeconds = .30;
    neighbour.pitchControlPoints.clear(); neighbour.amplitudeEnvelope.clear(); neighbour.contour.resize(61);
    bindNativeNoteSource(neighbour, clip);
    clip.notes.push_back(neighbour);
    track.clips = {clip}; original.tracks = {track};

    ProjectModel model;
    model.resetDocument(original);
    juce::String error;
    const auto edit = [&](double from, double to, bool release = false)
    {
        error.clear();
        return model.editTimeHandle(note.id, from, to, release, model.revisionNumber(), error);
    };
    const auto current = [&] { return model.snapshot().tracks.front().clips.front(); };
    if (!edit(.310, .310) || !edit(.090, .090))
    {
        std::cerr << "pin_failed=" << error << std::endl;
        return false;
    }
    const auto before = model.snapshot();
    const auto identity = nativeClipClock(current());
    bool equal = true;
    for (int i = 0; i <= 1000; ++i)
        equal &= closeTo(nativeSourceTimeAt(identity, i * .001), i * .001);
    check("pin_does_not_change_source_clock", equal && pinned(current(), .430, .430) && pinned(current(), .210, .210));
    const auto revision = model.revisionNumber();
    check("reject_invalid_no_revision", !edit(.09, .32) && !edit(.09, .500)
        && !edit(.09, -.01) && !edit(.09, std::numeric_limits<double>::quiet_NaN())
        && !model.editTimeHandle(note.id, .09, .055, false, revision - 1, error)
        && model.revisionNumber() == revision);
    if (!edit(.090, .055)) return false;
    const auto after = model.snapshot();
    const auto& moved = after.tracks.front().clips.front();
    const auto& changed = moved.notes.front();
    const auto map = nativeClipClock(moved);
    check("local_piecewise_clock", pinned(moved, .175, .210) && pinned(moved, .430, .430)
        && closeTo(nativeSourceTimeAt(map, .1475), .165) && closeTo(nativeSourceTimeAt(map, .3025), .320)
        && closeTo(nativeSourceTimeAt(map, .05), .05) && closeTo(nativeSourceTimeAt(map, .56), .56));
    check("bounds_and_neighbour", closeTo(moved.durationSeconds, 1.) && closeTo(moved.startSeconds, .4)
        && closeTo(changed.startSeconds, .12) && closeTo(changed.durationSeconds, .5)
        && closeTo(changed.nativeSourceStartSeconds, .12) && closeTo(changed.nativeSourceEndSeconds, .62)
        && closeTo(moved.notes.back().startSeconds, .65) && closeTo(nativeSourceTimeAt(map, .78), .78));
    check("source_pitch_and_markers_follow_audio", changed.contour.size() == 101
        && closeTo(changed.contour[18].timeSeconds, .055) && closeTo(changed.consonantSeconds, .055)
        && changed.sibilantMarkers.size() == 2 && closeTo(changed.sibilantMarkers.front(), .0275));
    check("score_pitch_stays_put", changed.pitchControlPoints.size() == 3
        && closeTo(changed.pitchControlPoints[1].timeSeconds, .09) && changed.pitchControlPoints[1].targetMidi == 58.f
        && changed.pitchControlPoints[1].shape == PitchCurveShape::linear);
    check("hand_drawn_gain_stays_put", changed.amplitudeEnvelope.size() == 3
        && closeTo(changed.amplitudeEnvelope[1].timeSeconds, .25) && changed.amplitudeEnvelope[1].gainDb == -1.f);
    check("one_undo_and_redo", model.revisionNumber() == revision + 1 && model.undo() && pinned(current(), .210, .210)
        && model.redo() && pinned(current(), .175, .210));
    check("release_preserves_warp", edit(.055, .055, true) && !pinned(current(), .175, .210)
        && closeTo(nativeSourceTimeAt(nativeClipClock(current()), .175), .210) && model.undo());
    const auto saved = folder.getNonexistentChildFile("time-handles", ".hjpx");
    ProjectModel cold;
    if (!model.save(saved, error) || !cold.load(saved, error)) return false;
    const auto restored = cold.snapshot();
    if (restored.tracks.empty() || restored.tracks.front().clips.empty()) return false;
    const auto& restoredClip = restored.tracks.front().clips.front();
    check("persist_and_edit_after_reopen", pinned(restoredClip, .175, .210) && pinned(restoredClip, .430, .430)
        && cold.editTimeHandle(note.id, .055, .105, false, cold.revisionNumber(), error)
        && pinned(cold.snapshot().tracks.front().clips.front(), .225, .210));

    for (auto algo : {PitchAlgorithm::mld5, PitchAlgorithm::mld3, PitchAlgorithm::mld3Smooth,
                      PitchAlgorithm::nsfHifigan, PitchAlgorithm::world, PitchAlgorithm::vocalShifter,
                      PitchAlgorithm::llsm2, PitchAlgorithm::psola, PitchAlgorithm::wcsK0,
                      PitchAlgorithm::wcsK1, PitchAlgorithm::wcsK2, PitchAlgorithm::wcsHF})
    {
        auto lane = after.tracks.front();
        lane.pitchAlgorithm = algo;
        // Optional fixture pairs for --render-project comparisons on machines
        // with the external models and native synthesis engines installed.
        if (juce::SystemStats::getEnvironmentVariable("HACHI_TIME_HANDLE_RENDER_FIXTURES", {}) == "1")
        {
            for (bool warped : { false, true })
            {
                auto data = warped ? after : before;
                data.tracks.front().pitchAlgorithm = algo;
                ProjectModel fixture;
                fixture.resetDocument(data);
                const auto path = folder.getNonexistentChildFile(
                    pitchAlgorithmName(algo) + (warped ? "-after" : "-before"), ".hjpx");
                if (!fixture.save(path, error)) return false;
            }
        }
        const auto request = AudioEngine::diagnosticNativeRequest(moved, lane);
        const auto key = "request_and_waveform_" + pitchAlgorithmName(algo);
        check(key.toRawUTF8(), std::any_of(request.timeMap.begin(), request.timeMap.end(), [&](const auto& point)
        {
            return closeTo(point.targetSeconds, .175) && closeTo(point.sourceSeconds, .210);
        }) && AudioEngine::nativeClipWaveformHash(moved, lane)
             != AudioEngine::nativeClipWaveformHash(before.tracks.front().clips.front(), lane));
    }

    // Probe the sound strictly between the moved and original attack times.
    const auto attackLevel = [&](const ClipData& input)
    {
        auto request = AudioEngine::diagnosticNativeRequest(input, track);
        const auto audio = backend::PsolaRenderer::render(pcm, rate, rate, request, nullptr, false, [] { return false; });
        if (audio.getNumChannels() < 1 || audio.getNumSamples() != rate) return -1.f;
        return audio.getRMSLevel(0, 188 * rate / 1000, 10 * rate / 1000);
    };
    const auto oldLevel = attackLevel(before.tracks.front().clips.front());
    const auto newLevel = attackLevel(restoredClip);
    std::cout << "psola_attack_rms_before=" << oldLevel << " after=" << newLevel << std::endl;
    check("psola_audible_warp_after_reopen", oldLevel >= 0 && newLevel > .05f && newLevel > 3.f * oldLevel);

    // Subsequent edits rebase target positions but retain the source knots.
    model.resetDocument(after);
    model.setNotesUtauConsonantVelocity({note.id}, 200);
    const auto faster = current();
    check("velocity_retains_source_pins", closeTo(faster.notes.front().consonantSeconds, .0275)
        && pinned(faster, .1475, .210) && pinned(faster, .1475 + .255 * .4725 / .445, .430));

    model.resetDocument(after);
    const auto scaled = model.scaleNativeNotes({note.id, neighbour.id}, neighbour.id, -.415, model.revisionNumber());
    const auto half = current();
    check("selection_scale_halves_target_only", scaled && closeTo(half.notes.front().durationSeconds, .250)
        && pinned(half, half.notes.front().startSeconds + .0275, .210)
        && pinned(half, half.notes.front().startSeconds + .155, .430));

    model.resetDocument(after);
    const auto trimmed = model.trimClip(clip.id, .475, .900);
    const auto crop = current();
    check("trim_rebases_both_clocks", trimmed && closeTo(crop.sourceOffsetSeconds, .075)
        && pinned(crop, .100, .135) && pinned(crop, .355, .355));
    check("undo_trim_restores_pins", model.undo() && pinned(current(), .175, .210)
        && pinned(current(), .430, .430));

    // Native join operates on the shared pitch line. Independent notes use
    // the separate split-only workflow covered by the clip cut below.
    auto connected = after;
    connected.tracks.front().clips.front().notes.front().nativeIndependentPitch = false;
    model.resetDocument(connected);
    const auto pieces = model.splitNativeNotesAt({note.id}, clip.startSeconds + .300);
    check("note_split_keeps_pins", pieces.size() == 1 && pinned(current(), .175, .210)
        && pinned(current(), .430, .430));
    check("note_join_keeps_pins", !pieces.empty() && model.joinNativeNotes(note.id, pieces.front()).isNotEmpty()
        && pinned(current(), .175, .210) && pinned(current(), .430, .430));

    model.resetDocument(after);
    if (model.splitNativeNotesAt({note.id}, clip.startSeconds + .300).empty()) return false;
    const auto rightClip = model.splitClip(clip.id, clip.startSeconds + .300);
    const auto split = model.snapshot().tracks.front().clips;
    check("clip_split_keeps_pins", rightClip.isNotEmpty() && split.size() == 2
        && pinned(split.front(), .175, .210)
        && pinned(split.back(), .130, .430 - nativeSourceTimeAt(map, .300)));

    // Both saved linked audio and ordinary merged clips use child-local maps.
    for (bool linked : {false, true})
    {
        auto first = clip;
        first.id = "lead"; first.startSeconds = .1; first.notes = {neighbour};
        first.notes.front().id = "lead-note"; first.notes.front().startSeconds = .48;
        auto second = clip;
        second.notes.resize(1);
        auto group = assembledLinkedAudio({first, second});
        group.nativeAudioLinked = linked;
        auto data = original;
        data.tracks.front().clips = {group};
        model.resetDocument(data);
        const auto committed = edit(.090, .055);
        const auto c = current();
        check(linked ? "linked_own_clock" : "merged_own_clock", committed && c.parts.size() == 2
            && pinned(c.parts[1], .175, .210) && c.parts.front().sourceTimeMap.empty());
        const auto groupPath = folder.getNonexistentChildFile(linked ? "linked" : "merged", ".hjpx");
        ProjectModel reopenedGroup;
        if (!model.save(groupPath, error) || !reopenedGroup.load(groupPath, error)) return false;
        const auto parts = reopenedGroup.snapshot().tracks.front().clips.front().parts;
        check(linked ? "reopened_linked_pins" : "reopened_merged_pins",
            parts.size() == 2 && pinned(parts.back(), .175, .210)
            && reopenedGroup.editTimeHandle(note.id, .055, .075, false, reopenedGroup.revisionNumber(), error)
            && pinned(reopenedGroup.snapshot().tracks.front().clips.front().parts.back(), .195, .210));
    }
    auto intersect = original;
    intersect.tracks.front().clips.front().notes.back().startSeconds = .36;
    model.resetDocument(intersect);
    check("shared_source_overlap", !edit(.26, .30) && !edit(.09, .30) && edit(.09, .055)
        && closeTo(nativeSourceTimeAt(nativeClipClock(current()), .4), .4));

    model.resetDocument(original);
    I18n strings;
    PianoRollComponent roll(model, strings);
    roll.setSize(1800, 2000);
    roll.setPixelsPerSecond(1000); roll.setRowHeight(25);
    roll.setFocusedTrack(track.id); roll.setFocusedClip(clip.id);
    roll.setTool(PianoRollComponent::Tool::note);
    roll.setTimeHandleMode(true);
    const auto refresh = [&] { model.dispatchPendingMessages(); roll.diagnosticRefresh(); };
    refresh();
    const auto mouse = [&](juce::Point<float> p, juce::Point<float> down, bool right = false)
    {
        return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), p,
            juce::ModifierKeys(right ? juce::ModifierKeys::rightButtonModifier : juce::ModifierKeys::leftButtonModifier),
            0,0,0,0,0,&roll,&roll,juce::Time::getCurrentTime(),down,juce::Time::getCurrentTime(),1,p!=down);
    };
    const juce::Point<float> down(float(roll.pixelForSeconds(.61)), roll.diagnosticYForMidi(57));
    const auto up = down.translated(-35.f, 0.f);
    roll.mouseDown(mouse(down, down)); roll.mouseUp(mouse(down, down)); refresh();
    check("click_pins", pinned(current(), .210, .210));
    const auto pending = model.revisionNumber();
    roll.mouseDown(mouse(down, down)); roll.mouseDrag(mouse(up, down));
    check("preview_only", model.revisionNumber() == pending);
    roll.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)); roll.mouseUp(mouse(up, down)); refresh();
    check("escape_cancels", model.revisionNumber() == pending && pinned(current(), .210, .210));
    roll.mouseDown(mouse(down, down)); roll.mouseDrag(mouse(up, down)); roll.mouseUp(mouse(up, down)); refresh();
    check("drag_commits_once", model.revisionNumber() == pending + 1 && pinned(current(), .175, .210));
    roll.mouseDown(mouse(up, up, true)); roll.mouseUp(mouse(up, up, true)); refresh();
    check("right_click_unpins", !pinned(current(), .175, .210)
        && closeTo(nativeSourceTimeAt(nativeClipClock(current()), .175), .210));
    return ok;
}
}

