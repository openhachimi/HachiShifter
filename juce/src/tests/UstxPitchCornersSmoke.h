#pragma once
#include "../backend/UstxImporter.h"
#include "../backend/UstExchange.h"
#include "../ProjectModel.h"
#include "../AudioEngine.h"
#include "../NativeAutoMaterialPitchModes.h"
#include "../NativeVirtualSinglePitch.h"
#include <juce_cryptography/juce_cryptography.h>
#include <cmath>
#include <iostream>
#include <limits>

namespace hachi
{
inline bool runUstxPitchCornersSmoke(const juce::File& output)
{
    using backend::UstxImporter;
    const auto root = output.getChildFile("ustx-pitch-corners-" + juce::Uuid().toString());
    if (root.createDirectory().failed()) return false;
    bool ok = true; juce::String log, error; juce::StringArray warnings;
    const auto check = [&](const char* name, bool pass) { ok &= pass; log += juce::String(name) + "=" + (pass ? "PASS" : "FAIL") + " | " + error + "\n"; error.clear(); };
    const auto finish = [&] { std::cout << "ustx_pitch_corners=" << ok << "|output=" << root.getFullPathName() << std::endl;
        if (!ok) std::cerr << log << std::endl; return root.getChildFile("verification.txt").replaceWithText(log, false, false, nullptr) && ok; };
    const auto document = [](const std::string& points, bool snap = false) {
        return std::string("ustx_version: '0.10'\nresolution: 480\nbpm: 125\ntracks: [{track_name: corner-fixture}]\nvoice_parts:\n- track_no: 0\n  position: 0\n  duration: 40110\n  notes:\n  - position: 39870\n    duration: 240\n    tone: 63\n    lyric: ge\n    pitch:\n      data: [")
            + points + "]\n      snap_first: " + (snap ? "true" : "false") + "\n";
    };
    const std::string raw = "\xef\xbb\xbf" + document("{x: -40, y: 0, shape: io}, {x: 10, y: -12.867617, shape: io}, {x: 40, y: -16.420454, shape: io}, {x: 40, y: 0, shape: io}", true);
    const auto parsed = UstxImporter::parse(raw, error, warnings);
    check("ge_true_corner_not_sorted_or_deleted", parsed && parsed->notes.size() == 1 && parsed->notes[0].lyric == "ge"
        && parsed->notes[0].hasPitchBend && parsed->notes[0].widthsMs == std::vector<double>({50, 30, 0})
        && parsed->notes[0].pitchTenths == std::vector<double>({-12.867617, -16.420454, 0}));
    if (!parsed) return finish();
    juce::MemoryBlock restored;
    check("raw_protocol_bytes_and_corner_warning", parsed->sourceText == juce::String::fromUTF8(raw.data(), int(raw.size()))
        && restored.fromBase64Encoding(parsed->sourceBytes) && restored == juce::MemoryBlock(raw.data(), raw.size())
        && warnings.joinIntoString("\n").contains("zero-width pitch corner"));
    auto duplicate = UstxImporter::parse(document("{x: -40, y: 0, shape: l}, {x: 10, y: 2, shape: io}, {x: 10, y: 2, shape: io}, {x: 40, y: 0, shape: io}"), error, warnings);
    check("only_identical_X_Y_shape_is_redundant", duplicate && duplicate->notes[0].widthsMs == std::vector<double>({50, 30})
        && duplicate->notes[0].shapes.size() == 2 && duplicate->notes[0].shapes[0] == "s"
        && warnings.joinIntoString("\n").contains("redundant equal-x/y/shape"));
    auto shapes = UstxImporter::parse(document("{x: -40, y: 0, shape: io}, {x: 10, y: 2, shape: io}, {x: 10, y: 2, shape: l}, {x: 40, y: 0, shape: io}"), error, warnings);
    check("equal_X_Y_different_outgoing_shape_retained", shapes && shapes->notes[0].widthsMs.size() == 3
        && shapes->notes[0].widthsMs[1] == 0 && shapes->notes[0].shapes[2] == "s");
    auto snap = UstxImporter::parse(document("{x: 0, y: -10, shape: io}, {x: 0, y: -10, shape: io}, {x: 40, y: 0, shape: io}", true), error, warnings);
    check("snap_first_cannot_erase_a_later_raw_identical_point", snap && snap->notes[0].pitchStartTenths == 0
        && snap->notes[0].widthsMs.size() == 2 && snap->notes[0].widthsMs[0] == 0 && snap->notes[0].pitchTenths[0] == -10);
    juce::StringArray untouched {"sentinel"};
    const auto descending = UstxImporter::parse(document("{x: -40, y: 0}, {x: 40, y: -10}, {x: 10, y: 0}"), error, untouched);
    check("descending_rejected_with_exact_note_and_point_evidence", !descending && error.contains("lyric='ge'") && error.contains("position=39870")
        && error.contains("pitch.data[2]") && error.contains("decreases") && untouched.size() == 1);
    const auto source = root.getChildFile("synthetic-ge.ustx");
    check("own_synthetic_source", source.replaceWithData(raw.data(), raw.size()));
    const auto originalSHA = juce::SHA256(source).toHexString();
    ProjectModel model; juce::String trackId;
    check("real_Model_import_no_PBW_minimum_clamp", model.addUstFile(source, error, warnings, ProjectModel::UstImportMode::replaceProject, &trackId, 0, TrackType::hachi));
    auto data = model.snapshot();
    if (data.tracks.size() != 1 || data.tracks[0].clips.empty() || data.tracks[0].clips[0].notes.empty()) return finish();
    const auto& parent = data.tracks[0].clips[0]; const auto& note = parent.notes[0];
    const auto origin = parent.startSeconds + note.startSeconds; const double corner = .04, leftProbe = corner - 1.e-6, rightProbe = corner + 1.e-6;
    const auto relative = [&](const NoteData& n, double t) { return (evaluatePitchCurve(n.pitchControlPoints, t) - n.midiNote) * 100; };
    check("nonzero_39870_tick_origin_and_raw_zero_width_controls", std::abs(origin - 39.87) < 1.e-9 && note.pitchControlPoints.size() == 4
        && note.pitchControlPoints[2].timeSeconds == note.pitchControlPoints[3].timeSeconds);
    check("canonical_curve_left_limit_and_right_value", std::abs(relative(note, leftProbe) + 164.20454) < .02
        && std::abs(relative(note, corner)) < .02 && std::abs(relative(note, rightProbe)) < .02);
    {
        ProjectModel appended;
        auto destination=data;
        destination.bpm=100.;
        destination.tempoChanges={{12.,90.}};
        appended.resetDocument(destination);
        juce::String addedId;
        check("append_into_different_tempo_map",appended.addUstFile(source,error,warnings,ProjectModel::UstImportMode::addTrack,&addedId,0,TrackType::hachi));
        const auto after=appended.snapshot();
        const auto added=std::find_if(after.tracks.begin(),after.tracks.end(),[&](const auto& t){return t.id==addedId;});
        bool matches=false;
        if(added!=after.tracks.end())
        {
            // Oracle: reproduce the previous two-pass baseline on this same track.
            auto oldBaseline=backend::ustexchange::trackState(*added,after);
            const auto rawTempoBaseline=backend::ustexchange::trackState(*added,data);
            oldBaseline.getDynamicObject()->setProperty("Tempo",rawTempoBaseline["Tempo"]);
            oldBaseline.getDynamicObject()->setProperty("_tempos",rawTempoBaseline["_tempos"]);
            matches=added->ustBaseline==juce::JSON::toString(oldBaseline,true)
                &&oldBaseline["_layout"]!=rawTempoBaseline["_layout"];
        }
        check("append_baseline_keeps_source_tempo_and_destination_layout",matches);
    }
    const auto host = AudioEngine::projectTrackNotePitch(data.tracks[0], data.nativeConnections);
    check("host_packet_keeps_exact_corner_not_five_ms_ramp", host.size() == 1 && host[0].continuousLocalCents
        && std::abs(host[0].continuousLocalCents(std::nextafter(corner, -std::numeric_limits<double>::infinity())) + 164.20454) < .02
        && std::abs(host[0].continuousLocalCents(corner)) < .02 && std::abs(host[0].continuousLocalCents(rightProbe)) < .02);
    NativeAutoMaterialPitchModes::Report frozen;
    check("whole_pipeline_frozen_target_guard_survives", NativeAutoMaterialPitchModes::prepare(data, trackId,
        NativeAutoMaterialPitchModes::Mode::importedUtauTarget, frozen, error) && frozen.maximumFrozenErrorCents <= .02
        && std::abs(relative(data.tracks[0].clips[0].notes[0], leftProbe) + 164.20454) < .02
        && std::abs(relative(data.tracks[0].clips[0].notes[0], corner)) < .02);
    ProjectModel frozenModel, cold; frozenModel.resetDocument(data);
    check("cold_HJPX_keeps_raw_and_frozen_step", frozenModel.save(root.getChildFile("frozen-ge.hjpx"), error)
        && cold.load(root.getChildFile("frozen-ge.hjpx"), error)
        && cold.snapshot().tracks[0].ustSourceDocument == parsed->sourceText
        && std::abs(relative(cold.snapshot().tracks[0].clips[0].notes[0], leftProbe) + 164.20454) < .02
        && std::abs(relative(cold.snapshot().tracks[0].clips[0].notes[0], corner)) < .02);
    // Local nextafter guards can collapse after adding a 39.87s origin. The
    // existing final sampler must reconstruct ABSOLUTE one-sided target guards.
    auto targetTrack = cold.snapshot().tracks[0]; const auto& targetParent = targetTrack.clips[0];
    const auto targetNote = targetParent.notes[0]; const auto targetOrigin = targetParent.startSeconds + targetNote.startSeconds;
    const auto targetEnd = targetOrigin + targetNote.durationSeconds;
    ClipData next; next.id = "synthetic-next"; next.startSeconds = targetEnd; next.durationSeconds = .2;
    NoteData following; following.id = "following-target"; following.durationSeconds = .2; following.midiNote = targetNote.midiNote;
    following.materialTargetPitchLocked = true; following.pitchControlPoints = {{0, following.midiNote, PitchCurveShape::linear}, {.2, following.midiNote, PitchCurveShape::linear}};
    next.notes = {following}; targetTrack.clips.push_back(next);
    NativeVirtualConnectionPlan geometry; NativeVirtualMember first, second;
    first.noteId = targetNote.id; first.from = targetOrigin; first.to = targetEnd;
    second.noteId = following.id; second.from = targetEnd; second.to = targetEnd + .2;
    geometry.members = {first, second}; geometry.handovers = {{first.noteId, second.noteId, targetEnd, targetEnd, false}};
    const auto rootTarget = nativeVirtualContinuityCurves(targetTrack, "synthetic-corner-target", geometry, sharedPitchLines(targetTrack));
    const double absoluteCorner = targetOrigin + corner;
    bool storedLeftLimit = false, storedRight = false;
    if (rootTarget.size() == 1) for (const auto& p : rootTarget[0].points)
    {
        if (p.timeSeconds == std::nextafter(absoluteCorner, -std::numeric_limits<double>::infinity()))
            storedLeftLimit |= std::abs((p.targetMidi - targetNote.midiNote) * 100 + 164.20454) < .02;
        if (p.timeSeconds == absoluteCorner) storedRight |= std::abs((p.targetMidi - targetNote.midiNote) * 100) < .02;
    }
    check("absolute_corner_retains_both_one_sided_values", rootTarget.size() == 1 && rootTarget[0].active && storedLeftLimit && storedRight);
    check("absolute_final_target_and_audio_frame_no_fake_ramp", rootTarget.size() == 1
        && std::abs((evaluatePitchCurve(rootTarget[0].points, absoluteCorner - 1.e-6) - targetNote.midiNote) * 100 + 164.20454) < .02
        && std::abs((evaluatePitchCurve(rootTarget[0].points, absoluteCorner) - targetNote.midiNote) * 100) < .02
        && std::abs((evaluatePitchCurve(rootTarget[0].points, absoluteCorner - 1. / 48000) - targetNote.midiNote) * 100 + 164.20454) < .03);
    check("original_source_bytes_never_rewritten", juce::SHA256(source).toHexString() == originalSHA);
    return finish();
}
}
