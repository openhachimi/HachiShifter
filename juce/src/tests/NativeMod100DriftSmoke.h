#pragma once
#include "../ProjectModel.h"
#include "../NativeAutoMaterialPitchModes.h"
#include "../NativeSourceReplacementPlan.h"
#include "../SampleSettings.h"
#include "../OttoMaterialIO.h"
#include "../NativeTrimSource.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_cryptography/juce_cryptography.h>
#include <iostream>

namespace hachi
{
// A measured source contour that drifts a quarter-tone across one second must
// not survive a mod100 "retain 100%" intact; the mode keeps the take's fast
// expression only and re-centres it on the authored pitch. This is the single
// note-level proof for the fix that the full producer verifies by output audio.
inline bool runNativeMod100DriftSmoke(const juce::File& output)
{
    const auto root = output.getChildFile("native-mod100-drift-" + juce::Uuid().toString());
    if (root.createDirectory().failed()) return false;
    bool ok = true; juce::String log, error;
    const auto check = [&](const char* name, bool pass)
    { ok &= pass; log += juce::String(name) + "=" + (pass ? "PASS" : "FAIL") + (pass || error.isEmpty() ? juce::String{} : " | " + error) + "\n"; };

    // A real measured take of one held note that sags a quarter tone.
    const auto wav = [&](const juce::File& file, double hz)
    {
        juce::AudioBuffer<float> pcm(1, 48000);
        for (int i = 0; i < pcm.getNumSamples(); ++i)
        {
            const auto t = double(i) / 48000;
            const auto drift = .25 * t; // +0.25 st across the second
            const auto instant = hz * std::pow(2., drift / 12.);
            pcm.setSample(0, i, float(.2 * std::sin(juce::MathConstants<double>::twoPi * instant * i / 48000.)));
        }
        auto stream = file.createOutputStream(); juce::WavAudioFormat format;
        std::unique_ptr<juce::AudioFormatWriter> writer(stream ? format.createWriterFor(stream.release(), 48000, 1, 24, {}, 0) : nullptr);
        return writer && writer->writeFromAudioSampleBuffer(pcm, 0, pcm.getNumSamples());
    };
    const auto audio = root.getChildFile("source.wav");
    check("fixture", wav(audio, 220.0));

    SampleRegionSetting row;
    row.name = "a"; row.materialAudioId = "source"; row.materialRegionId = "a";
    row.regionEndSeconds = 1.0; row.alignmentSeconds = .5; row.fixedDurationSeconds = .5;
    row.role = NativeSegmentRole::vowel;
    auto rows = std::make_shared<const std::vector<SampleRegionSetting>>(std::vector<SampleRegionSetting>{row});

    NoteData note; note.id = "note"; note.label = "a"; note.durationSeconds = 1;
    note.midiNote = note.sourceMidiCenter = 60; note.sourcePitchMeasured = true;
    note.nativeSourceTrendTranspose = true; note.materialTargetPitchLocked = true;
    note.nativeScoreMaterialAligned = true;
    for (int i = 0; i <= 200; ++i)
    {
        const auto t = double(i) * .005;
        note.contour.push_back({t, float(.25 * t * 100), float(.25 * t * 100), true});
    }
    ClipData clip; clip.id = "clip"; clip.sourceFile = audio; clip.durationSeconds = clip.sourceDurationSeconds = 1;
    clip.nativeSourcePitch = nativeSourcePitchReference({note}, [](double t) { return t; });
    clip.nativeSourcePitchComplete = true;
    clip.notes = {note};
    TrackData track; track.id = "track"; track.nativeNsfAudio = true; track.clips = {clip};
    ProjectData data; data.tracks = {track};

    ProjectModel model; model.resetDocument(data);
    const auto revision = model.revisionNumber();
    ProjectModel::MaterialSourceChoice choice;
    choice.noteId = "note"; choice.audio = audio; choice.completeRows = rows;
    choice.audioId = "source"; choice.regionId = "a"; choice.alias = "a";
    const auto result = model.applyAutomaticMaterialSources({choice}, {}, revision, error, true);
    check("apply", !result.rejected && result.changed);

    NativeAutoMaterialPitchModes::Report report;
    ProjectModel staged; staged.resetDocument(model.snapshot());
    auto data2 = staged.snapshot();
    check("prepare", NativeAutoMaterialPitchModes::prepare(data2, track.id, NativeAutoMaterialPitchModes::Mode::sourceTrendMod100, report, error));
    const auto snap = data2;
    const auto& n = snap.tracks[0].clips[0].notes[0];
    // The retained target must be centred on the authored pitch, not the take's
    // drifting centre: the slow component is removed, the fast modulation kept.
    double lo = 127, hi = -1;
    for (const auto& p : n.contour) if (p.voiced) { lo = std::min(lo, double(n.midiNote + p.relativeCents / 100)); hi = std::max(hi, double(n.midiNote + p.relativeCents / 100)); }
    check("drift_removed", lo >= 59.9 && hi <= 60.1);
    check("centre_unchanged", n.midiNote == 60 && (n.sourceMidiCenter < 0 || std::abs(n.sourceMidiCenter - 60) < .01f));
    log += " midiNote=" + juce::String(n.midiNote) + " sourceMidiCenter=" + juce::String(n.sourceMidiCenter) + "\n";
    const auto written = root.getChildFile("verification.txt").replaceWithText(log);
    std::cout << "native_mod100_drift=" << ok << " | " << log;
    return ok && written;
}
}
