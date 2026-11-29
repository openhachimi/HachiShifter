#pragma once
#include "../ProjectModel.h"
#include "../SampleSettings.h"
#include "../OttoMaterialIO.h"
#include "../NativeVirtualGroupPlan.h"
#include "../NativeContextMaterialViews.h"
#include "../NativeCvvcSyllablePlan.h"
#include "../ClipParts.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_cryptography/juce_cryptography.h>
#include <iostream>

namespace hachi
{
// Regression for contained typed VC geometry.
//
//  1) The existing complete-syllable overlap still works on REAL signed rows: a
//     donor VC view and its original base CV inside the same recording document
//     produce a plan that keeps the complete CV C and shares its actual clock.
//
//  2) The [L, VC, R] route accepts a VC whose audible window is entirely inside
//     the LEFT ordinary window and ends exactly where the right ordinary begins.
//     The outer-order check only compares the ORDINARY endpoints, so this is an
//     acceptance proof of existing behaviour in the STRICT selection mode, and
//     the handover law still partitions weight 1 with no silent tail.
//
// Real generated WAV + CSV + dictionary + Catalog rows for the clock facts; a
// DTO track with three distinct owners for the route geometry. No renderer, NN,
// project save or user bank is touched.
inline bool runNativeCvvcInteriorTransitionSmoke(const juce::File& output)
{
    const auto root = output.getChildFile("native-cvvc-interior-" + juce::Uuid().toString());
    if (root.createDirectory().failed()) return false;
    bool ok = true; juce::String log, error;
    const auto check = [&](const char* name, bool pass)
    { ok &= pass; log += juce::String(pass ? "PASS " : "FAIL ") + name + (pass || error.isEmpty() ? juce::String{} : " | " + error) + "\n";
      std::cout << name << '=' << pass << std::endl; };
    const auto done = [&] { return root.getChildFile("cvvc-interior.txt").replaceWithText(log) && ok; };

    // ---- real fixture: one complete CV row and the signed VC view of it ----
    const auto wavs = root.getChildFile("wavs"); wavs.createDirectory();
    const auto writeWav = [](const juce::File& file, double hz)
    {
        juce::AudioBuffer<float> pcm(1, 48000);
        for (int i = 0; i < pcm.getNumSamples(); ++i)
            pcm.setSample(0, i, float(.12 * std::sin(juce::MathConstants<double>::twoPi * hz * i / 48000.0)));
        auto stream = file.createOutputStream(); juce::WavAudioFormat format;
        std::unique_ptr<juce::AudioFormatWriter> writer(stream ? format.createWriterFor(stream.release(), 48000, 1, 16, {}, 0) : nullptr);
        return writer && writer->writeFromAudioSampleBuffer(pcm, 0, pcm.getNumSamples());
    };
    const auto takeAudio = wavs.getChildFile("take.wav"), rightAudio = wavs.getChildFile("right.wav"), leftAudio = wavs.getChildFile("left.wav");
    check("self_owned_real_recordings", writeWav(takeAudio, 196) && writeWav(rightAudio, 220) && writeWav(leftAudio, 247));
    // A full-syllable pair is the donor VC VIEW plus its ORIGINAL base CV inside
    // the SAME recording document: one take whose raw phones are e g a yields the
    // complete "ga" row and the derived "e_g" bridge view of it. Two different
    // WAVs can never satisfy that ledger identity (relativePath + derivedFrom).
    const auto dictionary = root.getChildFile("dictionary.json");
    bool registered = dictionary.replaceWithText(R"({"syllables":{"ga":["g","a"],"e":["e"]},"vowels":["a","e"],"consonants":["g"],"special":["SP","AP","EP","GS","cl"]})")
        && root.getChildFile("transcriptions.csv").replaceWithText("name,ph_seq,ph_dur\ntake,e g a,0.23 0.06 0.21\nright,g a,0.2 0.3\nleft,g a,0.2 0.3\n");
    CommunityDatasetIO::Dataset dataset; CommunityDatasetIO::Dictionary dict; CommunityDatasetIO::Report importReport; CommunityDatasetIO::Plan imported;
    CommunityDatasetIO::Options importOptions; importOptions.confirmNucleusAsAlignmentAndConsonant = true; importOptions.cvvcSegmentation = true;
    NativeContextMaterialViews::Options views; views.contextual = false; views.maximumPrefixSeconds = .03; views.prefixFraction = 1; views.minimumPrefixSeconds = .001;
    NativeContextMaterialViews::Report viewReport;
    registered = registered && CommunityDatasetIO::read(root, dataset, importReport) && CommunityDatasetIO::readDictionary(dictionary, dict, importReport)
        && CommunityDatasetIO::planImport(dataset, dict, {}, importOptions, imported, importReport)
        && NativeContextMaterialViews::append(imported, views, viewReport, error) && CommunityDatasetIO::publish(imported, importReport);
    const auto manifest = root.getChildFile("otto.ini"); OttoMaterialIO::Document document;
    registered = registered && OttoMaterialIO::loadDocument(manifest, document, error);
    check("real_dataset_published_and_manifest_read", registered);
    if (!registered) return done();

    SampleRegionSetting fullGa, vc;
    std::shared_ptr<const std::vector<SampleRegionSetting>> cvRows, vcRows;
    const OttoMaterialIO::Audio* cvAudio = nullptr; const OttoMaterialIO::Audio* vcAudio = nullptr;
    for (const auto& audio : document.audio)
    {
        const auto file = root.getChildFile(audio.relativePath);
        const auto kind = audio.sourceAnnotation.getProperty("viewKind", {}).toString();
        if (file == takeAudio && kind.isEmpty())
        { cvAudio = &audio; cvRows = std::make_shared<const std::vector<SampleRegionSetting>>(audio.rows);
          for (const auto& row : audio.rows) if (row.name == "ga") fullGa = row; }
        if (file == takeAudio && kind == "bridge")
        { vcAudio = &audio; vcRows = std::make_shared<const std::vector<SampleRegionSetting>>(audio.rows);
          for (const auto& row : audio.rows) if (row.name == "e_g") vc = row; }
    }
    check("real_complete_CV_and_signed_VC_rows_found", cvAudio && vcAudio && cvRows && vcRows
        && fullGa.name == "ga" && vc.name == "e_g");
    if (!ok) return done();
    check("real_pair_is_a_valid_complete_syllable_CVVC",
        validateNativeCvvcSyllablePair(*vcAudio, vc.materialRegionId, *cvAudio, fullGa.materialRegionId,
            document.sourceProvenance, error));

    // ---- 1) the existing complete-syllable overlap on those real rows ----
    NativeScoreMaterialSource rightSource{ "score-2", fullGa.materialAudioId, fullGa.materialRegionId, takeAudio,
        fullGa, cvRows, .30, .30, false, 0., 100 };
    std::vector<NativeScoreMaterialGroup> rightClocks; NativeScoreMaterialGroup overlapClock;
    const bool clockReady = planNativeScoreMaterialClocks({ rightSource }, rightClocks, error) && rightClocks.size() == 1;
    check("real_right_CV_clock_planned", clockReady);
    if (!clockReady) return done();
    const auto targetC = nativeTargetTimeAt(rightClocks.front().clock, fullGa.alignmentSeconds)
        - nativeTargetTimeAt(rightClocks.front().clock, fullGa.regionStartSeconds);
    const auto realPrefix = fullGa.regionStartSeconds - vc.regionStartSeconds;
    log += "targetC=" + juce::String(targetC, 6) + " realPrefix=" + juce::String(realPrefix, 6) + "\n";
    check("real_C_overlap_is_positive", std::isfinite(targetC) && targetC > 1.e-6);
    check("real_VC_has_a_complete_V_prefix_inside_the_policy_window",
        std::isfinite(realPrefix) && realPrefix + 1.e-9 >= .004 && realPrefix <= .070 + 1.e-8);
    // A previous score duration that really covers prefix+C keeps the signed
    // route working exactly as shipped: complete C retained, shared clock exact.
    overlapClock = {};
    const bool nominalAccepted = planNativeCvvcSyllableOverlap(vc, rightSource, rightClocks.front(),
        targetC + realPrefix + .05, overlapClock, error, .15);
    if (!nominalAccepted) log += "nominal overlap reason: " + error + "\n";
    check("real_VC_overlap_plans_with_a_sufficient_previous_duration", nominalAccepted);
    if (nominalAccepted)
    {
        check("real_overlap_keeps_the_complete_CV_C",
            std::abs(overlapClock.sourceBegin - vc.regionStartSeconds) < 1.e-9
            && std::abs(overlapClock.sourceEnd - vc.regionEndSeconds) < 1.e-9);
        check("real_overlap_shares_the_actual_CV_C_clock_exactly",
            nativeCvvcSharedClockEqual(overlapClock.clock, rightClocks.front().clock,
                fullGa.regionStartSeconds, fullGa.alignmentSeconds, error));
        check("real_overlap_has_real_positive_C_and_prefix",
            overlapClock.targetConsonantSeconds > 1.e-6 && overlapClock.targetPrefixSeconds > 0);
        // The legacy budget still refuses a previous duration that cannot cover
        // the real prefix+C: no timing was widened for this patch.
        NativeScoreMaterialGroup shrunkClock;
        check("real_overlap_still_refuses_an_insufficient_previous_duration",
            !planNativeCvvcSyllableOverlap(vc, rightSource, rightClocks.front(), (targetC + realPrefix) * .25,
                shrunkClock, error, .15) && shrunkClock.clock.empty());
    }

    // ---- 2) a target-contained VC between ordinary neighbours ----
    ProjectData data; TrackData track; track.id = "contained-track"; track.trackType = TrackType::hachi;
    track.compose = true; track.nativeNsfAudio = true; track.pitchAlgorithm = PitchAlgorithm::nsfHifigan;
    track.stretchAlgorithm = StretchAlgorithm::variableMelHop;
    const auto addClip = [&](const juce::String& id, const juce::File& file, double duration)
    {
        ClipData clip; clip.id = id; clip.sourceFile = file;
        clip.startSeconds = 0.; clip.audioStartSeconds = 0.;
        clip.durationSeconds = clip.sourceDurationSeconds = duration;
        clip.sourceTimeMap = { { 0., 0. }, { duration, duration } };
        return clip;
    };
    auto leftClip = addClip("left-owner", leftAudio, 1.);
    auto vcClip = addClip("vc-owner", takeAudio, 1.);
    auto rightClip = addClip("right-owner", rightAudio, 1.);
    NoteData leftNote; leftNote.id = "L"; leftNote.label = "ga"; leftNote.startSeconds = .20; leftNote.durationSeconds = .30; leftNote.midiNote = 60;
    NoteData vcNote; vcNote.id = "VC"; vcNote.label = "e_g"; vcNote.startSeconds = .40; vcNote.durationSeconds = .10; vcNote.midiNote = 60;
    vcNote.pronunciationKind = PronunciationKind::transition;
    vcNote.nativeTransition = NativeTransitionShape{ 1, .45, "cvvc-interior-contained-probe" };
    NoteData rightNote = leftNote; rightNote.id = "R"; rightNote.startSeconds = .50;
    leftClip.notes = { leftNote }; vcClip.notes = { vcNote }; rightClip.notes = { rightNote };
    track.clips = { leftClip, vcClip, rightClip }; data.tracks = { track };

    NativeVirtualConnectionPlan plan;
    // STRICT mode: the ordinary endpoints alone must still decide the outer order,
    // so this proves the existing allowance rather than a relaxed one.
    const bool containedAccepted = planNativeVirtualConnection(track, { "L", "VC", "R" }, plan, error,
        NativeVirtualResolveMode::newSelection);
    if (!containedAccepted) log += "contained route reason: " + error + "\n";
    check("contained_VC_between_ordinary_neighbours_is_accepted", containedAccepted);
    if (containedAccepted)
    {
        check("contained_VC_keeps_its_own_distinct_owner", plan.members.size() == 3
            && plan.members[1].ownerId != plan.members[0].ownerId && plan.members[1].ownerId != plan.members[2].ownerId);
        // The VC window sits entirely inside the LEFT ordinary window and ends
        // exactly where the right ordinary begins: that is the containment claim.
        const auto& l = plan.members[0]; const auto& v = plan.members[1]; const auto& r = plan.members[2];
        check("contained_VC_window_is_inside_the_left_ordinary_window",
            v.from >= l.from - 1.e-7 && v.to <= l.to + 1.e-7 && std::abs(v.to - r.from) < 1.e-7);
        juce::String audibleError;
        check("contained_route_never_falls_silent",
            nativeVirtualContributionsStayAudible(plan, l.from, r.to, 400, audibleError));
        if (!audibleError.isEmpty()) log += "audible: " + audibleError + "\n";
        // After the contained VC disappears the RIGHT ordinary must own the tail;
        // a monotonic handover product cannot hand weight back to the left one.
        const auto tailMid = (v.to + r.to) * .5;
        double rightWeight = 0, others = 0;
        for (std::size_t m = 0; m < plan.members.size(); ++m)
        {
            const auto w = nativeVirtualMemberContribution(plan, m, tailMid);
            if (m == 2) rightWeight += w; else others += w;
        }
        check("tail_after_contained_VC_belongs_to_the_following_ordinary", rightWeight > .99 && others < 1.e-6);
        // No duplicate attack: the VC contributes nothing once the following CV
        // window has started, so exactly one C is heard there.
        check("no_duplicate_attack_after_the_inner_VC_ends",
            nativeVirtualMemberContribution(plan, 1, v.to + 1.e-4) < 1.e-9);
    }
    // A VC that stops BEFORE the following ordinary starts must not invent support.
    auto gapTrack = track; gapTrack.clips[2].notes.front().startSeconds = .70;
    NativeVirtualConnectionPlan gapPlan;
    check("contained_VC_never_invents_support_across_a_gap",
        !planNativeVirtualConnection(gapTrack, { "L", "VC", "R" }, gapPlan, error, NativeVirtualResolveMode::newSelection));
    // The ordinary endpoints still decide the outer order: a VC cannot make a
    // reversed ordinary pair look legal.
    auto reversedTrack = track; reversedTrack.clips[2].notes.front().startSeconds = .10;
    NativeVirtualConnectionPlan reversedPlan;
    check("contained_VC_cannot_legalise_reversed_ordinary_endpoints",
        !planNativeVirtualConnection(reversedTrack, { "L", "VC", "R" }, reversedPlan, error, NativeVirtualResolveMode::newSelection));
    return done();
}
}
