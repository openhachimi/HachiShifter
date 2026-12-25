#pragma once
#include "../ProjectModel.h"
#include "../AudioEngine.h"
#include "../backend/NsfHifiganRenderer.h"
#include <iostream>
#include <cmath>

namespace hachi
{
// Headless native Model/codec/request regression. Optional real model checks use
// the same renderer; no replacement HJPX parser, GUI, or source annotation writes.
inline bool runNativeHnsepDefaultSmoke(const juce::File& folder, const juce::File& models = {})
{
    folder.createDirectory(); bool ok = true; juce::Array<juce::var> checks;
    const auto check = [&](const char* name, bool pass) {
        auto* row = new juce::DynamicObject(); row->setProperty("name", name); row->setProperty("passed", pass);
        checks.add(row); ok &= pass; std::cout << name << '=' << pass << '\n';
    };
    ProjectModel model; const auto id = model.addTrack("HNSEP opt-in", true);
    const auto state = [&]() { for (const auto& t : model.snapshot().tracks) if (t.id == id) return t; return TrackData{}; };
    check("new_track_hnsep_off_uv_on", !state().nsfHnsepEnabled && state().nsfNoiseProtection);
    check("new_request_hnsep_off", !backend::Mld5FileRenderRequest{}.nsfHnsepEnabled);
    const auto revision = model.revisionNumber(); model.setTrackNsfHnsepEnabled(id, false);
    check("unchanged_off_no_revision", model.revisionNumber() == revision);
    model.setTrackNsfHnsepEnabled(id, true);
    check("explicit_on_single_revision_uv_unchanged", state().nsfHnsepEnabled && state().nsfNoiseProtection && model.revisionNumber() == revision + 1);
    check("undo_restores_off_without_disabling_uv", model.undo() && !state().nsfHnsepEnabled && state().nsfNoiseProtection);
    check("redo_restores_explicit_on", model.redo() && state().nsfHnsepEnabled);
    juce::String error;
    for (const bool enabled : {true, false}) {
        model.setTrackNsfHnsepEnabled(id, enabled);
        const auto file = folder.getChildFile(enabled ? "explicit-on.hjpx" : "explicit-off.hjpx");
        ProjectModel cold; bool pass = model.save(file, error) && cold.load(file, error); bool found = false;
        for (const auto& t : cold.snapshot().tracks) if (t.id == id) { found = true; pass &= t.nsfHnsepEnabled == enabled && t.nsfNoiseProtection; }
        check(enabled ? "explicit_true_cold_roundtrip" : "explicit_false_cold_roundtrip", pass && found);
    }
    // Exercise the existing native ValueTree codec with the new field absent.
    juce::MemoryBlock bytes; const auto modern = folder.getChildFile("explicit-on.hjpx");
    bool legacyOk = modern.loadFileAsData(bytes);
    auto tree = juce::ValueTree::readFromData(bytes.getData(), bytes.getSize()); legacyOk &= tree.isValid();
    for (auto track : tree) if (track.hasType("Track")) {
        track.removeProperty("nsfHnsepEnabled", nullptr); // Preserve the old explicit UV choice; HNSEP is not that choice.
    }
    juce::MemoryOutputStream stream; tree.writeToStream(stream);
    const auto legacy = folder.getChildFile("legacy-no-hnsep.hjpx"); ProjectModel coldLegacy;
    legacyOk &= legacy.replaceWithData(stream.getData(), stream.getDataSize()) && coldLegacy.load(legacy, error);
    bool legacyFound = false;
    for (const auto& t : coldLegacy.snapshot().tracks) if (t.id == id) { legacyFound = true; legacyOk &= !t.nsfHnsepEnabled && t.nsfNoiseProtection; }
    check("legacy_missing_hnsep_off_uv_stays_on", legacyOk && legacyFound);

    TrackData track = state(); track.pitchAlgorithm = PitchAlgorithm::nsfHifigan; track.nativeNsfAudio = true;
    ClipData clip; clip.id = "hnsep-request-probe"; clip.sourceFile = folder.getChildFile("probe.wav");
    clip.sourceDurationSeconds = clip.durationSeconds = .4;
    NoteData note; note.id = "hnsep-note"; note.durationSeconds = .4; note.midiNote = 60;
    note.contour = {{0,0,0,true},{.4,0,0,true}}; clip.notes.push_back(note); track.clips = {clip};
    ProjectData project; project.tracks = {track};
    const auto offSingle = AudioEngine::diagnosticNativeRequest(clip, track);
    const auto offMerged = AudioEngine::mergedRequestFor({&clip}, track, {}, {});
    const auto offKey = AudioEngine::diagnosticUtauRenderKey(project, clip.id);
    const auto offWave = AudioEngine::nativeClipWaveformHash(clip, track);
    track.nsfHnsepEnabled = true; project.tracks = {track};
    const auto onSingle = AudioEngine::diagnosticNativeRequest(clip, track);
    const auto onMerged = AudioEngine::mergedRequestFor({&clip}, track, {}, {});
    check("single_and_merged_preserve_explicit_hnsep", !offSingle.nsfHnsepEnabled && !offMerged.nsfHnsepEnabled && onSingle.nsfHnsepEnabled && onMerged.nsfHnsepEnabled);
    check("hnsep_toggle_does_not_change_uv_decoder_or_pitch", offSingle.nsfNoiseProtection == onSingle.nsfNoiseProtection
        && offSingle.nsfIncrementalRender == onSingle.nsfIncrementalRender && offSingle.targetMidi == onSingle.targetMidi
        && offSingle.sourceMidi == onSingle.sourceMidi && offSingle.nsfSmoothPitchTransitions == onSingle.nsfSmoothPitchTransitions);
    check("hnsep_invalidates_audio_and_waveform", offKey != AudioEngine::diagnosticUtauRenderKey(project, clip.id)
        && offWave != AudioEngine::nativeClipWaveformHash(clip, track));
    if (models != juce::File{}) {
        constexpr int rate = 44100; juce::AudioBuffer<float> source(1, rate * 2 / 5);
        juce::Random noise(209);
        for (int i=0; i<source.getNumSamples(); ++i)source.setSample(0,i,i<rate*.08?float((noise.nextFloat()*2-1)*.12):float(.15*std::sin(juce::MathConstants<double>::twoPi*220*i/rate)));
        const backend::OrtExecutionConfig execution{backend::InferenceBackend::cpu,-1,2};
        const auto render = [&](bool enable, bool uv) { return backend::NsfHifiganRenderer::render(source,rate,source.getNumSamples(),5,
            std::vector<float>(81,69),{},{{0,0},{.4,.4}},models,execution,backend::NsfHifiganStretchOrder::fixedHop,
            false,{}, {},uv,false,true,{},nullptr,enable); };
        const auto off = render(false,true), on = render(true,true), noUv = render(true,false);
        check("real_default_off_never_uses_hnsep",off.usedModel && !off.usedHarmonicNoise);
        check("real_UV_keeps_f0_guard_without_raw_PCM_reinsertion",off.usedModel&&off.protectedUnvoicedFrames>0&&!off.usedRawUnvoicedCarrier);
        check("real_explicit_on_uses_hnsep",on.usedModel && on.usedHarmonicNoise);
        check("real_hnsep_on_independent_of_uv",noUv.usedModel && noUv.usedHarmonicNoise);
    }
    auto* report = new juce::DynamicObject(); report->setProperty("passed",ok); report->setProperty("checks",checks);
    report->setProperty("realModelChecksRequested", models != juce::File{});
    return folder.getChildFile("report.json").replaceWithText(juce::JSON::toString(juce::var(report),true)) && ok;
}
}
