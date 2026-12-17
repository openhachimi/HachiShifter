#pragma once
#include "../NativeAutoMaterialPlan.h"
#include <iostream>

namespace hachi
{
// Synthetic DTO facts only. No real USTX/voicebank/model/audio, no source writes.
// Not registered or executed here: the parent owns the smoke CLI integration.
inline bool runNativeAutoMaterialPlanSmoke(const juce::File& output)
{
    using namespace native_auto_material;
    bool ok = true;
    juce::String log;
    const auto check = [&](const char* name, bool passed)
    {
        ok &= passed;
        log += juce::String(name) + "=" + (passed ? "PASS" : "FAIL") + "\n";
        std::cout << name << '=' << passed << std::endl;
    };
    const auto metric = [](double pitch = 60.25, double duration = .2)
    { Metrics m; m.toneMidi = pitch; m.durationSeconds = duration; m.stableSeconds = duration; m.quality = 1; return m; };
    const auto note = [](const char* id, const char* label, double start, const char* consonant, const char* vowel)
    { ScoreNote n; n.id = id; n.label = label; n.startSeconds = start; n.durationSeconds = .2; n.midi = 60.25; n.currentConsonant = consonant; n.currentVowel = vowel; return n; };
    const auto candidate = [&](const char* id, std::size_t first, std::size_t entry, const char* vowel, const char* consonant = "")
    {
        Candidate c; c.id = id; c.firstNote = first; c.entryIndices = {entry}; c.perNote = {metric()};
        c.sourceIdentity = juce::String("physical+variant:") + id; c.sourceContextKnown = true;c.geometryVerified=true;
        c.nucleusVowel = vowel; c.trailingVowel = vowel; c.leadingConsonant = consonant; return c;
    };
    const auto bridge = [&](const char* id, std::size_t first, const Candidate& left, const Candidate& right, const char* vowel, const char* consonant)
    {
        BridgeCandidate b; b.id = id; b.firstNote = first; b.entryIndex = 7; b.sourceIdentity = "physical+variant:e_g";
        b.previousCandidateId = left.id; b.currentCandidateId = right.id; b.compatibleRightCandidateIds = {right.id};
        b.previousVowel = vowel; b.currentConsonant = consonant; b.contextVerified = true;
        b.geometryVerified = true; b.noDuplicateRelease = true; b.sourceBeginSeconds = .1; b.sourceEndSeconds = .18;
        b.fixedSeconds = .08; b.approvedMaxLead = .1; b.metrics = metric(60.25, .08); return b;
    };
    const auto snapshot = [](const std::vector<ScoreNote>& notes, const std::vector<Candidate>& candidates, const std::vector<BridgeCandidate>& bridges)
    {
        juce::String s;
        const auto text = [&](const juce::String& v) { s += juce::String(v.length()) + ":" + v + ";"; };
        const auto number = [&](double v) { text(juce::String(v, 16)); };
        const auto opt = [&](const std::optional<double>& v) { text(v ? "known" : "unknown"); if (v) number(*v); };
        const auto metrics = [&](const Metrics& m)
        { opt(m.toneMidi); opt(m.stableSeconds); opt(m.quality); number(m.durationSeconds); number(m.unsafe); for (const auto& f : m.riskFlags) text(f); text("endflags"); };
        for (const auto& n : notes)
        { text(n.id); text(n.label); text(n.previousVowel); text(n.currentConsonant); text(n.currentVowel); number(n.startSeconds); number(n.durationSeconds); number(n.midi); number(n.barrier); number(n.extend); number(n.breakAfter); }
        for (const auto& c : candidates)
        {
            text(c.id); number(static_cast<double>(c.firstNote)); number(static_cast<double>(c.noteCount)); number(static_cast<int>(c.kind));
            for (const auto e : c.entryIndices) number(static_cast<double>(e)); text("endentries");
            for (const auto& m : c.perNote) metrics(m); text("endmetrics");
            text(c.sourceIdentity); text(c.previousVowel); text(c.leadingConsonant); text(c.nucleusVowel); text(c.trailingVowel);
            number(c.sourceContextKnown); number(c.contextVerified); number(c.chainVerified); number(c.geometryVerified);
            number(c.acceptsIncomingBridge); number(c.requiresIncomingBridge); number(c.leadSeconds); number(c.approvedMaxLead); opt(c.previousToneMidi);
            for (const auto& id : c.continuousPredecessorIds) text(id); text("endpredecessors");
        }
        for (const auto& b : bridges)
        {
            text(b.id); number(static_cast<double>(b.firstNote)); number(static_cast<double>(b.entryIndex)); text(b.sourceIdentity);
            text(b.previousVowel); text(b.currentConsonant); text(b.previousCandidateId); text(b.currentCandidateId);
            for (const auto& id : b.compatibleRightCandidateIds) text(id); text("endcompatible");
            metrics(b.metrics); number(b.contextVerified); number(b.geometryVerified); number(b.noDuplicateRelease);
            number(b.sourceBeginSeconds); number(b.sourceEndSeconds); number(b.fixedSeconds); number(b.approvedMaxLead);
        }
        return s;
    };
    const std::vector<ScoreNote> notes{note("n-da", "da", 0, "d", "a"), note("n-re", "re", .2, "r", "e"), note("n-ga", "ga", .4, "g", "a")};
    auto da = candidate("da-single", 0, 0, "a", "d");
    auto re = candidate("re-single", 1, 1, "e", "r");
    auto fullGa = candidate("ga-fullCV", 2, 2, "a", "g");
    auto chain = candidate("da_re-chain", 0, 0, "a", "d");
    chain.kind = Kind::Chain; chain.noteCount = 2; chain.entryIndices = {0, 1}; chain.perNote = {metric(), metric()};
    chain.sourceIdentity = "physical+variant:da_re"; chain.trailingVowel = "e"; chain.chainVerified = true; // injected catalog proof
    auto bodyGa = candidate("ga-vowelBody", 2, 3, "a", "g");
    bodyGa.acceptsIncomingBridge = true; bodyGa.requiresIncomingBridge = true;
    auto eg = bridge("e_g-complete-g", 2, chain, bodyGa, "e", "g");
    std::vector<Candidate> choices{da, re, fullGa, chain, bodyGa};
    std::vector<BridgeCandidate> bridgeChoices{eg};
    {
        const std::vector<ScoreNote> vowelNotes{note("v0","a",0,"","a"),note("v1","i",.2,"","i")};
        auto one=candidate("one-v",0,0,"a"),two=candidate("two-v",1,1,"i");
        auto phrase=candidate("long-v-phrase",0,0,"a");phrase.kind=Kind::Chain;phrase.noteCount=2;
        phrase.entryIndices={0,1};phrase.perNote={metric(63.25),metric(63.25)};phrase.chainVerified=true;phrase.trailingVowel="i";
        Options opt;opt.preferCapabilityTiers=false;opt.continuityBonus=0;opt.sourceSwitchPenalty=0;opt.seamPenalty=0;
        opt.topKPerPositionAndKind=0;const auto independent=plan(vowelNotes,{one,two,phrase},{},2,opt);
        opt.automaticContinuity=true;const auto longest=plan(vowelNotes,{one,two,phrase},{},2,opt);
        check("continuity_opt_in_cannot_buy_a_worse_pitch_fit",independent.ready&&longest.ready
            &&independent.steps.size()==2&&longest.steps.size()==2
            &&longest.steps[0].candidateId==one.id&&longest.steps[1].candidateId==two.id);
        phrase.perNote[0].unsafe=true;const auto unsafe=plan(vowelNotes,{one,two,phrase},{},2,opt);
        check("longest_phrase_policy_cannot_revive_hard_unsafe_material",unsafe.ready&&unsafe.steps.size()==2);
    }
    const auto before = snapshot(notes, choices, bridgeChoices);
    {
        // Two equally supported vowels vs a slightly more expensive real pair.
        // Editing the phrase BEFORE cl must not move the next phrase's fit band.
        auto prefix=candidate("pre",0,0,"a"),x=candidate("x",2,1,"a"),y=candidate("y",3,2,"i");
        auto pair=candidate("pair",2,1,"a");pair.kind=Kind::Chain;pair.chainVerified=true;
        pair.noteCount=2;pair.entryIndices={1,2};pair.perNote={metric(60.45),metric()};pair.trailingVowel="i";
        const std::vector<ScoreNote> phrase{note("p","a",0,"","a"),note("gap","cl",.2,"",""),
            note("x","a",.4,"","a"),note("y","i",.6,"","i")};
        Options opt;opt.automaticContinuity=true;opt.topKPerPositionAndKind=0;
        const auto solve=[&](double pitch,bool local){opt.localFitBands=local;prefix.perNote[0].toneMidi=pitch;
            return plan(phrase,{prefix,x,y,pair},{},3,opt);};
        const auto a=solve(60.25,true),b=solve(60.65,true),legacy=solve(60.65,false);
        check("fit_band_resets_at_closed_mora",a.ready&&b.ready&&a.steps.size()==2&&b.steps.size()==2
            &&a.steps.back().candidateId==pair.id&&b.steps.back().candidateId==pair.id);
        check("fit_band_fixture_detects_legacy_leak",legacy.ready&&legacy.steps.size()==3);
    }
    const auto selected = plan(notes, choices, bridgeChoices, 8);
    check("da_re_chain_plus_actual_e_g_plus_ga_vowel_body", selected.ready && selected.steps.size() == 2
        && selected.steps[0].candidateId == chain.id && selected.steps[0].count == 2
        && selected.steps[0].entryIndices == std::vector<std::size_t>({0, 1})
        && selected.steps[1].candidateId == bodyGa.id && selected.steps[1].incomingBridge
        && selected.steps[1].incomingBridge->bridgeId == eg.id && selected.steps[1].incomingBridge->entryIndex == 7);
    check("snapshot_inputs_unchanged", before == snapshot(notes, choices, bridgeChoices));
    auto expensiveChain = chain;
    expensiveChain.perNote = {metric(72.25), metric(72.25)};
    // Preserve this legacy INNER suitability-cost regression independently of
    // 211's earlier capability tier. The default tier is tested separately.
    Options innerCosts;innerCosts.preferCapabilityTiers=false;
    const auto pitchWins = plan(notes, {da, re, fullGa, expensiveChain, bodyGa}, {eg}, 8,innerCosts);
    check("pitch_cost_cannot_purchase_unbridged_CV_fallback", pitchWins.ready && pitchWins.steps.size() == 2 && pitchWins.steps[0].candidateId == chain.id);
    const auto tierWins=plan(notes,{da,re,fullGa,expensiveChain,bodyGa},{eg},8);
    check("legal_chain_capability_precedes_inner_pitch_cost",tierWins.ready&&tierWins.steps.front().candidateId==chain.id);
    auto unproven = eg; unproven.geometryVerified = false;
    const auto reviewOnly = plan(notes, choices, {unproven}, 8);
    check("unverified_bridge_is_missing_not_CV_downgrade", !reviewOnly.ready && !reviewOnly.uncovered.empty() && !reviewOnly.diagnostics.empty());
    auto duplicateRelease = eg; duplicateRelease.noDuplicateRelease = false;
    const auto release = plan(notes, {chain, bodyGa}, {duplicateRelease}, 8);
    check("complete_g_cannot_be_duplicated_or_required_body_used_alone", !release.ready && release.uncovered.size() == 1 && release.uncovered[0].noteId == "n-ga");
    auto wrongCompat = eg; wrongCompat.compatibleRightCandidateIds = {"other-body"};
    check("bridge_right_view_compatibility_is_hard_gate", !plan(notes, {chain, bodyGa}, {wrongCompat}, 8).ready);
    auto wrongPhones = eg; wrongPhones.currentConsonant = "k";
    check("bridge_phone_match_not_wildcard", !plan(notes, {chain, bodyGa}, {wrongPhones}, 8).ready);
    auto fullOnlyBridge = bridge("must-not-add-g", 2, chain, fullGa, "e", "g");
    const auto noFullBridge = plan(notes, {chain, fullGa}, {fullOnlyBridge}, 8);
    check("ordinary_fullCV_cannot_hide_a_missing_or_duplicate_C_bridge", !noFullBridge.ready && !noFullBridge.uncovered.empty());
    auto unbridgedFull=fullGa;unbridgedFull.contextVerified=true;
    auto bridgedFull=unbridgedFull;bridgedFull.id="full-CV-with-proved-VC";bridgedFull.acceptsIncomingBridge=true;
    bridgedFull.perNote.front().toneMidi=65.;
    auto completeBridge=bridge("proved-e_g",2,chain,bridgedFull,"e","g");completeBridge.completeSyllableCvvc=true;
    auto preferCovered=innerCosts;preferCovered.coverEveryScoredNote=true;preferCovered.preferCoveredConsonantJunctions=true;
    auto legacyCoverage=preferCovered;legacyCoverage.preferCoveredConsonantJunctions=false;
    const auto legacyRoute=plan(notes,{chain,unbridgedFull,bridgedFull},{completeBridge},8,legacyCoverage);
    const auto preferredRoute=plan(notes,{chain,unbridgedFull,bridgedFull},{completeBridge},8,preferCovered);
    check("proved_complete_CVVC_beats_unbridged_pitch_fit_without_dropping_notes",legacyRoute.ready&&legacyRoute.steps.size()==2
        &&!legacyRoute.steps.back().incomingBridge&&preferredRoute.ready&&preferredRoute.uncovered.empty()
        &&preferredRoute.steps.size()==2&&preferredRoute.steps.back().incomingBridge&&preferredRoute.steps.back().incomingBridge->bridgeId==completeBridge.id);
    const auto disclosedRoute=plan(notes,{chain,unbridgedFull,bridgedFull},{},8,preferCovered);
    check("no_proved_VC_keeps_full_CV_coverage_without_fabrication",disclosedRoute.ready&&disclosedRoute.uncovered.empty()
        &&disclosedRoute.steps.size()==2&&!disclosedRoute.steps.back().incomingBridge);
    auto unsafeBridge = eg; unsafeBridge.metrics.unsafe = true;
    check("hard_unsafe_bridge_never_fallback", !plan(notes, {chain, bodyGa}, {unsafeBridge}, 8).ready);
    auto unprovedChain = chain; unprovedChain.chainVerified = false;
    check("filename_only_chain_without_catalog_proof_rejected", !plan(notes, {unprovedChain, fullGa}, {}, 8).ready);
    auto unknownBody = bodyGa; unknownBody.sourceContextKnown = false;
    check("unknown_right_source_cannot_accept_bridge", !plan(notes, {chain, unknownBody}, {eg}, 8).ready);

    const std::vector<ScoreNote> two{note("n0", "a", 0, "", "e"), note("n1", "ka", .2, "k", "a")};
    auto cheap = candidate("a-cheap-prefix", 0, 0, "e");
    // The costlier prefix must differ in the SAME (suitability) tier as the
    // future continuity benefit. Clarity is now a strict earlier objective.
    auto dear = candidate("b-better-successor", 0, 1, "e"); dear.perNote[0].toneMidi = 60.65;
    auto next = candidate("c-next", 1, 2, "a");
    cheap.sourceIdentity = dear.sourceIdentity = next.sourceIdentity = "same-physical+variant";
    next.continuousPredecessorIds = {dear.id};
    const auto trap = plan(two, {cheap, dear, next}, {}, 8,innerCosts);
    check("context_DP_keeps_costlier_prefix_per_lastCandidate", trap.ready && trap.steps[0].candidateId == dear.id && trap.totalCost < 0);
    auto unclearPrefix=dear;unclearPrefix.perNote[0].toneMidi=60.25;unclearPrefix.perNote[0].quality=.8;
    const auto clarityTrap=plan(two,{cheap,unclearPrefix,next},{},8,innerCosts);
    check("clarity_cannot_purchase_a_physically_unreachable_unbridged_seam",clarityTrap.ready&&clarityTrap.steps[0].candidateId==dear.id);
    auto unknown = cheap; unknown.id = "unknown-pitch"; unknown.perNote[0].toneMidi.reset();
    const auto known = plan({two[0]}, {unknown, cheap}, {}, 8);
    check("unknown_pitch_never_scores_as_perfect_match", known.ready && known.steps[0].candidateId == cheap.id);
    auto uncertain = cheap; uncertain.id = "a-unknown-quality-stable"; uncertain.perNote[0].quality.reset(); uncertain.perNote[0].stableSeconds.reset();
    const auto evidence = plan({two[0]}, {uncertain, cheap}, {}, 8);
    check("unknown_quality_stability_explicit_penalty", evidence.ready && evidence.steps[0].candidateId == cheap.id);
    auto unsafe = cheap; unsafe.id = "unsafe"; unsafe.perNote[0].unsafe = true; unsafe.perNote[0].quality = 0;
    const auto unsafeOnly = plan({two[0]}, {unsafe}, {}, 8);
    check("hard_unsafe_never_revived_as_fallback", !unsafeOnly.ready && unsafeOnly.steps.empty() && unsafeOnly.uncovered.size() == 1);
    auto real = candidate("real-vcv", 1, 2, "a", "k"); real.kind = Kind::VCV; real.previousVowel = "e";
    real.contextVerified = true; real.geometryVerified = true; real.leadSeconds = .04; real.approvedMaxLead = .06;
    auto noContext = cheap; noContext.sourceContextKnown = false;
    check("unknown_source_resets_context", !plan(two, {noContext, real}, {}, 8).ready);
    auto vcvBridge = bridge("forbidden-double-vcv", 1, cheap, real, "e", "k");
    const auto realPlan = plan(two, {cheap, real}, {vcvBridge}, 8);
    check("independent_VCV_cannot_bypass_strict_real_VC_route", !realPlan.ready && !realPlan.diagnostics.empty());
    auto vv = real; vv.id = "real-vv"; vv.kind = Kind::VV; vv.leadingConsonant.clear();
    const auto vvPlan = plan(two, {cheap, vv}, {bridge("forbidden-double-vv", 1, cheap, vv, "e", "k")}, 8);
    check("independent_VV_cannot_be_renamed_into_a_real_VC_route", !vvPlan.ready);
    auto noLead = real; noLead.approvedMaxLead = .03;
    check("real_context_full_lead_must_fit_native_approval", !plan(two, {cheap, noLead}, {}, 8).ready);
    auto shortStable = real; shortStable.perNote[0].stableSeconds = .009;
    check("real_context_minimum_stable_gate", !plan(two, {cheap, shortStable}, {}, 8).ready);
    auto stretchedReal = real; stretchedReal.perNote[0].durationSeconds = 1.61;
    check("real_context_duration_ratio_gate", !plan(two, {cheap, stretchedReal}, {}, 8).ready);
    auto lowQuality = real; lowQuality.perNote[0].quality = .44;
    check("low_quality_real_context_excluded_not_downgraded", !plan(two, {cheap, lowQuality}, {}, 8).ready);
    auto unknownReal = real; unknownReal.perNote[0].quality.reset();
    const auto unknownRealPlan=plan(two,{cheap,unknownReal},{},8);
    check("unknown_quality_not_fabricated_to_waive_missing_VC",!unknownRealPlan.ready&&!unknownReal.perNote[0].quality
        &&!unknownRealPlan.diagnostics.empty()
        &&metricCost(unknownReal.perNote[0],two[1].midi,two[1].durationSeconds)>metricCost(real.perNote[0],two[1].midi,two[1].durationSeconds));
    auto unknownWithoutProof=unknownReal;unknownWithoutProof.contextVerified=false;
    check("unknown_quality_does_not_waive_physical_context_proof",!plan(two,{cheap,unknownWithoutProof},{},8).ready);
    auto fakeReal = real; fakeReal.contextVerified = false;
    check("label_only_fake_VCV_rejected", !plan(two, {cheap, fakeReal}, {}, 8).ready);
    auto fractional = real; fractional.perNote[0].toneMidi = 72.30;
    check("fractional_pitch_not_rounded_at_12_semitone_gate", !plan(two, {cheap, fractional}, {}, 8).ready);
    auto sameAliasA = cheap; sameAliasA.id = "stable-A";
    auto sameAliasB = cheap; sameAliasB.id = "stable-B"; sameAliasB.entryIndices = {1}; sameAliasB.sourceIdentity = "other-physical+variant";
    const auto aliasPlan = plan({two[0]}, {sameAliasB, sameAliasA}, {}, 8);
    const auto aliasPlan2 = plan({two[0]}, {sameAliasA, sameAliasB}, {}, 8);
    check("same_alias_distinct_stable_ids_valid_tie_order_stable", aliasPlan.ready && aliasPlan.diagnostics.empty()
        && aliasPlan.steps[0].candidateId == "stable-A" && aliasPlan2.steps[0].candidateId == "stable-A");
    auto duplicateId = cheap; duplicateId.entryIndices = {1};
    check("duplicate_stable_candidate_ids_rejected_not_first_wins", !plan({two[0]}, {cheap, duplicateId}, {}, 8).ready);

    for (const auto* special : {"rest", "SP", "AP", "EP", "GS", "cl"})
    {
        auto barrierNotes = notes; barrierNotes[1].label = special; barrierNotes[1].midi = -1; // finite rest sentinel, never scored
        auto first = da; auto full = fullGa; auto body = bodyGa;
        auto b = bridge("across-barrier", 2, first, body, "a", "g");
        const auto barrierPlan = plan(barrierNotes, {first, full, body}, {b}, 8);
        check((juce::String("barrier_no_VC_reset_") + special).toRawUTF8(), barrierPlan.ready && barrierPlan.steps.size() == 2
            && barrierPlan.steps.back().candidateId == full.id && !barrierPlan.steps.back().incomingBridge
            && barrierPlan.uncovered.size() == 1 && barrierPlan.uncovered[0].barrier);
    }
    auto gapNotes = two; gapNotes[1].startSeconds += .03;
    auto body = next; body.requiresIncomingBridge = body.acceptsIncomingBridge = true; body.leadingConsonant = "k";
    const auto gapBridge = bridge("gap", 1, cheap, body, "e", "k");
    check("tempo_or_rest_gap_cannot_bridge", !plan(gapNotes, {cheap, body}, {gapBridge}, 8).ready);
    const auto holeContext = plan(notes, {da, bodyGa}, {bridge("across-hole", 2, da, bodyGa, "a", "g")}, 8);
    check("uncovered_hole_cannot_supply_context", !holeContext.ready && holeContext.steps.size() == 1 && holeContext.uncovered.size() == 2);
    auto gaNote=note("ga-before-extend","ga",0,"g","a");
    auto plusNote=note("plus-seven-semitones","+",.2,"","a");plusNote.extend=true;plusNote.midi=67.25;
    auto gaSource=candidate("full-ga-before-extend",0,0,"a","g");
    auto pureV=candidate("real-a-vowel-body",1,1,"a");pureV.perNote={metric(67.25)};
    auto replayG=gaSource;replayG.id="forbidden-g-replay";replayG.firstNote=1;
    auto fakeExtendChain=chain;fakeExtendChain.id="forbidden-extend-chain";fakeExtendChain.trailingVowel="a";
    fakeExtendChain.perNote={metric(),metric(67.25)};
    const auto extended=plan({gaNote,plusNote},{gaSource,pureV,replayG,fakeExtendChain},{},8);
    check("ga_plus_seven_semitones_selects_known_V_without_repeated_g",extended.ready&&extended.steps.size()==2
        &&extended.steps.back().candidateId==pureV.id&&!extended.steps.back().incomingBridge);
    auto firstPlus=plusNote;firstPlus.startSeconds=0;auto firstV=pureV;firstV.firstNote=0;
    check("phrase_first_plus_not_guessed",!plan({firstPlus},{firstV},{},8).ready);
    auto gapPlus=plusNote;gapPlus.startSeconds=.25;
    check("gap_plus_not_guessed",!plan({gaNote,gapPlus},{gaSource,pureV},{},8).ready);
    auto wrongV=pureV;wrongV.nucleusVowel=wrongV.trailingVowel="e";
    check("plus_requires_actual_previous_vowel_match",!plan({gaNote,plusNote},{gaSource,wrongV},{},8).ready);
    auto plusAgain=plusNote;plusAgain.id="recursive-plus";plusAgain.startSeconds=.4;auto secondV=pureV;secondV.id="second-vowel";secondV.firstNote=2;
    check("adjacent_recursive_plus_keeps_the_declared_vowel",plan({gaNote,plusNote,plusAgain},{gaSource,pureV,secondV},{},8).ready);
    auto releaseNote=gaNote;releaseNote.id="release-a";releaseNote.label="a R";releaseNote.currentConsonant.clear();releaseNote.breakAfter=true;
    auto releaseSource=candidate("release-pure-a",0,0,"a");
    auto afterRelease=note("after-release","ka",.2,"k","a");
    auto contextual=real;contextual.previousVowel="a";
    check("vowel_release_resets_real_context_on_touching_next_note",!plan({releaseNote,afterRelease},{releaseSource,contextual},{},8).ready);
    auto afterReleasePlus=plusNote;
    check("release_then_plus_has_no_previous_context",!plan({releaseNote,afterReleasePlus},{releaseSource,pureV},{},8).ready);
    Options partial; partial.allOrNone = false;
    const auto uncovered = plan(two, {cheap}, {}, 8, partial);
    check("partial_uncovered_ids_and_reasons_reported", uncovered.ready && uncovered.uncovered.size() == 1
        && uncovered.uncovered[0].noteId == "n1" && uncovered.uncovered[0].reason.isNotEmpty());
    auto badMetric = cheap; badMetric.perNote[0].toneMidi = std::numeric_limits<double>::quiet_NaN();
    const auto rejected = plan({two[0]}, {badMetric}, {}, 8);
    check("nonfinite_candidate_rejected", !rejected.ready && rejected.steps.empty() && !rejected.diagnostics.empty());
    auto badNote = two[0]; badNote.midi = std::numeric_limits<double>::infinity();
    check("nonfinite_score_rejected", plan({badNote}, {cheap}, {}, 8).malformed);
    auto noIdentity = cheap; noIdentity.sourceIdentity.clear();
    check("missing_source_identity_rejected", !plan({two[0]}, {noIdentity}, {}, 8).ready);
    auto badIndex = cheap; badIndex.entryIndices = {8};
    check("external_catalog_index_bounds_checked", !plan({two[0]}, {badIndex}, {}, 8).ready);
    const auto cancelled = plan(notes, choices, bridgeChoices, 8, {}, [] { return true; });
    check("cancel_has_no_ready_or_partial_steps", cancelled.cancelled && !cancelled.ready && cancelled.steps.empty());
    int polls = 0;
    const auto lateCancel = plan(notes, choices, bridgeChoices, 8, {}, [&] { return ++polls > 12; });
    check("cancellation_during_work", lateCancel.cancelled && !lateCancel.ready && lateCancel.steps.empty());
    Options edgeCap; edgeCap.maxEdges = 1;
    const auto limited = plan(notes, choices, bridgeChoices, 8, edgeCap);
    check("edge_cap_explicit_tooComplex_not_silent_prune", limited.tooComplex && !limited.ready && limited.steps.empty());
    Options metadataCap; metadataCap.maxMetrics = 1;
    check("metadata_cap_checked_before_large_allocations", plan(notes, choices, bridgeChoices, 8, metadataCap).tooComplex);
    Options approximation; approximation.exactCandidateThreshold = 0; approximation.topKPerPositionAndKind = 1;
    const auto pruned = plan({two[0]}, {sameAliasA, sameAliasB}, {}, 8, approximation);
    check("topK_declares_approximate_but_exact_within_retained", pruned.ready && pruned.approximate && pruned.optimalWithinRetainedCandidates
        && pruned.retainedCandidateCount == 1 && !pruned.diagnostics.empty());
    check("small_default_input_not_pruned", selected.optimalWithinRetainedCandidates && !selected.approximate);
    Options reachability=approximation;reachability.allOrNone=false;
    auto phraseCV=candidate("phrase-full-CV",0,0,"a","g");phraseCV.perNote[0].toneMidi=61.25;
    auto phraseBody=candidate("phrase-vowel-body-0",0,1,"a","g");phraseBody.requiresIncomingBridge=phraseBody.acceptsIncomingBridge=true;
    auto phraseBody2=phraseBody;phraseBody2.id="phrase-vowel-body-1";
    const auto phraseLanes=plan({gaNote},{phraseCV,phraseBody,phraseBody2},{},8,reachability);
    check("TopK_body_lane_cannot_evict_phrase_start_full_CV",phraseLanes.ready&&phraseLanes.uncovered.empty()
        &&phraseLanes.steps.front().candidateId==phraseCV.id&&phraseLanes.retainedCandidateCount==2&&phraseLanes.approximate);
    auto costlierBody=bodyGa;costlierBody.perNote[0].toneMidi=61.25;
    auto extraFull=fullGa;extraFull.id="ga-fullCV-worse";extraFull.perNote[0].toneMidi=62.25;
    const auto bridgeLanes=plan(notes,{chain,fullGa,extraFull,costlierBody},{eg},8,reachability);
    check("TopK_full_CV_lane_cannot_evict_genuine_bridge_body_path",bridgeLanes.ready&&bridgeLanes.retainedCandidateCount==3
        &&bridgeLanes.steps.back().candidateId==bodyGa.id&&bridgeLanes.steps.back().incomingBridge&&bridgeLanes.approximate);
    std::vector<Candidate> pairCandidates;std::vector<BridgeCandidate> pairBridges;
    constexpr int pairCount=16;
    for(int i=0;i<pairCount;++i)
    {
        auto l=candidate("pair-left",0,0,"e");l.id="pair-left-"+juce::String(i);pairCandidates.push_back(l);
        auto r=candidate("pair-right",1,1,"a","k");r.id="pair-right-"+juce::String(i);
        r.requiresIncomingBridge=r.acceptsIncomingBridge=true;pairCandidates.push_back(r);
    }
    for(int l=0;l<pairCount;++l)for(int r=0;r<pairCount;++r)
    {
        auto b=bridge("pair-bridge",1,pairCandidates[static_cast<std::size_t>(l*2)],pairCandidates[static_cast<std::size_t>(r*2+1)],"e","k");
        b.id="pair-bridge-"+juce::String(l)+"-"+juce::String(r);pairBridges.push_back(std::move(b));
    }
    Options pairPolicy;pairPolicy.topKPerPositionAndKind=0;pairPolicy.maxEdges=700;
    const auto pairLookup=plan(two,pairCandidates,pairBridges,8,pairPolicy);
    check("exact_pair_lookup_does_not_spend_edges_on_unrelated_bridges",pairLookup.ready&&!pairLookup.tooComplex
        &&pairLookup.evaluatedEdges<700&&pairLookup.steps.size()==2&&pairLookup.steps.back().incomingBridge);
    auto wrongBridgePosition=eg;wrongBridgePosition.firstNote=1;
    check("pair_lookup_still_rechecks_exact_bridge_score_position",!plan(notes,{chain,bodyGa},{wrongBridgePosition},8).ready);
    const std::vector<ScoreNote> watashiga{note("wa","wa",0,"w","a"),note("ta","ta",.2,"t","a"),
        note("shi","shi",.4,"sh","i"),note("ga","ga",.6,"g","a")};
    auto wts=candidate("wa-ta-shi-continuous",0,0,"a","w");wts.kind=Kind::Chain;wts.noteCount=3;
    wts.entryIndices={0,1,2};wts.perNote={metric(),metric(),metric()};wts.trailingVowel="i";wts.chainVerified=true;
    auto gaBody=candidate("ga-real-P-body",3,3,"a","g");gaBody.requiresIncomingBridge=gaBody.acceptsIncomingBridge=true;
    auto gaFull=candidate("ga-forbidden-full-CV",3,4,"a","g");auto ig=bridge("i_g-real-complete-C",3,wts,gaBody,"i","g");
    const std::vector<Candidate> wtsChoices{wts,gaBody,gaFull};
    const auto wtsPlan=plan(watashiga,wtsChoices,{ig},8);
    bool everyBoundary=wtsPlan.ready&&wtsPlan.steps.size()==2;
    for(std::size_t i=1;i<wtsPlan.steps.size();++i)
    {
        const auto& a=wtsPlan.steps[i-1];const auto& b=wtsPlan.steps[i];
        const auto& l=wtsChoices[a.candidateIndex];
        const auto& r=wtsChoices[b.candidateIndex];
        const bool continuous=l.sourceIdentity==r.sourceIdentity&&std::find(r.continuousPredecessorIds.begin(),r.continuousPredecessorIds.end(),l.id)!=r.continuousPredecessorIds.end();
        everyBoundary&=continuous||b.incomingBridge.has_value();
    }
    check("wa_ta_shi_chain_i_g_ga_every_noncontinuous_edge_has_real_bridge",everyBoundary&&wtsPlan.steps.back().incomingBridge->bridgeId==ig.id);
    const auto missingIg=plan(watashiga,{wts,gaBody,gaFull},{},8);
    check("missing_i_g_reports_unreachable_instead_of_fullCV",!missingIg.ready&&!missingIg.uncovered.empty()
        &&std::any_of(missingIg.diagnostics.begin(),missingIg.diagnostics.end(),[](const auto& d){return d.reason.contains("Missing/unreachable real VC");}));
    auto falseContinuous=gaFull;falseContinuous.sourceIdentity=wts.sourceIdentity;
    check("same_recording_skip_without_exact_continuity_still_needs_VC",!plan(watashiga,{wts,falseContinuous},{},8).ready);
    // Japanese vowel devocalisation rules (です/ます/すき) and their ranking use.
    {
        using S=hachi::JapaneseDevoicingStrength;
        const auto desu=hachi::nativeJapaneseDevoicing("s u","a",true,"",false);
        const auto masu=hachi::nativeJapaneseDevoicing("su","ma",true,"",false);
        const auto suki=hachi::nativeJapaneseDevoicing("su","",false,"ki",true);
        const auto normal=hachi::nativeJapaneseDevoicing("su","",false,"ma",true);
        const auto lowVowel=hachi::nativeJapaneseDevoicing("ka","",false,"",false);
        check("japanese_devoicing_phrase_final_su_is_weak",desu.strength==S::weak&&desu.vowel=="u");
        check("japanese_devoicing_masu_is_weak",masu.strength==S::weak);
        check("japanese_devoicing_suki_between_voiceless_is_strong",suki.strength==S::strong&&suki.consonant=="s");
        check("japanese_devoicing_does_not_fire_before_a_vowel",!normal.active());
        check("japanese_devoicing_ignores_non_high_vowels",!lowVowel.active());
        // A devoiced recording (low voiced fraction) must outrank a voiced one
        // for a devoiced mora, and the reverse for a normal mora.
        const auto devoiced=hachi::nativeDevoicingAffinity(S::strong,0.05);
        const auto voiced=hachi::nativeDevoicingAffinity(S::strong,0.95);
        const auto voicedWanted=hachi::nativeDevoicingAffinity(S::none,0.95);
        const auto voicedWrong=hachi::nativeDevoicingAffinity(S::none,0.05);
        check("japanese_devoicing_prefers_devoiced_material_when_required",devoiced>voiced);
        check("japanese_devoicing_prefers_voiced_material_otherwise",voicedWanted>voicedWrong);
        check("japanese_devoicing_unknown_measurement_is_neutral",
            std::abs(hachi::nativeDevoicingAffinity(S::strong,std::nullopt)-0.5)<1.e-12);
    }
    auto total = 0.0; for (const auto& step : selected.steps) total += step.cost;
    check("total_cost_accounts_actual_bridge_and_all_steps", std::abs(total - selected.totalCost) < 1.e-10);
    if (output.createDirectory().failed()) return false;
    return output.getChildFile("native-auto-material-plan-smoke.txt").replaceWithText(log) && ok;
}
}
