#pragma once
#include "../NativeAutoMaterialPitchModes.h"
#include "NativeMld5PitchCacheNumerics.h"
#include "../AudioEngine.h"
#include "../NativeExpressionBudget.h"
#include "../OttoMaterialIO.h"
#include "../PronunciationTiming.h"
#include "../NativeVirtualRenderPlan.h"
#include "../NativeTrimSource.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_cryptography/juce_cryptography.h>
#include <cmath>
#include <iostream>
#include <limits>

namespace hachi
{
inline bool runNativeAutoMaterialPitchModesSmoke(const juce::File& output)
{
    using Modes = NativeAutoMaterialPitchModes;
    const auto root = output.getChildFile("native-pitch-modes-" + juce::Uuid().toString());
    if (root.createDirectory().failed()) return false;
    bool ok = true; juce::String log, error;
    const auto check = [&](const char* name, bool pass) { ok &= pass; log += juce::String(name) + "=" + (pass ? "PASS" : "FAIL") + " | " + error + "\n"; error.clear(); };
    const auto finish = [&] { std::cout << "native_auto_material_pitch_modes=" << ok << "|output=" << root.getFullPathName() << std::endl;
        if (!ok) std::cerr << log << std::endl; return root.getChildFile("verification.txt").replaceWithText(log, false, false, nullptr) && ok; };
    {
        // Synthetic plateau in a 165-ms syllable: the narrower window must
        // treat more of it as a local trend than on a sustained note.
        NoteData syllable, sustain;
        syllable.midiNote = sustain.midiNote = 60.f;
        syllable.durationSeconds = .165;
        sustain.durationSeconds = 1.;
        constexpr std::size_t middle = 16;
        std::vector<float> raw(33, 60.f);
        for (std::size_t i = 12; i <= 20; ++i) raw[i] = 63.f;
        raw[5] = 0.f;
        const auto apply = [](std::vector<float> midi, const NoteData& note)
        {
            std::vector<NativeOwnedFrame> frames;
            frames.reserve(midi.size());
            for (std::size_t i = 0; i < midi.size(); ++i)
                frames.push_back({&note, (.005 * i) + (note.durationSeconds > .5 ? .4 : 0.),
                    std::min(.12, note.durationSeconds * .25)});
            boundNativeExpressionFrames(midi, frames, NativeExpressionBudget{});
            return midi;
        };
        const auto shortResult = apply(raw, syllable), longResult = apply(raw, sustain);
        auto bent = raw;
        std::vector<NativeOwnedFrame> bentFrames;
        for (std::size_t i = 0; i < raw.size(); ++i)
        {
            const auto reference = 57.f + float(i) * .125f;
            bentFrames.push_back({&syllable, .005 * i, syllable.durationSeconds * .25, reference});
            if (raw[i] > 0.f) bent[i] += reference - 60.f;
        }
        boundNativeExpressionFrames(bent, bentFrames, NativeExpressionBudget{});
        bool sameResidual = true;
        for (std::size_t i = 0; i < raw.size(); ++i)
            sameResidual &= raw[i] == 0.f ? bent[i] == 0.f
                : std::abs((bent[i] - bentFrames[i].referenceMidi) - (shortResult[i] - 60.f)) < .00001f;
        check("adaptive_budget_reduces_residual_without_straightening_moving_author_target", sameResidual);
        {
            auto control = raw;
            auto owners = bentFrames;
            auto authored = syllable;
            authored.pitchUserAuthored = true;
            owners[8].note = &authored;
            owners[9].note = nullptr;
            NativeExpressionBudget scoreAnchor;
            scoreAnchor.diagnosticScoreAnchor = true;
            boundNativeExpressionFrames(control, owners, scoreAnchor);
            bool exact = true;
            for (std::size_t i = 0; i < raw.size(); ++i)
                exact &= control[i] == (i == 5 || i == 8 || i == 9 ? raw[i] : owners[i].referenceMidi);
            check("diagnostic_score_anchor_preserves_uv_manual_and_unowned_frames", exact);
        }
        {
            ProjectData scoreData;
            TrackData scoreTrack; scoreTrack.id = "baseline-track";
            ClipData scoreClip; scoreClip.id = "baseline-clip"; scoreClip.durationSeconds = .165;
            auto scoreNote = syllable; scoreNote.id = "baseline-note";
            scoreNote.nativeAuthorPitchBaseline = {{0., -3.f, PitchCurveShape::linear}, {.160, 1.f, PitchCurveShape::linear}};
            scoreClip.notes.push_back(scoreNote); scoreTrack.clips.push_back(scoreClip); scoreData.tracks.push_back(scoreTrack);
            ProjectModel saved, loaded; saved.resetDocument(std::move(scoreData));
            const auto file = root.getChildFile("author-baseline.hjpx");
            const auto cold = saved.save(file, error) && loaded.load(file, error);
            bool preserves = false;
            if (cold)
            {
                const auto data = loaded.snapshot();
                const auto& n = data.tracks.front().clips.front().notes.front();
                const NativeOwnedFrame frame{&n, .080, .04};
                preserves = n.nativeAuthorPitchBaseline.size() == 2 && std::abs(frame.centreMidi() - 59.f) < .00001f;
            }
            check("native_author_baseline_survives_cold_codec_and_drives_budget_centre", preserves);
        }
        check("adaptive_budget_reduces_short_sweep_more_than_long", shortResult[middle] > 60.f
            && shortResult[middle] < longResult[middle] - .5f && longResult[middle] <= raw[middle]);
        check("adaptive_budget_never_voices_a_hole", shortResult[5] == 0.f && longResult[5] == 0.f);
        syllable.pitchUserAuthored = true;
        check("adaptive_budget_preserves_user_authored_pitch_exactly", apply(raw, syllable) == raw);
        auto modulation = std::vector<float>(33);
        for (std::size_t i = 0; i < modulation.size(); ++i)
            modulation[i] = 60.f + .15f * std::sin(float(i) * .25f);
        check("adaptive_budget_preserves_small_sustained_modulation_exactly", apply(modulation, sustain) == modulation);
        // A drift far outside the short-note allowance must be trimmed harder on
        // a short syllable than on a long note, while a long note keeps its own
        // movement (measured on the delivery: a 1.7 s note keeps correlation
        // 0.99 with its source trend).
        NoteData driftShort, driftLong;
        driftShort.midiNote = driftLong.midiNote = 60.f;
        driftShort.durationSeconds = .17;
        driftLong.durationSeconds = 1.7;
        // Frames must match the note they belong to: a 0.17 s note has 34 frames,
        // and `local` must stay inside the note or the edge allowance dominates.
        // A plateau separates the two allowances cleanly: a constant offset has
        // no fast component at all, so the result is decided by the slow limit
        // (0.30 on a short note, 0.60 on a long one). A ramp only spans part of
        // each window and hides the difference.
        const auto driftOf = [](const NoteData& note)
        {
            const auto frames = static_cast<std::size_t>(std::lround(note.durationSeconds / .005));
            std::vector<float> midi(frames, 60.55f); // 55 cents sharp for the whole note
            return midi;
        };
        const auto rawShort = driftOf(driftShort), rawLong = driftOf(driftLong);
        const auto shortDrift = apply(rawShort, driftShort), longDrift = apply(rawLong, driftLong);
        const auto rise = [](const std::vector<float>& v) { return v.back() - v.front(); };
        // Measure the BODY, not the first/last frame: the edge allowance is
        // 1.20 semitones regardless of note length (it preserves a real scoop or
        // fall-off), so the outer frames are not where a short-note drift is
        // trimmed. The project audit's body window is 20..80%.
        const auto bodyRise = [](const std::vector<float>& v)
        {
            const auto a = static_cast<std::size_t>(v.size() * .2), b = static_cast<std::size_t>(v.size() * .8);
            return v[b] - 60.f;
        };
        error = "short_body_rise=" + juce::String(bodyRise(shortDrift), 3)
            + " long_body_rise=" + juce::String(bodyRise(longDrift), 3)
            + " raw=" + juce::String(bodyRise(rawLong), 3);
        // The short note's body window still overlaps its 25%-of-duration edge
        // zone, so it is not clamped all the way to the short limit; what matters
        // is that it is trimmed strictly more than the long note, which keeps the
        // whole 55 cents.
        check("short_note_drift_is_trimmed_more_than_long_note_drift",
            bodyRise(shortDrift) < bodyRise(longDrift) - .05f);
        check("long_note_drift_is_not_flattened", bodyRise(longDrift) > bodyRise(rawLong) * .95f);
    }
    const auto boundary = 69.87, leftULP = std::nextafter(boundary, -std::numeric_limits<double>::infinity());
    const std::vector<PitchCurveEditPoint> ulpStep {{leftULP - .005, 65, PitchCurveShape::linear}, {leftULP, 65, PitchCurveShape::linear},
        {boundary, 59.012737274f, PitchCurveShape::linear}, {boundary + .005, 59.012737274f, PitchCurveShape::linear}};
    const std::vector<PitchCurveEditPoint> repeatedX {{boundary - .005, 65, PitchCurveShape::linear}, {boundary, 65, PitchCurveShape::linear},
        {boundary, 59.012737274f, PitchCurveShape::linear}, {boundary + .005, 59.012737274f, PitchCurveShape::linear}};
    check("exact_left_ULP_control_keeps_its_own_value", evaluatePitchCurve(ulpStep, leftULP) == 65);
    check("exact_boundary_and_repeated_X_remain_right_continuous", evaluatePitchCurve(ulpStep, boundary) == 59.012737274f
        && evaluatePitchCurve(repeatedX, boundary) == 59.012737274f && evaluatePitchCurve(repeatedX, leftULP) == 65);
    TrackData sharedSeam; sharedSeam.id = "shared-seam"; sharedSeam.trackType = TrackType::hachi; sharedSeam.pitchAlgorithm = PitchAlgorithm::world;
    ClipData sharedOwner; sharedOwner.id = "shared-owner"; sharedOwner.startSeconds = 115.71; sharedOwner.durationSeconds = .705; sharedOwner.nativeAudioLinked = true;
    NoteData ga; ga.id = "shared-ga"; ga.label = "ga"; ga.durationSeconds = .24; ga.midiNote = 65;
    ga.materialTargetPitchLocked = ga.nativePitchHandlesPlaced = true;
    ga.pitchControlPoints = {{0, 64.864784241f, PitchCurveShape::linear}, {.24, 64.864784241f, PitchCurveShape::linear}};
    NoteData vowel = ga; vowel.id = "shared-i"; vowel.label = "i"; vowel.startSeconds = .24; vowel.durationSeconds = .465; vowel.midiNote = 60;
    vowel.pitchControlPoints = {{0, 60.172897339f, PitchCurveShape::linear}, {.465, 60.172897339f, PitchCurveShape::linear}};
    sharedOwner.notes = {ga, vowel}; sharedSeam.clips = {sharedOwner}; const auto sharedBoundary = sharedOwner.startSeconds + ga.durationSeconds;
    const auto seamLines = sharedPitchLines(sharedSeam); const auto* gaLine = seamLines.memberFor(ga.id); const auto* iLine = seamLines.memberFor(vowel.id);
    check("shared_source_keeps_directed_left_limit_without_ramping", gaLine && gaLine->line && iLine && iLine->line
        && gaLine->line->midiAt(sharedBoundary - 1.e-6) == 64.864784241f
        && gaLine->line->midiAt(std::nextafter(sharedBoundary, -std::numeric_limits<double>::infinity())) == 64.864784241f
        && iLine->line->midiAt(sharedBoundary) == 60.172897339f);
    check("shared_cut_UI_handle_still_owned_only_by_right_note", gaLine && iLine && !gaLine->owns(sharedBoundary) && iLine->owns(sharedBoundary));
    // Editing existing handles changes no counts, IDs, note geometry or labels.
    // A copied/committed track must not reuse the previous shared target line.
    auto editedSharedSeam = sharedSeam;
    for (auto& point : editedSharedSeam.clips[0].notes[0].pitchControlPoints) point.targetMidi += 2.f;
    const auto editedSeamLines = sharedPitchLines(editedSharedSeam);
    const auto* editedGaLine = editedSeamLines.memberFor(ga.id);
    check("shared_line_same_count_control_Y_edit_is_visible", gaLine && gaLine->line && editedGaLine && editedGaLine->line
        && editedSharedSeam.clips[0].notes[0].pitchControlPoints.size() == sharedSeam.clips[0].notes[0].pitchControlPoints.size()
        && gaLine->line->midiAt(sharedBoundary - .12) == 64.864784241f
        && editedGaLine->line->midiAt(sharedBoundary - .12) == 64.864784241f + 2.f);
    const auto detail = [](double t) { return 38. * std::sin(2 * juce::MathConstants<double>::pi * 5. * t) + 11. * std::sin(2 * juce::MathConstants<double>::pi * .7 * t); };
    const auto voiced = [](double t) { return !(t >= .110 && t <= .130); };
    const auto makeWave = [&](const juce::File& file, float centre) {
        juce::AudioBuffer<float> pcm(1, 48000); double phase = 0;
        for (int i = 0; i < pcm.getNumSamples(); ++i)
        { const auto t = i / 48000.; const auto frequency = 440 * std::pow(2., (centre + detail(t) / 100 - 69) / 12);
          phase += 2 * juce::MathConstants<double>::pi * frequency / 48000.; pcm.setSample(0, i, voiced(t) ? .09f * float(std::sin(phase)) : 0.f); }
        auto stream = file.createOutputStream(); juce::WavAudioFormat format;
        std::unique_ptr<juce::AudioFormatWriter> writer(stream ? format.createWriterFor(stream.release(), 48000, 1, 24, {}, 0) : nullptr);
        return writer && writer->writeFromAudioSampleBuffer(pcm, 0, pcm.getNumSamples());
    };
    const auto chain = root.getChildFile("chain.wav"), other = root.getChildFile("other.wav");
    check("synthetic_exact_source_wave_and_known_generated_F0", makeWave(chain, 55) && makeWave(other, 59));
    std::vector<SampleRegionSetting> rows;
    for (int i = 0; i < 3; ++i)
    {
        SampleRegionSetting row; row.name = i == 0 ? "a" : i == 1 ? "i" : "u";
        row.materialAudioId = i < 2 ? "chain" : "other"; row.materialRegionId = "p" + juce::String(i);
        const auto from = i == 1 ? .4 : 0.; row.confidence = 1; row.provenance = "generated-pitch-mode-fixture";
        if (!applyPronunciationTiming(row, {from, from + .4, from, from, 0, false}, error)) { check("source_timing", false); return finish(); }
        if (i == 0) row.connectedNextRegionId = "p1"; rows.push_back(row);
    }
    OttoMaterialIO::Document doc; doc.audio = {{"chain", "chain.wav", {rows[0], rows[1]}}, {"other", "other.wav", {rows[2]}}};
    check("canonical_source_rows", OttoMaterialIO::saveDocument(root.getChildFile("otto.ini"), doc, error));
    ProjectData imported; TrackData track; track.id = "first-voice"; track.trackType = TrackType::hachi;
    track.pitchAlgorithm = PitchAlgorithm::world; track.nativeNsfAudio = true; ClipData score; score.id = "score"; score.durationSeconds = 1.2;
    for (int i = 0; i < 3; ++i)
    {
        NoteData n; n.id = "n" + juce::String(i); n.label = rows[static_cast<size_t>(i)].name;
        n.startSeconds = i * .4; n.durationSeconds = .4; n.midiNote = 60.25f + 3.5f * i;
        n.utauAutoPitchTransition = false; n.pitchControlPoints = {{-.04, n.midiNote - .2f}, {0, n.midiNote}, {.2, n.midiNote + .35f}, {.4, n.midiNote - .15f}};
        n.contour = {{0, 0, 0, true}, {.4, 0, 0, true}};
        n.vibratoEnabled = true; n.vibratoLengthPercent = 100; n.vibratoCycleMs = 100; n.vibratoDepthCents = 40;
        n.vibratoFadeInPercent = n.vibratoFadeOutPercent = 0; score.notes.push_back(n);
    }
    track.clips.push_back(score); imported.tracks.push_back(track);
    const auto originalHost = AudioEngine::projectTrackNotePitch(track, {});
    auto v1 = imported, v2 = imported; Modes::Report frozen, natural;
    const auto freezeSucceeded = Modes::prepare(v1, track.id, Modes::Mode::importedUtauTarget, frozen, error);
    double largestFrozenStep = 0; bool hostKnotsRetained = true;
    for (const auto& f : frozen.frozenTargets)
    {
        for (size_t i = 1; i < f.points.size(); ++i) largestFrozenStep = std::max(largestFrozenStep, f.points[i].timeSeconds - f.points[i - 1].timeSeconds);
        const auto host = std::find_if(originalHost.begin(), originalHost.end(), [&](const auto& h) { return h.noteId == f.noteId; });
        if (host == originalHost.end()) { hostKnotsRetained = false; continue; }
        for (const auto& p : host->sampledLocalCents)
            hostKnotsRetained &= std::any_of(f.points.begin(), f.points.end(), [&](const auto& q) { return std::abs(q.timeSeconds - p.timeSeconds) < 1.e-9; });
    }
    check("V1_complete_host_target_freeze", freezeSucceeded && frozen.frozenNotes == 3 && frozen.maximumFrozenErrorCents <= .02
        && largestFrozenStep <= .005 + 1.e-9 && hostKnotsRetained);
    check("V1_explicit_imported_target_bypasses_automatic_expression_budget", freezeSucceeded
        && std::all_of(v1.tracks[0].clips[0].notes.begin(), v1.tracks[0].clips[0].notes.end(),
            [](const auto& n){return n.pitchUserAuthored;}));
    log += "V1 freeze maxStep=" + juce::String(largestFrozenStep, 12) + " maxErrorCents=" + juce::String(frozen.maximumFrozenErrorCents, 9) + "\n";
    if (frozen.frozenTargets.empty()) return finish();
    const auto& originalNote = imported.tracks[0].clips[0].notes[0]; const auto& frozenNote = v1.tracks[0].clips[0].notes[0];
    const auto expected = originalNote.midiNote + originalHost[0].continuousLocalCents(.025) / 100;
    check("VBR_is_included_once_not_lost_as_raw_PB", std::abs(evaluatePitchCurve(frozenNote.pitchControlPoints, .025) - expected) < .0002
        && std::abs(expected - evaluatePitchCurve(originalNote.pitchControlPoints, .025)) > .2
        && !frozenNote.vibratoEnabled && frozenNote.nativePitchHandlesPlaced && frozenNote.pitchSupportAuthored);
    check("V2_clears_protocol_target_not_score_center", Modes::prepare(v2, track.id, Modes::Mode::sourceTrendMod100, natural, error)        && v2.tracks[0].clips[0].notes[0].pitchControlPoints.empty() && v2.tracks[0].clips[0].notes[0].contour.empty()
        && !v2.tracks[0].clips[0].notes[0].vibratoEnabled && v2.tracks[0].clips[0].notes[0].nativeSourceTrendTranspose
        && v2.tracks[0].clips[0].notes[0].midiNote == originalNote.midiNote);
    check("V2_keeps_no_author_baseline_because_it_drops_the_imported_bend",
        v2.tracks[0].clips[0].notes[0].nativeAuthorPitchBaseline.empty());
    const auto sourceFacts = [&](float centre) {
        NoteData n; n.id = "known-synthetic-F0"; n.durationSeconds = 1; n.sourceMidiCenter = n.midiNote = centre; n.sourcePitchMeasured = true;
        for (int i = 0; i <= 200; ++i) { const auto t = i * .005; n.contour.push_back({t, float(detail(t)), float(11 * std::sin(2 * juce::MathConstants<double>::pi * .7 * t)), voiced(t)}); }
        return std::vector<NoteData>{n};
    };
    const auto bindAndAttach = [&](ProjectData& data) {
        ProjectModel model; model.resetDocument(data); std::vector<ProjectModel::MaterialSourceChoice> choices;
        auto fullChain = std::make_shared<const std::vector<SampleRegionSetting>>(std::vector<SampleRegionSetting>{rows[0], rows[1]});
        auto fullOther = std::make_shared<const std::vector<SampleRegionSetting>>(std::vector<SampleRegionSetting>{rows[2]});
        for (int i = 0; i < 3; ++i) choices.push_back({"n" + juce::String(i), i < 2 ? chain : other, i < 2 ? fullChain : fullOther,
            rows[static_cast<size_t>(i)].materialAudioId, rows[static_cast<size_t>(i)].materialRegionId, rows[static_cast<size_t>(i)].name, true});
        const auto result = model.applyAutomaticMaterialSources(choices, {}, model.revisionNumber(), error, true);
        if (result.rejected || !result.changed || result.tickets.empty()) return false;
        for (const auto& ticket : result.tickets) if (!model.completeMaterialSourceAnalysis(ticket, sourceFacts(ticket.sourceFile == chain ? 55.f : 59.f), error)) return false;
        data = model.snapshot(); return true;
    };
    check("clean_pitch_analytic_frequency_response_identity_and_UV_isolation", tests::nativeMld5PitchCacheNumerics());
    {
        auto fresh = v2; fresh.tracks[0].pitchAlgorithm=PitchAlgorithm::mld5;
        const bool attached=bindAndAttach(fresh);
        const auto& notes=fresh.tracks[0].clips[0].notes;
        check("first_mld5_single_source_binding_opts_in_but_same_source_chain_does_not",attached && notes.size()==3
            && notes[0].nativeMaterialPitchVersion==0 && notes[1].nativeMaterialPitchVersion==0 && notes[2].nativeMaterialPitchVersion==1);
        if(attached && notes.size()==3 && notes[2].contour.size()>2)
        {
            // Persist a controlled pair for separate-process export tests. Only
            // the note-cache version changes; both renders use the new DSP grid.
            auto& clean=fresh.tracks[0].clips[0].notes[2];
            clean.modulation=.65f;clean.drift=.45f;
            {
                ProjectModel fixture;
                fixture.resetDocument(fresh);
                check("save_native_grid_nonidentity_v1_fixture",fresh.tracks[0].mld5UseNativeGrid && fixture.save(root.getChildFile("cache-on.hjpx"),error));
                auto control=fresh;control.tracks[0].clips[0].notes[2].nativeMaterialPitchVersion=0;
                fixture.resetDocument(std::move(control));
                check("save_native_grid_matched_v0_control",fixture.save(root.getChildFile("cache-control.hjpx"),error));
            }
            clean.modulation=0.f; clean.drift=0.f;
            clean.contour[1].hasManualTarget=true; clean.contour[1].manualTargetCents=37.f;
            auto legacy=clean; legacy.nativeMaterialPitchVersion=0; legacy.id="unmarked-legacy";
            const auto batch=renderedContourCents(clean), baseline=renderedContourCents(legacy);
            bool parity=batch[1]==37.f && baseline[1]==37.f && batch!=baseline;
            for(std::size_t i=0;i<legacy.contour.size();++i)
                parity &= baseline[i]==(legacy.contour[i].hasManualTarget?legacy.contour[i].manualTargetCents:0.f);
            fresh.tracks[0].clips[0].notes.push_back(legacy);
            ProjectModel live,cold; live.resetDocument(fresh);
            const bool loaded=cold.loadSerializedState(live.serializeState(),{},error);
            const auto back=cold.snapshot();
            check("legacy_zero_mod_hand_target_and_versioned_target_cold_roundtrip",parity && loaded && !back.tracks.empty()
                && !back.tracks[0].clips.empty() && back.tracks[0].clips[0].notes.size()==4
                && back.tracks[0].clips[0].notes[2].nativeMaterialPitchVersion==1
                && renderedContourCents(back.tracks[0].clips[0].notes[2])==batch
                && back.tracks[0].clips[0].notes[3].nativeMaterialPitchVersion==0
                && renderedContourCents(back.tracks[0].clips[0].notes[3])==baseline);
        }
    }
    // Actual failure geometry: 142.83s + a 45ms right-continuous corner.
    // The local guards all round to 142.875; subtracting the origin instead
    // yields .044999999999987494 and falsely reads the LEFT 71.142 target.
    auto shifted = imported; auto& shiftedClip = shifted.tracks[0].clips[0]; shiftedClip.startSeconds = 142.83; shiftedClip.durationSeconds = 1.025;
    auto& shiftedO = shiftedClip.notes[0]; shiftedO.label = "o"; shiftedO.durationSeconds = .225; shiftedO.midiNote = 68; shiftedO.vibratoEnabled = false;
    shiftedO.pitchControlPoints = {{-.023, 71.f, PitchCurveShape::smooth}, {.009, 72.3977272f, PitchCurveShape::smooth},
        {.045, 71.1420454f, PitchCurveShape::smooth}, {.045, 68.0056818184f, PitchCurveShape::smooth}, {.134, 68.f, PitchCurveShape::smooth}};
    shiftedClip.notes[1].startSeconds = .225; shiftedClip.notes[2].startSeconds = .625;
    Modes::Report shiftedPolicy, shiftedBeforeProof, shiftedAfterProof;
    check("large_origin_45ms_step_prepare", Modes::prepare(shifted, track.id, Modes::Mode::importedUtauTarget, shiftedPolicy, error));
    const auto originalShiftedControls = shifted.tracks[0].clips[0].notes[0].pitchControlPoints;
    auto absoluteShiftedControls = originalShiftedControls; for (auto& p : absoluteShiftedControls) p.timeSeconds += 142.83;
    const auto globalCorner = 142.83 + .045;
    check("large_origin_right_tie_and_true_absolute_left_limit", std::abs(evaluatePitchCurve(absoluteShiftedControls, globalCorner) - 68.0056818184f) * 100 <= .02
        && std::abs(evaluatePitchCurve(absoluteShiftedControls, std::nextafter(globalCorner, -std::numeric_limits<double>::infinity())) - 71.1420454f) * 100 <= .02);
    check("large_origin_before_source_verification_uses_global_ownership", Modes::verify(shifted, track.id, Modes::Mode::importedUtauTarget, shiftedPolicy, shiftedBeforeProof, error)
        && shiftedBeforeProof.maximumOutsideGlideErrorCents <= .05);
    const bool shiftedAttached = bindAndAttach(shifted);
    bool shiftedControlsUnchanged = shiftedAttached && shifted.tracks[0].clips[0].notes[0].pitchControlPoints.size() == originalShiftedControls.size();
    if (shiftedControlsUnchanged) for (size_t i = 0; i < originalShiftedControls.size(); ++i)
    { const auto& a = originalShiftedControls[i]; const auto& b = shifted.tracks[0].clips[0].notes[0].pitchControlPoints[i];
      shiftedControlsUnchanged &= a.timeSeconds == b.timeSeconds && a.targetMidi == b.targetMidi && a.shape == b.shape; }
    check("large_origin_source_attach_does_not_mutate_frozen_controls", shiftedControlsUnchanged);
    check("large_origin_after_source_verification_uses_same_global_ownership", shiftedAttached
        && Modes::verify(shifted, track.id, Modes::Mode::importedUtauTarget, shiftedPolicy, shiftedAfterProof, error)
        && shiftedAfterProof.maximumOutsideGlideErrorCents <= .05);
    auto independentShifted = shifted;
    for (auto& parent : independentShifted.tracks[0].clips) for (auto& n : parent.notes) n.nativeIndependentPitch = true;
    const auto independentLines = sharedPitchLines(independentShifted.tracks[0], independentShifted.nativeConnections);
    const auto* independentO = independentLines.memberFor("n0");
    check("follow_independent_body_keeps_absolute_step_left_and_right", independentO && independentO->line
        && std::abs(independentO->line->midiAt(globalCorner) - 68.0056818184f) * 100 <= .02
        && std::abs(independentO->line->midiAt(globalCorner - 1.e-6) - 71.1420454f) * 100 <= .02);
    log += "largeOrigin absolute=" + juce::String(globalCorner, 17) + " roundtripLocal=" + juce::String(globalCorner - 142.83, 17)
        + " exactRight=" + juce::String(evaluatePitchCurve(absoluteShiftedControls, globalCorner), 9)
        + " falseInverseValue=" + juce::String(evaluatePitchCurve(originalShiftedControls, globalCorner - 142.83), 9) + "\n";
    TrackData anchorTrack = track; anchorTrack.clips.clear();
    const auto endpointClip = [&](const juce::String& id, const juce::File& file, double start, float midi, float centre,
                                  std::vector<PitchCurveEditPoint> controls) {
        ClipData c; c.id = id + "-owner"; c.sourceFile = file; c.startSeconds = start; c.durationSeconds = c.sourceDurationSeconds = .2;
        c.sourceTimeMap = {{0, 0}, {.2, .2}};
        NoteData n; n.id = id; n.label = id; n.durationSeconds = .2; n.midiNote = midi; n.sourceMidiCenter = centre; n.sourcePitchMeasured = true;
        n.pitchControlPoints = std::move(controls); n.nativePitchHandlesPlaced = n.pitchSupportAuthored = n.materialTargetPitchLocked = true;
        n.utauAutoPitchTransition = false;
        const auto facts = sourceFacts(centre);
        for (const auto& p : facts[0].contour) if (p.timeSeconds <= .2) n.contour.push_back(p);
        c.notes = {std::move(n)}; return c;
    };
    anchorTrack.clips = {endpointClip("corner-left", chain, 142.83, 68, 55, originalShiftedControls),
        endpointClip("corner-right", other, 143.03, 72, 59, {{0, 72, PitchCurveShape::linear}, {.2, 72, PitchCurveShape::linear}})};
    NativeVirtualGroup anchorGroup; anchorGroup.id = "corner-anchor-regression"; anchorGroup.trackId = anchorTrack.id;
    anchorGroup.orderedNoteIds = {"corner-left", "corner-right"}; NativeVirtualConnectionPlan anchorGeometry;
    const bool anchorGeometryReady = planNativeVirtualConnection(anchorTrack, anchorGroup.orderedNoteIds, anchorGeometry, error);
    NativeVirtualGroup encodedAnchor;
    const std::vector<PitchCurveEditPoint> exactAnchor = {{globalCorner, 68.0056818184f, PitchCurveShape::linear}, {143.08, 72, PitchCurveShape::linear}};
    check("large_origin_corner_endpoint_reconstructs_right_owned_target", anchorGeometryReady
        && prepareNativeVirtualPitchCurve(anchorTrack, anchorGroup, anchorGeometry, exactAnchor, encodedAnchor, error));
    auto wrongAnchor = exactAnchor; wrongAnchor[0].targetMidi += 1;
    check("endpoint_MIDI_guard_not_relaxed_and_reports_exact_context", anchorGeometryReady
        && !prepareNativeVirtualPitchCurve(anchorTrack, anchorGroup, anchorGeometry, wrongAnchor, encodedAnchor, error)
        && error.contains("corner-anchor-regression") && error.contains("suppliedY=") && error.contains("reconstructedY="));
    // The incoming window can END exactly on the original right-continuous
    // step. Its inward LEFT guard is still required; otherwise the last 3ms
    // becomes an invented ramp despite all later samplers retaining corners.
    ProjectData endpointStep; auto endpointTrack = track; endpointTrack.clips.clear();
    auto windowLeft = endpointClip("window-left", other, 142.59, 71, 59, {{0, 71, PitchCurveShape::linear}, {.24, 71, PitchCurveShape::linear}});
    auto windowO = endpointClip("window-o", chain, 142.83, 68, 55, originalShiftedControls);
    const auto resizeEndpoint = [&](ClipData& c, double duration, float centre) {
        c.durationSeconds = c.sourceDurationSeconds = duration; c.sourceTimeMap = {{0, 0}, {duration, duration}}; c.notes[0].durationSeconds = duration;
        const auto facts = sourceFacts(centre); c.notes[0].contour.clear();
        for (const auto& p : facts[0].contour) if (p.timeSeconds <= duration) c.notes[0].contour.push_back(p);
        c.nativeSourcePitch = nativeSourcePitchReference(facts, [](double t) { return t; }); c.nativeSourcePitchComplete = true;
    };
    resizeEndpoint(windowLeft, .24, 59); resizeEndpoint(windowO, .225, 55);
    endpointTrack.clips = {windowLeft, windowO}; endpointStep.tracks = {endpointTrack};
    Modes::ConnectionOptions endpointOptions; endpointOptions.followImportedTarget = true; endpointOptions.glideSeconds = .09;
    Modes::Report endpointProof;
    const bool endpointConnected = Modes::connect(endpointStep, endpointTrack.id, endpointOptions, endpointProof, error);
    const auto endpointLines = overlayNativeVirtualSingleLine(endpointStep.tracks[0], sharedPitchLines(endpointStep.tracks[0], endpointStep.nativeConnections), endpointStep.nativeVirtualGroups);
    const auto* endpointBody = endpointLines.memberFor("window-o");
    check("follow_window_ending_at_step_keeps_inward_left_limit", endpointConnected && endpointBody && endpointBody->line
        && std::abs(endpointBody->line->midiAt(142.8735) - evaluatePitchCurve(absoluteShiftedControls, 142.8735)) * 100 <= .05
        && std::abs(endpointBody->line->midiAt(std::nextafter(globalCorner, -std::numeric_limits<double>::infinity())) - 71.1420454f) * 100 <= .05
        && std::abs(endpointBody->line->midiAt(globalCorner) - 68.0056818184f) * 100 <= .05);
    check("V1_source_choice_and_full_file_facts_keep_manual_frozen_target", bindAndAttach(v1)
        && !v1.tracks[0].clips[0].notes[0].pitchControlPoints.empty() && v1.tracks[0].clips[0].notes[0].sourcePitchMeasured);
    check("V2_source_choice_and_full_file_facts_keep_natural_detail", bindAndAttach(v2)
        && v2.tracks[0].clips[0].notes[0].pitchControlPoints.empty() && v2.tracks[0].clips[0].notes[0].sourcePitchMeasured);
    if (!v1.tracks[0].clips[0].notes[0].sourcePitchMeasured || !v2.tracks[0].clips[0].notes[0].sourcePitchMeasured) return finish();
    Modes::Report initialProof;
    check("V2_pointwise_raw_source_shift_and_UV_before_glide", Modes::verify(v2, track.id, Modes::Mode::sourceTrendMod100, natural, initialProof, error)
        && initialProof.checkedSourcePoints > 50 && initialProof.maximumSourceTargetErrorCents <= .05 && initialProof.voicingMismatches == 0);
    const auto rawAuthoritySHA = [](const ProjectData& data) {
        juce::MemoryOutputStream bytes;
        std::function<void(const ClipData&)> append = [&](const ClipData& c) {
            bytes.writeString(c.id); bytes.writeString(c.sourceFile.getFullPathName());
            bytes.writeDouble(c.startSeconds); bytes.writeDouble(c.durationSeconds); bytes.writeDouble(c.sourceOffsetSeconds);
            bytes.writeDouble(c.sourceDurationSeconds); bytes.writeDouble(c.audioStartSeconds);
            for (const auto& p : c.sourceTimeMap) { bytes.writeDouble(p.targetSeconds); bytes.writeDouble(p.sourceSeconds); }
            juce::ValueTree reference("RawReference"); writeNativeTrimReference(reference, c); reference.writeToStream(bytes);
            for (const auto& part : c.parts) append(part);
        };
        for (const auto& t : data.tracks) for (const auto& c : t.clips) append(c);
        return juce::SHA256(bytes.getMemoryBlock()).toHexString();
    };
    // Explicit residual modulation100 is not a silent reinterpretation of
    // legacy full-source Mod100, nor a reduction of the modulation factor.
    auto residualBeforeReplacement = imported; Modes::Report replacementResidualPolicy, replacementResidualProof;
    const bool replacementResidualReady = Modes::prepare(residualBeforeReplacement, track.id, Modes::Mode::sourceModulation100, replacementResidualPolicy, error)
        && bindAndAttach(residualBeforeReplacement);
    bool replacementFactorsRetained = replacementResidualReady;
    for (const auto& parent : residualBeforeReplacement.tracks[0].clips) for (const auto& n : parent.notes)
        replacementFactorsRetained &= n.drift == 1 && n.modulation == 1 && n.nativeSourceTrendTranspose && n.materialTargetPitchLocked;
    check("residual_policy_prepared_before_material_replacement_survives_attach", replacementFactorsRetained
        && Modes::verify(residualBeforeReplacement, track.id, Modes::Mode::sourceModulation100, replacementResidualPolicy, replacementResidualProof, error));
    auto residual = v2; const auto residualRawBefore = rawAuthoritySHA(residual);
    Modes::Report residualPolicy, residualProof;
    const bool residualPrepared = Modes::prepare(residual, track.id, Modes::Mode::sourceModulation100, residualPolicy, error);
    bool residualExact = residualPrepared, legacyUnchanged = true, factorsExact = residualPrepared;
    double residualVoicedRefreshErrorCents = 0; int residualUVPayloadRefreshes = 0;
    for (size_t ci = 0; ci < residual.tracks[0].clips.size(); ++ci)
        for (size_t ni = 0; ni < residual.tracks[0].clips[ci].notes.size(); ++ni)
        {
            const auto& n = residual.tracks[0].clips[ci].notes[ni]; const auto& old = v2.tracks[0].clips[ci].notes[ni];
            factorsExact &= n.drift == 1 && n.modulation == 1 && n.utauModulationPercent == 100
                && n.midiNote == old.midiNote && n.sourceMidiCenter == old.sourceMidiCenter;
            legacyUnchanged &= old.drift == 1 && old.modulation == 1;
            for (size_t pi = 0; pi < n.contour.size(); ++pi)
            {
                const auto& p = n.contour[pi]; const auto& before = old.contour[pi];
                residualExact &= p.timeSeconds == before.timeSeconds && p.voiced == before.voiced && !p.hasManualTarget;
                // applySourcePitch leaves UV cents at zero. The existing raw
                // reference refresh may fill those unused payloads, but they
                // remain UV and do not constitute measured voiced pitch. Raw
                // reference/clock bytes are independently checked by SHA below.
                const auto refreshed = std::max(std::abs(double(p.relativeCents) - before.relativeCents),
                    std::abs(double(p.withoutVibratoCents) - before.withoutVibratoCents));
                if (p.voiced)
                {
                    residualVoicedRefreshErrorCents = std::max(residualVoicedRefreshErrorCents, refreshed);
                    // MLD5 identity: with modulation == drift == 1 the target IS
                    // base, so the whole recorded shape (slow band included)
                    // must come through unchanged, not just the fast residual.
                    residualExact &= refreshed < .001 && std::abs(renderedPitchCents(n, p) - p.relativeCents) < .001f;
                }
                else if (refreshed != 0) ++residualUVPayloadRefreshes;
            }
        }
    log += "residual refresh voicedMaxCents=" + juce::String(residualVoicedRefreshErrorCents, 12)
        + " uvPayloadRefreshes=" + juce::String(residualUVPayloadRefreshes)
        + " rawReferenceAndClockSHAUnchanged=" + juce::String(rawAuthoritySHA(residual) == residualRawBefore ? 1 : 0) + "\n";
    check("residual_modulation100_keeps_full_modulation_and_full_source_drift", factorsExact && legacyUnchanged);
    check("residual_modulation100_preserves_source_F0_UV_centres_and_clocks", residualExact && rawAuthoritySHA(residual) == residualRawBefore);
    check("residual_modulation100_verifies_raw_minus_slow_target_not_raw_minus_centre", residualPrepared
        && Modes::verify(residual, track.id, Modes::Mode::sourceModulation100, residualPolicy, residualProof, error)
        && residualProof.checkedSourcePoints > 50 && residualProof.maximumSourceTargetErrorCents <= .05 && residualProof.voicingMismatches == 0);
    auto residualConnected = residual; Modes::ConnectionOptions residualOptions; residualOptions.requireChangingCurve = false;
    Modes::Report residualConnections, residualConnectedProof;
    const bool residualConnectionReady = Modes::connect(residualConnected, track.id, residualOptions, residualConnections, error);
    check("residual_modulation100_connected_final_target_keeps_outside_detail", residualConnectionReady
        && Modes::verify(residualConnected, track.id, Modes::Mode::sourceModulation100, residualConnections, residualConnectedProof, error)
        && residualConnectedProof.maximumSourceTargetErrorCents <= .05 && rawAuthoritySHA(residualConnected) == residualRawBefore);
    ProjectModel residualSaved; residualSaved.resetDocument(residual); const auto residualFile = root.getChildFile("explicit-residual-mod100.hjpx");
    ProjectModel residualCold; Modes::Report residualColdProof;
    check("residual_modulation100_survives_cold_save_without_factor_reset", residualSaved.save(residualFile, error)
        && residualCold.load(residualFile, error)
        && Modes::verify(residualCold.snapshot(), track.id, Modes::Mode::sourceModulation100, residualPolicy, residualColdProof, error));
    auto wrongResidual = residual; wrongResidual.tracks[0].clips[0].notes[0].drift = 0.f;
    check("residual_policy_verifier_rejects_unexplained_drift_change", !Modes::verify(wrongResidual, track.id, Modes::Mode::sourceModulation100, residualPolicy, residualProof, error));
    // The slow band is scale-able only on explicit request. It must reproduce
    // the previous residual-only behaviour exactly, and still verify.
    {
        auto flattened = v2; Modes::Report flatPolicy, flatProof; Modes::PrepareOptions flatOptions;
        flatOptions.flattenSlowDrift = true;
        bool flatExact = Modes::prepare(flattened, track.id, Modes::Mode::sourceModulation100, flatPolicy, error, flatOptions);
        for (const auto& parent : flattened.tracks[0].clips) for (const auto& n : parent.notes)
            flatExact &= n.drift == 0.f && flatPolicy.appliedSlowDrift == 0.f;
        check("explicit_flatten_slow_drift_still_removes_the_slow_band", flatExact
            && Modes::verify(flattened, track.id, Modes::Mode::sourceModulation100, flatPolicy, flatProof, error));
        // And the audible consequence: the flatten request deletes the slow
        // band while the default keeps it, on the same note data.
        bool slowDiffers = false;
        for (size_t ci = 0; ci < flattened.tracks[0].clips.size() && !slowDiffers; ++ci)
            for (size_t ni = 0; ni < flattened.tracks[0].clips[ci].notes.size() && !slowDiffers; ++ni)
            {
                const auto& a = flattened.tracks[0].clips[ci].notes[ni];
                const auto& b = residual.tracks[0].clips[ci].notes[ni];
                for (size_t pi = 0; pi < a.contour.size() && !slowDiffers; ++pi)
                    if (a.contour[pi].voiced && std::abs(a.contour[pi].withoutVibratoCents) > 5.f)
                        slowDiffers = std::abs(renderedPitchCents(a, a.contour[pi])
                            - renderedPitchCents(b, b.contour[pi])) > 5.f;
            }
        check("flatten_removes_character_the_default_preserves", slowDiffers);
    }
    // A protocol-only rest has no physical source/F0 authority. Its negative
    // PB support must not overwrite a short measured neighbour in a linked
    // native owner (the real 158.195s failure), before OR after connection.
    ProjectData restBoundary; TrackData restTrack; restTrack.id = "rest-boundary-track";
    restTrack.trackType = TrackType::hachi; restTrack.pitchAlgorithm = PitchAlgorithm::world; restTrack.compose = true;
    ClipData linkedBoundary; linkedBoundary.id = "linked-rest-boundary"; linkedBoundary.startSeconds = 158.175;
    linkedBoundary.durationSeconds = .225; linkedBoundary.nativeAudioLinked = true;
    ClipData measuredPart; measuredPart.id = "physical-short-source"; measuredPart.sourceFile = chain;
    measuredPart.durationSeconds = measuredPart.sourceDurationSeconds = .06; measuredPart.sourceOffsetSeconds = .2;
    measuredPart.sourceTimeMap = {{0, 0}, {.06, .06}}; measuredPart.nativeSourcePitchComplete = true;
    auto boundaryRaw = std::make_shared<std::vector<NativeSourcePitchPoint>>();
    for (int i = 0; i <= 200; ++i) { const auto t = i * .005; boundaryRaw->push_back({t, float(59.25 + (t - .2) * 2), float(59.25 + (t - .2) * 2), true}); }
    measuredPart.nativeSourcePitch = boundaryRaw;
    NoteData shortSung; shortSung.id = "short-measured-neighbour"; shortSung.label = "vowel"; shortSung.clipPartId = measuredPart.id;
    shortSung.durationSeconds = .06; shortSung.midiNote = 55; shortSung.sourceMidiCenter = 60; shortSung.sourcePitchMeasured = true;
    shortSung.materialTargetPitchLocked = shortSung.nativeSourceTrendTranspose = true; shortSung.drift = shortSung.modulation = 1;
    shortSung.utauAutoPitchTransition = false;
    for (int i = 0; i <= 12; ++i) { const auto t = i * .005; const auto cents = float(-75 + t * 200); shortSung.contour.push_back({t, cents, cents, true}); }
    ClipData protocolRestPart; protocolRestPart.id = "no-audio-protocol-owner"; protocolRestPart.startSeconds = .06; protocolRestPart.durationSeconds = .165;
    NoteData protocolRest; protocolRest.id = "no-audio-protocol-rest"; protocolRest.label = "br"; protocolRest.startSeconds = .06;
    protocolRest.durationSeconds = .165; protocolRest.midiNote = 64; protocolRest.clipPartId = protocolRestPart.id;
    protocolRest.pitchControlPoints = {{-.04, 55}, {.165, 55}};
    linkedBoundary.parts = {measuredPart, protocolRestPart}; linkedBoundary.notes = {shortSung, protocolRest};
    restTrack.clips = {linkedBoundary}; restBoundary.tracks = {restTrack};
    const auto restRawBefore = rawAuthoritySHA(restBoundary);
    const auto exactShortSourceRetained = [&](const ProjectData& data) {
        const auto& t = data.tracks[0]; const auto lines = overlayNativeVirtualSingleLine(t, sharedPitchLines(t, data.nativeConnections), data.nativeVirtualGroups);
        const auto* member = lines.memberFor(shortSung.id); if (!member || !member->line) return false;
        const auto own = ownPitchPoints(data.tracks[0].clips[0].notes[0]);
        for (const auto& p : own) if (p.timeSeconds >= 0 && p.timeSeconds < shortSung.durationSeconds)
            if (std::abs(member->line->midiAt(linkedBoundary.startSeconds + p.timeSeconds) - p.targetMidi) * 100 > .05) return false;
        for (const auto local : {.05975, std::nextafter(linkedBoundary.startSeconds + .06, -std::numeric_limits<double>::infinity()) - linkedBoundary.startSeconds})
            if (std::abs(member->line->midiAt(linkedBoundary.startSeconds + local) - evaluatePitchCurve(own, local)) * 100 > .05) return false;
        return true;
    };
    check("protocol_rest_negative_PB_cannot_override_raw_native_short_body", exactShortSourceRetained(restBoundary));
    const auto originalRestPB = restBoundary.tracks[0].clips[0].notes[1].pitchControlPoints;
    Modes::ConnectionOptions restOptions; restOptions.requireChangingCurve = false; Modes::Report restConnections;
    check("connecting_near_protocol_rest_retains_final_raw_source_detail", Modes::connect(restBoundary, restTrack.id, restOptions, restConnections, error)
        && exactShortSourceRetained(restBoundary) && rawAuthoritySHA(restBoundary) == restRawBefore);
    const auto& retainedRestPB = restBoundary.tracks[0].clips[0].notes[1].pitchControlPoints;
    check("protocol_rest_author_controls_are_not_deleted_or_rewritten", retainedRestPB.size() == originalRestPB.size()
        && retainedRestPB[0].timeSeconds == originalRestPB[0].timeSeconds && retainedRestPB[0].targetMidi == originalRestPB[0].targetMidi
        && retainedRestPB[1].timeSeconds == originalRestPB[1].timeSeconds && retainedRestPB[1].targetMidi == originalRestPB[1].targetMidi);
    const auto restEnvelopes = sharedPitchLines(restBoundary.tracks[0], {}, nullptr, true);
    check("protocol_rest_pitch_exclusion_does_not_change_envelope_grouping", restEnvelopes.memberFor(protocolRest.id) != nullptr);
    auto sourceLessBreath = restBoundary; sourceLessBreath.tracks[0].clips[0].notes[1].label = "custom-air-label";
    sourceLessBreath.tracks[0].clips[0].notes[1].pronunciationKind = PronunciationKind::breath;
    check("source_less_typed_breath_is_not_a_native_F0_participant", exactShortSourceRetained(sourceLessBreath));
    auto sourceLessOrdinary = restBoundary; sourceLessOrdinary.tracks[0].clips[0].notes[1].label = "ordinary-score-placeholder";
    const auto ordinaryLines = sharedPitchLines(sourceLessOrdinary.tracks[0]);
    const auto* ordinaryMember = ordinaryLines.memberFor(shortSung.id);
    check("source_less_ordinary_target_is_not_excluded_as_a_rest", ordinaryMember && ordinaryMember->line
        && ordinaryLines.memberFor(protocolRest.id) && ordinaryMember->line->midiAt(linkedBoundary.startSeconds + .02) == 55.f);
    const auto namedBrFile = root.getChildFile("br.wav");
    check("named_br_fixture_has_real_generated_audio", makeWave(namedBrFile, 59));
    auto realAudioBr = restBoundary; auto& actualBrPart = realAudioBr.tracks[0].clips[0].parts[1];
    actualBrPart.sourceFile = namedBrFile; actualBrPart.sourceDurationSeconds = .165; actualBrPart.sourceTimeMap = {{0, 0}, {.165, .165}};
    actualBrPart.nativeSourcePitch = nativeSourcePitchReference(sourceFacts(59), [](double t) { return t; }); actualBrPart.nativeSourcePitchComplete = true;
    auto& actualBrNote = realAudioBr.tracks[0].clips[0].notes[1]; actualBrNote.sourcePitchMeasured = true; actualBrNote.sourceMidiCenter = 59;
    actualBrNote.contour = {{0, 0, 0, true}, {.165, 0, 0, true}};
    const auto realBrLines = sharedPitchLines(realAudioBr.tracks[0]); const auto* realBrMember = realBrLines.memberFor(shortSung.id);
    check("real_voiced_audio_named_br_keeps_its_authored_pitch_participation", realBrMember && realBrMember->line
        && realBrLines.memberFor(protocolRest.id) && realBrMember->line->midiAt(linkedBoundary.startSeconds + .02) == 55.f);
    actualBrNote.pronunciationKind = PronunciationKind::breath;
    const auto realBreathLines = sharedPitchLines(realAudioBr.tracks[0]);
    check("real_source_audio_typed_breath_is_not_removed_by_protocol_filter", realBreathLines.memberFor(protocolRest.id) != nullptr);
    auto scoreOnly = restBoundary; const auto scoreProtocol = root.getChildFile("not-yet-bound-score.ustx");
    for (auto& part : scoreOnly.tracks[0].clips[0].parts) { part.sourceFile = scoreProtocol; part.nativeSourcePitch.reset(); }
    const auto scoreLines = sharedPitchLines(scoreOnly.tracks[0]); const auto* scoreMember = scoreLines.memberFor(shortSung.id);
    check("all_protocol_score_still_uses_original_shared_host_PB", scoreMember && scoreMember->line
        && scoreLines.memberFor(protocolRest.id) && scoreMember->line->midiAt(linkedBoundary.startSeconds + .02) == 55.f);
    const auto originalScoreHost = AudioEngine::projectTrackNotePitch(scoreOnly.tracks[0], {});
    Modes::Report pureScoreFreeze, pureScoreVerified;
    const auto pureScorePrepared = Modes::prepare(scoreOnly, restTrack.id, Modes::Mode::importedUtauTarget, pureScoreFreeze, error);
    const auto hostSung = std::find_if(originalScoreHost.begin(), originalScoreHost.end(), [&](const auto& n) { return n.noteId == shortSung.id; });
    check("all_protocol_original_UTAU_freeze_authority_is_unchanged", pureScorePrepared && hostSung != originalScoreHost.end()
        && hostSung->continuousLocalCents && std::abs(evaluatePitchCurve(scoreOnly.tracks[0].clips[0].notes[0].pitchControlPoints, .02)
            - (hostSung->midiNote + hostSung->continuousLocalCents(.02) / 100.f)) * 100 <= .02
        && Modes::verify(scoreOnly, restTrack.id, Modes::Mode::importedUtauTarget, pureScoreFreeze, pureScoreVerified, error));
    // A complete measured source can have a genuinely all-UV current domain:
    // there is no source centre to estimate, but no source evidence is missing.
    // The label/duration deliberately do not match the real release examples.
    auto withUVRelease = v2;
    ClipData uvRelease; uvRelease.id = "generic-uv-domain-owner"; uvRelease.sourceFile = chain;
    uvRelease.startSeconds = 10; uvRelease.durationSeconds = uvRelease.sourceDurationSeconds = .07;
    uvRelease.sourceOffsetSeconds = .41; uvRelease.sourceTimeMap = {{0, 0}, {.07, .07}};
    auto uvReference = std::make_shared<std::vector<NativeSourcePitchPoint>>();
    for (int i = 0; i <= 200; ++i)
    { const auto t = i * .005; uvReference->push_back({t, 55.f, 55.f, t < .4 || t > .5}); }
    uvRelease.nativeSourcePitch = uvReference; uvRelease.nativeSourcePitchComplete = true;
    NoteData release; release.id = "generic-uv-domain"; release.label = "unpitched-release-facts";
    release.durationSeconds = .07; release.midiNote = 64; release.sourceMidiCenter = -1; release.sourcePitchMeasured = true;
    release.nativeSourceTrendTranspose = release.materialTargetPitchLocked = true; release.drift = release.modulation = 1;
    release.utauAutoPitchTransition = false; release.contour = {{0, 0, 0, false}, {.035, 0, 0, false}, {.07, 0, 0, false}};
    uvRelease.notes = {release}; withUVRelease.tracks[0].clips.push_back(uvRelease);
    const auto releaseRawSHA = rawAuthoritySHA(withUVRelease); Modes::Report uvProof;
    check("Mod100_complete_UV_domain_needs_no_invented_source_centre", Modes::verify(withUVRelease, track.id,
        Modes::Mode::sourceTrendMod100, natural, uvProof, error) && uvProof.checkedSourcePoints > 50
        && uvProof.voicingMismatches == 0 && withUVRelease.tracks[0].clips.back().notes[0].sourceMidiCenter == -1
        && std::none_of(withUVRelease.tracks[0].clips.back().notes[0].contour.begin(), withUVRelease.tracks[0].clips.back().notes[0].contour.end(),
            [](const auto& p) { return p.voiced || p.hasManualTarget; }) && rawAuthoritySHA(withUVRelease) == releaseRawSHA);
    auto badRelease = withUVRelease; badRelease.tracks[0].clips.back().nativeSourcePitch.reset();
    check("UV_negative_centre_still_requires_raw_reference", !Modes::verify(badRelease, track.id,
        Modes::Mode::sourceTrendMod100, natural, uvProof, error) && error.contains("raw F0 reference"));
    badRelease = withUVRelease; badRelease.tracks[0].clips.back().nativeSourcePitch = std::make_shared<const std::vector<NativeSourcePitchPoint>>();
    check("empty_raw_reference_is_not_an_all_UV_proof", !Modes::verify(badRelease, track.id,
        Modes::Mode::sourceTrendMod100, natural, uvProof, error) && error.contains("raw F0 reference"));
    badRelease = withUVRelease; badRelease.tracks[0].clips.back().nativeSourcePitchComplete = false;
    check("incomplete_UV_reference_does_not_waive_missing_centre", !Modes::verify(badRelease, track.id,
        Modes::Mode::sourceTrendMod100, natural, uvProof, error) && error.contains("verified fully unvoiced"));
    badRelease = withUVRelease; badRelease.tracks[0].clips.back().nativeSourcePitchPending = true;
    check("pending_UV_reference_does_not_waive_missing_centre", !Modes::verify(badRelease, track.id,
        Modes::Mode::sourceTrendMod100, natural, uvProof, error) && error.contains("verified fully unvoiced"));
    badRelease = withUVRelease; badRelease.tracks[0].clips.back().materialSourceAnalysisPending = true;
    check("pending_material_analysis_is_not_an_all_UV_proof", !Modes::verify(badRelease, track.id,
        Modes::Mode::sourceTrendMod100, natural, uvProof, error) && error.contains("verified fully unvoiced"));
    badRelease = withUVRelease; badRelease.tracks[0].clips.back().notes[0].contour.clear();
    check("missing_contour_is_not_an_all_UV_proof", !Modes::verify(badRelease, track.id,
        Modes::Mode::sourceTrendMod100, natural, uvProof, error) && error.contains("verified fully unvoiced"));
    badRelease = withUVRelease; auto hiddenVoiced = std::make_shared<std::vector<NativeSourcePitchPoint>>(*uvReference);
    for (auto& p : *hiddenVoiced) if (std::abs(p.sourceSeconds - .435) < 1.e-8) p.voiced = true;
    badRelease.tracks[0].clips.back().nativeSourcePitch = hiddenVoiced;
    check("voiced_raw_between_sparse_UV_contour_knots_still_requires_centre", !Modes::verify(badRelease, track.id,
        Modes::Mode::sourceTrendMod100, natural, uvProof, error) && error.contains("verified fully unvoiced"));
    badRelease = withUVRelease; badRelease.tracks[0].clips.back().notes[0].contour[1].voiced = true;
    check("false_voiced_contour_cannot_use_all_UV_domain_exception", !Modes::verify(badRelease, track.id,
        Modes::Mode::sourceTrendMod100, natural, uvProof, error) && error.contains("verified fully unvoiced"));
    badRelease = withUVRelease; auto shortReference = std::make_shared<std::vector<NativeSourcePitchPoint>>(*uvReference);
    std::erase_if(*shortReference, [](const auto& p) { return p.sourceSeconds > .45; });
    badRelease.tracks[0].clips.back().nativeSourcePitch = shortReference;
    check("UV_reference_must_cover_entire_current_source_domain", !Modes::verify(badRelease, track.id,
        Modes::Mode::sourceTrendMod100, natural, uvProof, error) && error.contains("verified fully unvoiced"));
    badRelease = withUVRelease;
    badRelease.tracks[0].clips.back().nativeSourcePitch = std::make_shared<const std::vector<NativeSourcePitchPoint>>(
        std::vector<NativeSourcePitchPoint>{{0, 55, 55, false}, {1, 55, 55, false}});
    check("UV_domain_requires_actual_reference_samples_not_only_distant_brackets", !Modes::verify(badRelease, track.id,
        Modes::Mode::sourceTrendMod100, natural, uvProof, error) && error.contains("verified fully unvoiced") && error.contains("rawSamples=0"));
    badRelease = withUVRelease; badRelease.tracks[0].clips.back().notes[0].startSeconds = .1;
    check("UV_domain_outside_real_owner_support_is_not_evidence", !Modes::verify(badRelease, track.id,
        Modes::Mode::sourceTrendMod100, natural, uvProof, error) && error.contains("verified fully unvoiced"));
    badRelease = withUVRelease; badRelease.tracks[0].clips = {uvRelease};
    check("an_all_UV_project_cannot_replace_required_pitched_mode_checks", !Modes::verify(badRelease, track.id,
        Modes::Mode::sourceTrendMod100, natural, uvProof, error) && error.contains("No outside-glide pitched samples"));
    badRelease = withUVRelease; badRelease.tracks[0].clips.back().notes[0].nativeUnpitched = true;
    badRelease.tracks[0].clips.back().nativeSourcePitch.reset();
    check("explicit_nativeUnpitched_barrier_keeps_existing_semantics", Modes::verify(badRelease, track.id,
        Modes::Mode::sourceTrendMod100, natural, uvProof, error) && uvProof.checkedSourcePoints > 50);
    auto legacyDerived = v1; const auto rawBeforeRepair = rawAuthoritySHA(legacyDerived);
    for (auto& p : legacyDerived.tracks[0].clips[0].notes[0].contour) if (std::abs(p.timeSeconds - .105) < 1.e-8)
    { p.relativeCents = p.withoutVibratoCents = 0; p.hasManualTarget = true; p.voiced = true; }
    Modes::Report repairedPolicy, repairedProof;
    check("Mod100_rebuilds_legacy_manual_derived_knots_from_raw_reference", Modes::prepare(legacyDerived, track.id, Modes::Mode::sourceTrendMod100, repairedPolicy, error)
        && Modes::verify(legacyDerived, track.id, Modes::Mode::sourceTrendMod100, repairedPolicy, repairedProof, error)
        && repairedProof.maximumSourceTargetErrorCents <= .05 && repairedProof.voicingMismatches == 0
        && rawAuthoritySHA(legacyDerived) == rawBeforeRepair
        && legacyDerived.tracks[0].clips[0].notes[0].sourceMidiCenter == v1.tracks[0].clips[0].notes[0].sourceMidiCenter);
    check("legacy_target_placeholder_is_not_kept_as_zero_source_residual", std::any_of(legacyDerived.tracks[0].clips[0].notes[0].contour.begin(),
        legacyDerived.tracks[0].clips[0].notes[0].contour.end(), [](const auto& p) { return std::abs(p.timeSeconds - .105) < 1.e-8 && std::abs(p.relativeCents) > .1; }));
    auto derivedKnotFixture = v2; Modes::Report derivedKnotPolicy;
    check("derived_UV_fixture_starts_from_true_full_file_reference", Modes::prepare(derivedKnotFixture, track.id, Modes::Mode::sourceTrendMod100, derivedKnotPolicy, error));
    const auto rawBeforeKnotEdit = rawAuthoritySHA(derivedKnotFixture);
    const auto knotTime = .135 - 1.e-10; auto knotTarget = ownPitchPoints(derivedKnotFixture.tracks[0].clips[0].notes[0]);
    knotTarget.push_back({knotTime, evaluatePitchCurve(knotTarget, knotTime), PitchCurveShape::linear});
    ProjectModel knotEdit; knotEdit.resetDocument(derivedKnotFixture);
    check("existing_pitch_setter_unions_a_target_only_knot", knotEdit.setNotePitchCurve("n0", std::move(knotTarget), true, true));
    derivedKnotFixture = knotEdit.snapshot(); Modes::Report badKnotProof;
    check("target_only_UV_interpolation_mismatch_is_detected_not_exempted", !Modes::verify(derivedKnotFixture, track.id, Modes::Mode::sourceTrendMod100, derivedKnotPolicy, badKnotProof, error)
        && error.contains("Source voicing changed") && error.contains("source=") && error.contains("contour/raw="));
    Modes::Report knotConnection, correctedKnotProof; Modes::ConnectionOptions knotOptions;
    check("post_edit_derived_voicing_refresh_preserves_targets_and_raw_vector", Modes::connect(derivedKnotFixture, track.id, knotOptions, knotConnection, error)
        && Modes::verify(derivedKnotFixture, track.id, Modes::Mode::sourceTrendMod100, knotConnection, correctedKnotProof, error)
        && correctedKnotProof.voicingMismatches == 0 && rawAuthoritySHA(derivedKnotFixture) == rawBeforeKnotEdit);
    const auto factualCopy = v2; const auto rawBeforeReapply = rawAuthoritySHA(v2);
    Modes::Report repeated;
    check("reapply_Mod100_does_not_clear_measured_F0", Modes::prepare(v2, track.id, Modes::Mode::sourceTrendMod100, repeated, error)
        && repeated.measuredContoursRetained == 3 && v2.tracks[0].clips[0].notes[0].contour.size() == factualCopy.tracks[0].clips[0].notes[0].contour.size()
        && rawAuthoritySHA(v2) == rawBeforeReapply);
    const auto factsPreserved = [](const ProjectData& before, const ProjectData& after) {
        for (const auto& t : before.tracks) for (const auto& c : t.clips) for (const auto& old : c.notes)
        {
            const NoteData* live = nullptr;
            for (const auto& at : after.tracks) for (const auto& ac : at.clips) for (const auto& an : ac.notes) if (an.id == old.id) live = &an;
            if (!live || live->sourceMidiCenter != old.sourceMidiCenter || live->midiNote != old.midiNote) return false;
            for (const auto& p : old.contour)
            {
                const auto found = std::find_if(live->contour.begin(), live->contour.end(), [&](const auto& n) { return n.timeSeconds == p.timeSeconds; });
                if (found == live->contour.end() || found->relativeCents != p.relativeCents || found->withoutVibratoCents != p.withoutVibratoCents || found->voiced != p.voiced) return false;
            }
        }
        return true;
    };
    const auto dumpSource = [&](const char* tag, const ProjectData& data) {
        for (const auto& t : data.tracks) for (const auto& c : t.clips) for (const auto& n : c.notes)
        {
            NativeVirtualMember member; juce::String why; const auto physical = resolveNativeVirtualMember(t, n.id, member, why);
            int voicedPoints = 0, eligibleVoicedPairs = 0; double minimumContourStep = 1.e9;
            for (const auto& p : n.contour) voicedPoints += p.voiced ? 1 : 0;
            for (size_t i = 1; i < n.contour.size(); ++i)
            { const auto step = n.contour[i].timeSeconds - n.contour[i - 1].timeSeconds; minimumContourStep = std::min(minimumContourStep, step);
              eligibleVoicedPairs += n.contour[i].voiced && n.contour[i - 1].voiced && step >= .001 && step <= .030 ? 1 : 0; }
            log += juce::String(tag) + " source note=" + n.id + " owner=" + n.clipPartId + " centre=" + juce::String(n.sourceMidiCenter, 6)
                + " measured=" + juce::String(n.sourcePitchMeasured ? 1 : 0) + " contour=" + juce::String(int(n.contour.size()))
                + " voiced=" + juce::String(voicedPoints) + " eligibleStablePairs=" + juce::String(eligibleVoicedPairs)
                + " minContourStep=" + juce::String(minimumContourStep, 17) + " controls=" + juce::String(int(n.pitchControlPoints.size()))
                + " physical=" + juce::String(physical ? 1 : 0) + " target=" + juce::String(member.from, 9) + "," + juce::String(member.to, 9)
                + " source=" + juce::String(member.sourceFromSeconds, 9) + "," + juce::String(member.sourceToSeconds, 9) + " issue=" + why + "\n";
        }
    };
    const auto dumpConnections = [&](const char* tag, const Modes::Report& r) {
        log += juce::String(tag) + " attempted=" + juce::String(r.attemptedPairs) + " samePairs=" + juce::String(r.sameSourcePairs)
            + " virtualPairs=" + juce::String(r.virtualPairs) + " active=" + juce::String(r.activeCurves)
            + " changing=" + juce::String(r.changingCurves) + " sameCurves=" + juce::String(r.sameSourceCurves) + " virtualCurves=" + juce::String(r.virtualCurves) + "\n";
        for (const auto& warning : r.warnings) log += juce::String(tag) + " warning=" + warning + "\n";
        for (const auto& p : r.curves) log += juce::String(tag) + " curve=" + p.id + " " + p.leftNoteId + "->" + p.rightNoteId
            + " virtual=" + juce::String(p.virtualConnection ? 1 : 0) + " active=" + juce::String(p.active ? 1 : 0)
            + " window=" + juce::String(p.fromSeconds, 9) + "," + juce::String(p.toSeconds, 9)
            + " samples=" + juce::String(p.sampledPoints) + " rangeCents=" + juce::String(p.pitchRangeCents, 6)
            + " deltaCents=" + juce::String(p.maximumOverlayDeltaCents, 6) + " issue=" + p.issue + "\n";
    };
    const auto before1 = v1, before2 = v2; Modes::ConnectionOptions options; Modes::Report connection1, connection2;
    auto followOptions = options; followOptions.followImportedTarget = true;
    dumpSource("V1-before", v1); dumpSource("V2-before", v2);
    const bool connected1 = Modes::connect(v1, track.id, followOptions, connection1, error); dumpConnections("V1", connection1);
    check("V1_same_source_local_and_real_virtual_glides", connected1
        && connection1.sameSourceCurves >= 1 && connection1.virtualCurves >= 1 && connection1.changingCurves >= 2);
    // Amplitude is a NEW generated deviation, never a raw F0/clock operation.
    auto zeroData=before2;const auto zeroRaw=rawAuthoritySHA(zeroData);
    ProjectModel zeroFingerprint;zeroFingerprint.resetDocument(zeroData);const auto zeroBefore=zeroFingerprint.contentFingerprint();
    Modes::ConnectionOptions zeroOptions=options;zeroOptions.glideAmplitude=0;Modes::Report zeroReport;
    check("amplitude_zero_honors_requireChangingCurve_atomically",!Modes::connect(zeroData,track.id,zeroOptions,zeroReport,error)
        &&error.contains("requireChangingCurve")&&zeroReport.activeCurves==0&&rawAuthoritySHA(zeroData)==zeroRaw);
    zeroOptions.requireChangingCurve=false;
    check("amplitude_zero_explicit_noop_success_without_overlays",Modes::connect(zeroData,track.id,zeroOptions,zeroReport,error)
        &&zeroReport.curves.empty()&&zeroReport.activeCurves==0&&zeroData.nativeVirtualGroups.size()==before2.nativeVirtualGroups.size());
    ProjectModel zeroAfter;zeroAfter.resetDocument(zeroData);
    check("amplitude_zero_preserves_entire_project_bytes",zeroAfter.contentFingerprint()==zeroBefore);
    const auto zeroRevision=zeroFingerprint.revisionNumber();
    check("Model_amplitude_zero_noop_does_not_add_revision_or_undo",Modes::connect(zeroFingerprint,track.id,zeroOptions,zeroReport,error)
        &&zeroFingerprint.revisionNumber()==zeroRevision&&zeroFingerprint.contentFingerprint()==zeroBefore&&!zeroFingerprint.canUndo());
    bool invalidScales=true;
    for(const auto scale:{-.1,1.1,std::numeric_limits<double>::quiet_NaN(),std::numeric_limits<double>::infinity()})
    {
        auto rejected=before2;auto badOptions=options;badOptions.glideAmplitude=scale;Modes::Report rejectedReport;
        invalidScales&=!Modes::connect(rejected,track.id,badOptions,rejectedReport,error)&&rawAuthoritySHA(rejected)==zeroRaw;
        error.clear();
    }
    check("generated_amplitude_rejects_nonfinite_and_out_of_range",invalidScales);
    const bool connected2 = Modes::connect(v2, track.id, options, connection2, error); dumpConnections("V2", connection2);
    auto halfData=before2;auto halfOptions=options;halfOptions.glideAmplitude=.5;Modes::Report halfReport;
    const auto halfConnected=Modes::connect(halfData,track.id,halfOptions,halfReport,error);dumpConnections("V2-half",halfReport);
    bool monotonic=connected2&&halfConnected&&halfReport.sameSourceCurves>0&&halfReport.virtualCurves>0;double maximumAffineError=0;
    for(const auto& c:halfReport.curves)if(c.active)
    {
        const auto full=std::find_if(connection2.curves.begin(),connection2.curves.end(),[&](const auto& p){return p.active&&p.leftNoteId==c.leftNoteId&&p.rightNoteId==c.rightNoteId;});
        const Modes::FrozenTarget* left=nullptr;const Modes::FrozenTarget* right=nullptr;
        for(const auto& base:halfReport.frozenTargets){if(base.noteId==c.leftNoteId)left=&base;if(base.noteId==c.rightNoteId)right=&base;}
        if(full==connection2.curves.end()||!left||!right){monotonic=false;continue;}
        monotonic&=std::abs(full->fromSeconds-c.fromSeconds)<1.e-8&&std::abs(full->toSeconds-c.toSeconds)<1.e-8;
        for(int i=0;i<=400;++i)
        {
            const auto t=c.fromSeconds+(c.toSeconds-c.fromSeconds)*i/400.;const auto& base=t<right->absoluteStartSeconds?*left:*right;
            auto absoluteBase=base.points;for(auto& p:absoluteBase)p.timeSeconds+=base.absoluteStartSeconds;
            const auto original=evaluatePitchCurve(absoluteBase,t),one=evaluatePitchCurve(full->points,t),mid=evaluatePitchCurve(c.points,t);
            maximumAffineError=std::max(maximumAffineError,double(std::abs(mid-(original+one)*.5f)));
            monotonic&=std::abs(mid-original)<=std::abs(one-original)+.0005f;
        }
    }
    check("same_and_cross_source_scale_half_exact_deviation_monotonic",monotonic&&maximumAffineError<.0005);
    log+="amplitude_half_max_affine_error_cents="+juce::String(maximumAffineError*100,9)+"\n";
    check("positive_scales_preserve_source_F0_clock_bytes_and_UV",halfConnected&&rawAuthoritySHA(halfData)==zeroRaw
        &&rawAuthoritySHA(v2)==zeroRaw&&factsPreserved(before2,halfData)&&factsPreserved(before2,v2));
    // The persisted same-source note controls, not merely the report's proposal,
    // must remain the exact generated cubic at quarter/interior coordinates.
    bool sameSourceExact=connected2;
    for(const auto& c:connection2.curves)if(c.active&&!c.virtualConnection)for(int i=1;i<400;++i)
    {
        const auto t=c.fromSeconds+(c.toSeconds-c.fromSeconds)*i/400.;
        const NoteData* owner=nullptr;double origin=0;
        for(const auto& parent:v2.tracks[0].clips)for(const auto& n:parent.notes)
            if((n.id==c.leftNoteId||n.id==c.rightNoteId)&&t>=parent.startSeconds+n.startSeconds&&t<parent.startSeconds+n.startSeconds+n.durationSeconds)
            {owner=&n;origin=parent.startSeconds+n.startSeconds;}
        if(!owner){sameSourceExact=false;continue;}auto absolute=ownPitchPoints(*owner);for(auto& p:absolute)p.timeSeconds+=origin;
        sameSourceExact&=std::abs(evaluatePitchCurve(absolute,t)-evaluatePitchCurve(c.points,t))<.0005f;
    }
    check("same_source_persisted_controls_do_not_flatten_exact_generated_cubic",sameSourceExact);
    check("V2_same_source_local_and_real_virtual_glides", connected2
        && connection2.sameSourceCurves >= 1 && connection2.virtualCurves >= 1 && connection2.changingCurves >= 2);
    dumpSource("V1-after", v1); dumpSource("V2-after", v2);
    check("both_modes_keep_every_acoustic_tuple_and_score_center", factsPreserved(before1, v1) && factsPreserved(before2, v2));
    bool unchangedImportedControls = true;
    for (const auto& t : before1.tracks) for (const auto& c : t.clips) for (const auto& n : c.notes)
        for (const auto& at : v1.tracks) for (const auto& ac : at.clips) for (const auto& an : ac.notes) if (an.id == n.id)
        {
            unchangedImportedControls &= n.pitchControlPoints.size() == an.pitchControlPoints.size();
            for (size_t i = 0; unchangedImportedControls && i < n.pitchControlPoints.size(); ++i)
                unchangedImportedControls &= n.pitchControlPoints[i].timeSeconds == an.pitchControlPoints[i].timeSeconds
                    && n.pitchControlPoints[i].targetMidi == an.pitchControlPoints[i].targetMidi
                    && n.pitchControlPoints[i].shape == an.pitchControlPoints[i].shape;
        }
    check("V1_follow_strategy_does_not_recompose_original_target", connection1.followImportedTarget && unchangedImportedControls);
    check("same_source_does_not_persist_external_legacy_graph_edge", v1.nativeConnections.empty() && v2.nativeConnections.empty()
        && !v1.nativeVirtualGroups.empty() && !v2.nativeVirtualGroups.empty());
    const auto probeSingleTarget = [&](const ProjectData& data, double local, float& actual, bool& exactCorner) {
        const auto& t = data.tracks[0]; const ClipData* parent = nullptr; const NoteData* note = nullptr;
        for (const auto& c : t.clips) for (const auto& n : c.notes) if (n.id == "n2") { parent = &c; note = &n; }
        if (!parent || !note) return false;
        const auto time = parent->startSeconds + note->startSeconds + local;
        const auto lines = overlayNativeVirtualSingleLine(t, sharedPitchLines(t, data.nativeConnections), data.nativeVirtualGroups);
        const auto* member = lines.memberFor(note->id); if (!member || !member->line || !member->virtualSinglePitch) return false;
        actual = member->line->midiAt(time); exactCorner = false;
        for (const auto& piece : member->line->pieces) for (const auto& p : piece.points) exactCorner |= p.timeSeconds == time;
        return true;
    };
    float atUtauStep = 0, atRawCorner = 0; bool hasUtauCorner = false, hasRawCorner = false;
    check("801_grid_must_keep_exact_original_UTAU_step", probeSingleTarget(v1, 0, atUtauStep, hasUtauCorner)
        && hasUtauCorner && std::abs(atUtauStep - 67.25f) * 100 <= .05f);
    const auto& rawNote = v2.tracks[0].clips[0].notes[2];
    const auto expectedRawCorner = evaluatePitchCurve(ownPitchPoints(rawNote), .135);
    check("off_grid_raw_UV_corner_is_an_actual_target_knot", probeSingleTarget(v2, .135, atRawCorner, hasRawCorner)
        && hasRawCorner && std::abs(atRawCorner - expectedRawCorner) * 100 <= .05f);
    log += "critical actual step=" + juce::String(atUtauStep, 9) + " rawCorner=" + juce::String(atRawCorner, 9)
        + " expectedRaw=" + juce::String(expectedRawCorner, 9) + "\n";
    // Reject excess critical corners explicitly, never return a truncated line.
    auto oversized = v2.tracks[0];
    for (auto& c : oversized.clips) for (auto& n : c.notes) if (n.id == "n2")
    { n.pitchControlPoints.clear(); for (int i = 0; i <= 70000; ++i) n.pitchControlPoints.push_back({n.durationSeconds * i / 70000., n.midiNote, PitchCurveShape::linear}); }
    bool budgetRefused = false;
    for (const auto& group : v2.nativeVirtualGroups)
    {
        NativeVirtualConnectionPlan geometry;
        if (resolveNativeVirtualGroup(oversized, group, geometry, error))
        {
            const auto rejected = nativeVirtualContinuityCurves(oversized, group.id, geometry, sharedPitchLines(oversized));
            budgetRefused |= rejected.size() == 1 && !rejected[0].active && rejected[0].points.empty() && rejected[0].issue.isNotEmpty();
        }
    }
    check("critical_corner_budget_refuses_without_silent_loss", budgetRefused);
    Modes::Report proof1, proof2;
    check("V1_complete_original_host_target_including_connection_windows", Modes::verify(v1, track.id, Modes::Mode::importedUtauTarget, connection1, proof1, error)
        && proof1.checkedFrozenPoints > 20 && proof1.maximumOutsideGlideErrorCents <= .05);
    check("V2_Mod100_amplitude_UV_unchanged_outside_local_windows", Modes::verify(v2, track.id, Modes::Mode::sourceTrendMod100, connection2, proof2, error)
        && proof2.checkedSourcePoints > 20 && proof2.maximumSourceTargetErrorCents <= .05 && proof2.voicingMismatches == 0);
    bool actuallyChanged = false;
    for (const auto& p : connection1.curves) actuallyChanged |= p.active && p.sampledPoints > 2 && p.maximumOverlayDeltaCents > 1;
    for (const auto& p : connection2.curves) actuallyChanged |= p.active && p.sampledPoints > 2 && p.maximumOverlayDeltaCents > 1;
    check("resolved_sample_changes_not_only_auto_flags", actuallyChanged);
    ProjectData renderProjection; std::vector<NativeVirtualRenderGroup> groups;
    check("real_virtual_render_projection_accepts_both", prepareNativeVirtualRender(v1, renderProjection, groups, error)
        && prepareNativeVirtualRender(v2, renderProjection, groups, error));
    ProjectModel saved1, saved2, cold1, cold2; saved1.resetDocument(v1); saved2.resetDocument(v2);
    check("both_modes_save_cold_reopen", saved1.save(root.getChildFile("V1.hjpx"), error) && saved2.save(root.getChildFile("V2.hjpx"), error)
        && cold1.load(root.getChildFile("V1.hjpx"), error) && cold2.load(root.getChildFile("V2.hjpx"), error));
    check("cold_V1_host_and_V2_source_checks_still_hold", Modes::verify(cold1.snapshot(), track.id, Modes::Mode::importedUtauTarget, connection1, proof1, error)
        && Modes::verify(cold2.snapshot(), track.id, Modes::Mode::sourceTrendMod100, connection2, proof2, error));
    const auto sourceStage = root.getChildFile("source-complete-stage.hjpx"); ProjectModel stageModel; stageModel.resetDocument(before1);
    check("replay_stage_contains_source_facts_and_frozen_target", stageModel.save(sourceStage, error));
    const auto stageSHA = juce::SHA256(sourceStage).toHexString(); Modes::Report replay1, replay2;
    check("offline_replay_V1_uses_same_frozen_sources_and_cold_validates", Modes::replayFile(sourceStage, Modes::Mode::importedUtauTarget,
        root.getChildFile("replayed-V1.hjpx"), replay1, error) && replay1.followImportedTarget && replay1.virtualCurves > 0);
    check("offline_replay_V2_reuses_raw_F0_without_reselection_or_NN", Modes::replayFile(sourceStage, Modes::Mode::sourceTrendMod100,
        root.getChildFile("replayed-V2.hjpx"), replay2, error) && !replay2.followImportedTarget
        && replay2.checkedSourcePoints>20 && replay2.maximumSourceTargetErrorCents<=.05 && replay2.voicingMismatches==0
        // No wide early fallback merely to manufacture an active curve: this
        // fixture's post-refresh late anchor may have insufficient voiced support.
        && (replay2.virtualCurves>0||replay2.warnings.joinIntoString("\n").contains("no ordinary current-target body anchor")));
    check("offline_replay_never_rewrites_input_stage", juce::SHA256(sourceStage).toHexString() == stageSHA
        && !Modes::replayFile(sourceStage, Modes::Mode::importedUtauTarget, sourceStage, replay1, error)
        && juce::SHA256(sourceStage).toHexString() == stageSHA);
    auto invalidStageData = before1; invalidStageData.tracks[0].clips[0].notes[0].pitchControlPoints.clear();
    ProjectModel invalidStage; invalidStage.resetDocument(invalidStageData); const auto invalidStageFile = root.getChildFile("invalid-replay-stage.hjpx");
    const auto refusedFinal = root.getChildFile("must-not-publish-invalid.hjpx");
    check("invalid_replay_is_not_published_as_a_final_file", invalidStage.save(invalidStageFile, error)
        && !Modes::replayFile(invalidStageFile, Modes::Mode::importedUtauTarget, refusedFinal, replay1, error) && !refusedFinal.exists());
    auto invalid = imported; const auto firstLabel = invalid.tracks[0].clips[0].notes[0].label;
    Modes::ConnectionOptions bad; bad.glideSeconds = std::numeric_limits<double>::quiet_NaN(); Modes::Report rejected;
    check("failed_connection_leaves_owned_input_unchanged", !Modes::connect(invalid, track.id, bad, rejected, error)
        && invalid.tracks[0].clips[0].notes[0].label == firstLabel && invalid.nativeVirtualGroups.empty());
    // Real failure shape from tt11: a continuous ordinary pair's requested
    // quarter-body pitch window slightly overlaps the NEXT typed VC carrier.
    // These are self-owned signal/geometry fixtures, not phonetic quality claims.
    auto carrierCase=imported;auto& carrierScore=carrierCase.tracks[0].clips[0];const double shortD=5./29.;carrierScore.startSeconds=.2;
    for(std::size_t i=0;i<carrierScore.notes.size();++i)
    {
        auto& n=carrierScore.notes[i];n.startSeconds=i*shortD;n.durationSeconds=shortD;n.vibratoEnabled=false;
        n.pitchControlPoints={{0,n.midiNote},{shortD,n.midiNote+.15f}};n.contour={{0,0,0,true},{shortD,0,0,true}};
    }
    carrierScore.durationSeconds=3*shortD;Modes::Report carrierPolicy;
    const bool carrierPrepared=Modes::prepare(carrierCase,track.id,Modes::Mode::importedUtauTarget,carrierPolicy,error)&&bindAndAttach(carrierCase);
    check("typed_carrier_regression_has_real_source_facts_and_frozen_target",carrierPrepared);
    if(carrierPrepared)
    {
        ClipData carrier;carrier.id="typed-carrier-owner";carrier.sourceFile=other;carrier.sourceOffsetSeconds=.45;
        carrier.durationSeconds=carrier.sourceDurationSeconds=.8*shortD;carrier.startSeconds=.2+2*shortD-carrier.durationSeconds;
        carrier.sourceTimeMap={{0,0},{carrier.durationSeconds,carrier.sourceDurationSeconds}};
        NoteData vc;vc.id="typed-carrier";vc.label="i_nextC";vc.durationSeconds=carrier.durationSeconds;
        vc.pronunciationKind=PronunciationKind::transition;vc.nativeTransition=NativeTransitionShape{1,.52,"explicit-fixture-C-onset"};
        vc.nativeSourceStartSeconds=vc.materialSourceStartSeconds=.45;vc.nativeSourceEndSeconds=vc.materialSourceEndSeconds=.45+carrier.sourceDurationSeconds;
        vc.materialAudioId="typed-fixture";vc.materialRegionId="vc-fixture";vc.midiNote=95;carrier.notes={vc};carrierCase.tracks[0].clips.push_back(carrier);
        ProjectModel routed;routed.resetDocument(carrierCase);
        const bool route=routed.setNativeVirtualConnectionForNotes({"n1",vc.id,"n2"},true,false,error,.1,true,nullptr,true);carrierCase=routed.snapshot();
        check("typed_carrier_regression_retains_mandatory_three_member_source_route",route&&carrierCase.nativeVirtualGroups.size()==1);
        auto withThird=carrierCase;
        ClipData third;third.id="genuine-third-owner";third.sourceFile=other;third.startSeconds=.2+shortD+.01;third.durationSeconds=third.sourceDurationSeconds=.02;
        third.sourceTimeMap={{0,0},{.02,.02}};NoteData voice;voice.id="genuine-third-voice";voice.label="independent_voice";voice.durationSeconds=.02;
        voice.midiNote=90;voice.pitchControlPoints={{0,90},{.02,90}};voice.contour={{0,0,0,true},{.02,0,0,true}};third.notes={voice};withThird.tracks[0].clips.push_back(third);
        // Exercise the SAME pitch-only shadow as composeSameSourceGlide, not
        // the outer graph-entry dispatcher (n1 already belongs to a mandatory
        // source route there). Retain the genuine ordinary voice and its owner.
        auto pitchOnlyThird=withThird;pitchOnlyThird.nativeConnections.clear();pitchOnlyThird.nativeVirtualGroups.clear();
        for(auto& t:pitchOnlyThird.tracks)for(auto& p:t.clips)
            std::erase_if(p.notes,[](const auto& n){return n.pronunciationKind==PronunciationKind::transition;});
        bool independentThird=false;for(const auto& t:pitchOnlyThird.tracks)for(const auto& p:t.clips)for(const auto& n:p.notes)
            if(n.id==voice.id)independentThird=p.id==third.id&&p.sourceFile==other&&p.sourceFile!=chain
                &&n.pronunciationKind==PronunciationKind::normal&&n.pitchControlPoints.size()==2&&n.pitchControlPoints.front().targetMidi==90;
        check("negative_pitch_shadow_keeps_genuine_independent_ordinary_voice",independentThird);
        ProjectModel strict;strict.resetDocument(pitchOnlyThird);const auto unchanged=strict.contentFingerprint();
        const bool thirdRefused=!strict.setNotesPortamento({"n0","n1"},true,error,.1);
        log+="genuine_third_actual_Model_refusal="+error+"\n";
        check("genuine_overlapping_ordinary_voice_still_rejects_Model_pitch_window",thirdRefused
            &&error=="An overlapping third voice makes this bridge window ambiguous"&&strict.contentFingerprint()==unchanged&&!strict.canUndo());
        Modes::ConnectionOptions optional;optional.followImportedTarget=true;optional.requireChangingCurve=false;
        Modes::Report connectedCarrier,carrierVerified;const auto beforeCarrier=carrierCase;
        const bool connected=Modes::connect(carrierCase,track.id,optional,connectedCarrier,error);
        bool capped=false;for(const auto& c:connectedCarrier.curves)if(c.active&&!c.virtualConnection&&c.leftNoteId=="n0"&&c.rightNoteId=="n1")
            capped=c.toSeconds<=carrier.startSeconds+1.e-8&&c.toSeconds-c.fromSeconds>=.001;
        check("typed_VC_not_third_pitch_and_window_rebudgets_before_its_support",connected&&capped&&connectedCarrier.warnings.joinIntoString(" ").contains("Rebudgeted OPTIONAL"));
        check("optional_pitch_keeps_mandatory_carrier_group_score_and_audio",connected&&carrierCase.nativeVirtualGroups.size()==beforeCarrier.nativeVirtualGroups.size()
            &&carrierCase.nativeVirtualGroups.front().id==beforeCarrier.nativeVirtualGroups.front().id
            &&carrierCase.nativeVirtualGroups.front().orderedNoteIds==beforeCarrier.nativeVirtualGroups.front().orderedNoteIds
            &&carrierCase.tracks[0].clips.back().id==carrier.id&&carrierCase.tracks[0].clips.back().startSeconds==carrier.startSeconds
            &&carrierCase.tracks[0].clips.back().durationSeconds==carrier.durationSeconds);
        check("typed_carrier_glide_retains_original_PB_everywhere",connected&&Modes::verify(carrierCase,track.id,Modes::Mode::importedUtauTarget,connectedCarrier,carrierVerified,error)
            &&carrierVerified.maximumOutsideGlideErrorCents<=.05);
        ProjectModel carrierSaved,carrierCold;carrierSaved.resetDocument(carrierCase);const auto carrierFile=root.getChildFile("typed-carrier-glide.hjpx");
        check("typed_carrier_glide_cold_keeps_route_and_frozen_target",connected&&carrierSaved.save(carrierFile,error)&&carrierCold.load(carrierFile,error)
            &&Modes::verify(carrierCold.snapshot(),track.id,Modes::Mode::importedUtauTarget,connectedCarrier,carrierVerified,error));
        Modes::Report declined;
        const bool optionalThird=Modes::connect(withThird,track.id,optional,declined,error);
        const bool noForbiddenCurve=std::none_of(declined.curves.begin(),declined.curves.end(),[](const auto& c){return c.active&&!c.virtualConnection&&c.leftNoteId=="n0"&&c.rightNoteId=="n1";});
        check("real_third_voice_declines_only_optional_glide_with_explicit_diagnostic",optionalThird&&noForbiddenCurve
            &&declined.warnings.joinIntoString(" ").contains("Skipped OPTIONAL same-source")&&declined.warnings.joinIntoString(" ").contains("third voice")
            &&withThird.nativeVirtualGroups.size()==beforeCarrier.nativeVirtualGroups.size());
    }
    return finish();
}
}
