#pragma once
#include "../NativeNoteJoin.h"

namespace hachi
{
inline bool runNativeSeparationUiSmoke(const juce::File& audio)
{
    if (!audio.existsAsFile()) return false;
    ProjectData data;
    TrackData track;
    track.id = "native";
    track.pitchAlgorithm = PitchAlgorithm::mld5;
    for (int lane = 0; lane != 2; ++lane)
    {
        ClipData clip;
        clip.id = "clip" + juce::String(lane);
        clip.sourceFile = audio;
        clip.startSeconds = .5;
        clip.durationSeconds = clip.sourceDurationSeconds = 1.2;
        NoteData n;
        n.id = "note" + juce::String(lane);
        n.label = "a";
        n.midiNote = n.sourceMidiCenter = float(59 + lane * 4);
        n.durationSeconds = clip.durationSeconds;
        n.sourcePitchMeasured = true;
        std::vector<NativeSourcePitchPoint> reference;
        for (int i = 0; i <= 240; ++i)
        {
            const double time = i * .005;
            const auto cents = float(50 * std::sin(time * juce::MathConstants<double>::twoPi * 5));
            n.contour.push_back({time, cents, 0, true});
            reference.push_back({time, n.midiNote + cents / 100.f, n.midiNote, true});
        }
        clip.nativeSourcePitch = std::make_shared<const std::vector<NativeSourcePitchPoint>>(std::move(reference));
        clip.nativeSourcePitchComplete = true;
        bindNativeNoteSource(n, clip);
        clip.notes = {n};
        track.clips.push_back(std::move(clip));
    }
    data.tracks.push_back(track);
    ProjectModel model;
    model.resetDocument(data);
    I18n strings;
    PianoRollComponent roll(model, strings);
    roll.setFocusedTrack(track.id);
    roll.setPixelsPerSecond(320);
    roll.setRowHeight(24);
    roll.setSize(1300, 880);
    roll.diagnosticRefresh();
    bool ok = true;
    const auto check = [&](const char* name, bool value) {
        std::cout << name << "=" << value << std::endl;
        ok &= value;
    };
    const auto event = [&](juce::Point<float> point, juce::Point<float> down, int clicks) {
        return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), point,
            juce::ModifierKeys::leftButtonModifier, 0,0,0,0,0, &roll,&roll,juce::Time::getCurrentTime(),
            down,juce::Time::getCurrentTime(),clicks,point != down);
    };
    auto sync = [&] { model.dispatchPendingMessages(); roll.diagnosticRefresh(); };
    check("two_overlapping_regions_visible", roll.diagnosticHitCount() == 2);
    if (!ok) return false;
    const auto point = roll.diagnosticHitBounds(0).getCentre();
    const auto dbl = [&] {
        roll.mouseDown(event(point, point, 2));
        roll.mouseDoubleClick(event(point, point, 2));
        roll.mouseUp(event(point, point, 2));
        sync();
    };
    roll.setSelectedNoteIds({"note0", "note1"});
    check("F6_enters_separation", roll.keyPressed(juce::KeyPress(juce::KeyPress::F6Key))
        && roll.currentTool() == PianoRollComponent::Tool::noteSeparation);
    dbl();
    const auto split = model.snapshot();
    if (split.tracks[0].clips[0].notes.size() != 2 || split.tracks[0].clips[1].notes.size() != 2)
    { check("double_click_splits_both", false); return false; }
    check("double_click_splits_both_at_same_time",
        std::abs(split.tracks[0].clips[0].notes[1].startSeconds - split.tracks[0].clips[1].notes[1].startSeconds) < 1.e-8);
    roll.mouseDown(event(point, point, 1));
    const auto moved = point.translated(16.f, 0.f);
    roll.mouseDrag(event(moved, point, 1));
    const auto revision = model.revisionNumber();
    roll.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey));
    roll.mouseUp(event(moved, point, 1));
    check("escape_cancels_boundary_drag", model.revisionNumber() == revision);
    check("F6_enters_boundary_type", roll.keyPressed(juce::KeyPress(juce::KeyPress::F6Key))
        && roll.currentTool() == PianoRollComponent::Tool::noteSeparationType);
    const auto soft = model.contentFingerprint();
    check("both_f6_cuts_start_soft",split.tracks[0].clips[0].notes[0].connectedToNext&&split.tracks[0].clips[1].notes[0].connectedToNext);
    dbl();
    const auto changed=model.snapshot();
    check("double_click_changes_boundary_type", model.revisionNumber() == revision + 1 && model.contentFingerprint() != soft
        && !changed.tracks[0].clips[0].notes[0].connectedToNext&&changed.tracks[0].clips[1].notes[0].connectedToNext);
    dbl();
    check("soft_boundary_restored", model.revisionNumber() == revision + 2&&model.contentFingerprint()==soft);
    check("F6_returns_to_cut_menu",roll.keyPressed(juce::KeyPress(juce::KeyPress::F6Key))
        &&roll.currentTool()==PianoRollComponent::Tool::noteSeparation);
    model.resetDocument(data);
    sync();
    roll.setSelectedNoteIds({"note0", "note1"});
    const auto ids = roll.diagnosticNoteMenuIds("note0");
    check("trill_command_visible", std::find(ids.begin(), ids.end(), PianoRollComponent::separateNotesAsTrillsMenuItem) != ids.end());
    roll.applyNoteMenuChoice("note0", PianoRollComponent::separateNotesAsTrillsMenuItem, 0., {});
    const auto trills = model.snapshot();
    check("trill_menu_cuts_both_recorded_contours",
        trills.tracks[0].clips[0].notes.size() > 3 && trills.tracks[0].clips[1].notes.size() > 3);
    check("one_undo_restores_both_notes", model.undo() && model.snapshot().tracks[0].clips[1].notes.size() == 1
        && model.snapshot().tracks[0].clips[0].notes.size() == 1);
    return ok;
}
}
