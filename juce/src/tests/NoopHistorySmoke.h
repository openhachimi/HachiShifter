#pragma once
#include "../ProjectModel.h"
#include "../backend/McpServer.h"

namespace hachi
{
inline bool noopHistorySmoke()
{
    ProjectData doc;
    auto& voice = doc.tracks.emplace_back();
    voice.id = "voice";
    voice.name = "Voice";
    voice.volume = 2.f;
    voice.trackType = TrackType::utau;
    voice.pitchAlgorithm = PitchAlgorithm::utau;
    voice.utauMode = UtauMode::classic;
    auto& clip = voice.clips.emplace_back();
    clip.id = "phrase";
    clip.fadeOutSeconds = .125;
    voice.renderOrder = RenderOrder::stretchSpliceThenPitch;
    clip.durationSeconds = 1;
    auto& first = clip.notes.emplace_back();
    first.id = "first";
    first.midiNote = 127;
    first.startSeconds = 0;
    first.durationSeconds = .5;
    first.consonantSeconds = 0;
    first.attackSpeed = 20;
    first.utauConsonantVelocity = 100;
    first.utauPreutteranceOverrideEnabled = first.utauOverlapOverrideEnabled = true;
    first.utauPreutteranceSeconds = .08;
    first.utauOverlapSeconds = .015;
    first.utauFlagSplit = true;
    first.utauRegionFlags1 = "g5";
    first.pitchControlPoints = {{-.02, 126.f}, {.55, 127.f}};
    auto& second = clip.notes.emplace_back();
    second.id = "second";
    second.midiNote = 60;
    second.startSeconds = .5;
    second.durationSeconds = .5;
    auto& ds = doc.tracks.emplace_back();
    ds.id = "ds";
    ds.trackType = TrackType::diffSinger;
    ds.pitchAlgorithm = PitchAlgorithm::utau;
    ds.utauMode = UtauMode::mou;

    ProjectModel model;
    model.resetDocument(std::move(doc));
    const auto initial = model.contentFingerprint();
    model.setTrackName("voice", "Edited");
    const auto renamed = model.contentFingerprint();
    if (initial == renamed || !model.undo()) return false;
    const auto saved = model.readSnapshot();
    const auto rev = model.revisionNumber();

    model.setTrackVolume("voice", 2.f);
    model.setTrackVolume("voice", 3.f);
    model.setTrackPan("missing", .8f);
    model.setGridDivision(saved->gridDivision);
    model.setBaseScale(saved->baseScale);
    model.setUtauMode(UtauMode::classic);
    model.setTrackUtauMode("ds", UtauMode::jie);
    model.setNotesRegionFlags({"first"}, true, " g5 ", {}, {}, {});
    model.setNoteAttack("first", -.2, 50.f);
    model.resizeNote("first", -.1, .5);
    model.transposeNote("first", 3.f);
    model.transposeNotes({"first","second"}, 0.f);
    // The adjacent destination opens the very slot the move just closed.
    model.moveUtauNotes({"first"}, .5, 0.f);
    if (model.canUndo() || !model.canRedo() || model.revisionNumber() != rev
        || model.readSnapshot() != saved || model.contentFingerprint() != initial
        || !model.redo() || model.contentFingerprint() != renamed || !model.undo()) return false;

    // The lead-in handle releases both overrides together with the speed.
    model.setNotesUtauConsonantVelocity({"first"}, 175, true);
    const auto dragged = model.readSnapshot();
    const auto& adjusted = dragged->tracks[0].clips[0].notes[0];
    if (adjusted.utauPreutteranceOverrideEnabled || adjusted.utauOverlapOverrideEnabled
        || adjusted.utauConsonantVelocity != 175 || !model.undo() || model.canUndo()
        || model.contentFingerprint() != initial) return false;
    model.setNotesUtauConsonantVelocity({"first"}, 100, true);
    if (model.readSnapshot()->tracks[0].clips[0].notes[0].utauPreutteranceOverrideEnabled
        || !model.undo() || model.canUndo() || model.contentFingerprint() != initial) return false;

    // A partial command must preserve its unspecified counterpart at commit time.
    backend::McpServer mcp(model, nullptr);
    const auto run = [&](const char* command, const char* json)
    {
        const auto result = mcp.executeTool(command, juce::JSON::parse(juce::String(json)));
        return !static_cast<bool>(result.getProperty("isError", false));
    };
    if (!run("set_note", R"({"note_id":"first","utau_consonant_velocity":175})")
        || !model.readSnapshot()->tracks[0].clips[0].notes[0].utauPreutteranceOverrideEnabled
        || !model.undo() || model.canUndo()) return false;
    if (!run("set_note", R"({"note_id":"first","consonant_seconds":0.125})")) return false;
    const auto consonantEdit = model.readSnapshot();
    const auto& editedNote = consonantEdit->tracks[0].clips[0].notes[0];
    if (editedNote.consonantSeconds != .125 || editedNote.attackSpeed != 20
        || !model.undo() || model.canUndo()) return false;
    if (!run("set_clip", R"({"clip_id":"phrase","fade_in_seconds":0.25})")) return false;
    const auto fadeEdit = model.readSnapshot();
    const auto& editedClip = fadeEdit->tracks[0].clips[0];
    if (editedClip.fadeInSeconds != .25 || editedClip.fadeOutSeconds != .125
        || !model.undo() || model.canUndo()) return false;
    if (!run("set_track", R"({"track_id":"voice","merge_contiguous_source":true})")) return false;
    const auto renderEdit = model.readSnapshot();
    if (renderEdit->tracks[0].renderOrder != RenderOrder::stretchSpliceThenPitch
        || !renderEdit->tracks[0].mergeContiguousSource || !model.undo() || model.canUndo()) return false;
    if (!run("set_track", R"({"track_id":"voice","pitch_algorithm":"wcsndm-k2"})")
        || !run("set_track", R"({"track_id":"voice","pitch_algorithm":"utau4"})")) return false;
    const auto modeEdit = model.readSnapshot();
    if (modeEdit->tracks[0].pitchAlgorithm != PitchAlgorithm::utau || modeEdit->tracks[0].utauMode != UtauMode::jie
        || !model.undo() || model.readSnapshot()->tracks[0].pitchAlgorithm != PitchAlgorithm::wcsK2
        || !model.undo() || model.canUndo() || model.contentFingerprint() != initial) return false;
    if (run("set_track", R"({"track_id":"voice","pitch_algorithm":"bad","name":"Ignored"})")
        || !model.canRedo() || model.contentFingerprint() != initial) return false;

    // One real change in a mixed selection still replaces the redo branch.
    model.transposeNotes({"first","second"}, 1.f);
    if (model.canRedo() || model.contentFingerprint() == initial || !model.undo()
        || model.contentFingerprint() != initial || model.canUndo()) return false;
    const std::vector<PitchCurveEditPoint> points{{0.,60.f},{.5,62.f}};
    if (!model.setNotePitchCurve("second", points, true)) return false;
    const auto authored = model.contentFingerprint();
    model.flattenNotePitch({"second"});
    const auto flat = model.contentFingerprint();
    if (flat == authored || !model.undo() || model.contentFingerprint() != authored) return false;
    const auto curveRev = model.revisionNumber();
    if (!model.setNotePitchCurve("second", points, true) || model.revisionNumber() != curveRev
        || !model.redo() || model.contentFingerprint() != flat) return false;
    const auto flatRev = model.revisionNumber();
    model.flattenNotePitch({"second"});
    return model.revisionNumber() == flatRev && model.undo() && model.contentFingerprint() == authored;
}
}
