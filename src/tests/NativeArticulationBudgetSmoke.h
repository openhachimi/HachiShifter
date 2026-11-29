#pragma once
#include "../NativeAutoMaterialPlan.h"
#include "../NativeSourceReplacementPlan.h"
#include <iostream>

namespace hachi
{
// Owned clock/DTO/RMS fixtures only. Does not analyse or alter audio, infer F0,
// build a project, or claim listening acceptance. Parent registers/runs this CLI.
inline bool runNativeArticulationBudgetSmoke(const juce::File& output)
{
    namespace A=native_auto_material;using juce::String;
    bool ok=true;String log,error;int checks=0;
    const auto check=[&](const char* name,bool pass)
    {++checks;ok&=pass;log+=String(pass?"PASS ":"FAIL ")+name+"\n";std::cout<<name<<'='<<pass<<std::endl;};
    const auto close=[](double a,double b){return std::abs(a-b)<1.e-8;};
    NativeAutomaticMaterialQualityPolicy policy;policy.epoch=nativeAutomaticMaterialQualityEpoch;
    check("incoming_fraction_default_is_off_and_zero_is_valid",policy.maximumIncomingLeadFraction==0&&validateNativeAutomaticQualityPolicy(policy,error));
    auto invalid=policy;invalid.maximumIncomingLeadFraction=-.1;
    check("negative_incoming_fraction_is_invalid",!validateNativeAutomaticQualityPolicy(invalid,error));
    invalid=policy;invalid.maximumIncomingLeadFraction=std::numeric_limits<double>::infinity();
    check("nonfinite_incoming_fraction_is_invalid",!validateNativeAutomaticQualityPolicy(invalid,error));
    check("required_V_budget_is_explicit_length_aware_policy",close(nativeRequiredArticulationSeconds(.040,policy),.008)
        &&close(nativeRequiredArticulationSeconds(.100,policy),.020)&&close(nativeRequiredArticulationSeconds(1.,policy),.030));

    SampleRegionSetting first;first.name="a";first.materialAudioId="owned-chain";first.materialRegionId="a";
    first.regionEndSeconds=.1;first.connectedNextRegionId="ga";first.role=NativeSegmentRole::vowel;
    auto second=first;second.name="ga";second.materialRegionId="ga";second.connectedNextRegionId.clear();
    second.regionStartSeconds=.1;second.alignmentSeconds=.299;second.fixedDurationSeconds=.199;second.regionEndSeconds=.5;
    const auto rows=std::make_shared<const std::vector<SampleRegionSetting>>(std::vector<SampleRegionSetting>{first,second});
    const auto file=output.getChildFile("owned-clock-only.wav"); // deliberately no file IO required
    NativeScoreMaterialSource left{"a","owned-chain","a",file,first,rows,.4,.2};
    NativeScoreMaterialSource right{"ga","owned-chain","ga",file,second,rows,.6,.2};
    left.automaticQuality=right.automaticQuality=policy;left.consonantVelocityKnown=right.consonantVelocityKnown=true;
    std::vector<NativeScoreMaterialGroup> shared,isolated;
    const bool clockOK=planNativeScoreMaterialClocks({left,right},shared,error)&&shared.size()==1
        &&planNativeScoreMaterialClocks({left},isolated,error)&&isolated.size()==1;
    const auto sharedLeft=clockOK?nativeScoreArticulationBudget(left,shared.front()):NativeArticulationBudget{};
    const auto sharedRight=clockOK?nativeScoreArticulationBudget(right,shared.front()):NativeArticulationBudget{};
    const auto isolatedLeft=clockOK?nativeScoreArticulationBudget(left,isolated.front()):NativeArticulationBudget{};
    check("legal_monotonic_chain_can_have_tiny_positive_V",clockOK&&sharedLeft.known&&sharedLeft.targetVSeconds>0
        &&sharedLeft.targetVSeconds<.0011&&shared.front().clock.size()>=3);
    check("tiny_positive_V_is_not_per_note_articulation_legitimacy",!sharedLeft.usable()&&sharedLeft.shortfallSeconds>.0289
        &&sharedRight.usable()&&isolatedLeft.usable()&&close(isolatedLeft.targetVSeconds,.2));
    check("declining_chain_does_not_cut_compress_or_drop_full_C",clockOK&&close(shared.front().sourceBegin,0)
        &&close(shared.front().sourceEnd,.5)&&close(nativeTargetTimeAt(shared.front().clock,.299)-nativeTargetTimeAt(shared.front().clock,.1),.199));
    check("member_C_receipt_uses_actual_C_end",clockOK&&shared.front().memberConsonants.size()==1
        &&shared.front().memberConsonants.front().memberIndex==1
        &&close(shared.front().memberConsonants.front().targetConsonantSeconds,.199)
        &&close(shared.front().memberConsonants.front().effectiveVelocity,100));

    const auto metric=[](double pitch=60.,double duration=.2)
    {A::Metrics m;m.toneMidi=pitch;m.durationSeconds=duration;m.sourceElasticSeconds=duration;m.targetElasticSeconds=duration;
        m.sourcePitchCompatibility=true;m.unknownMeasuredPitch=false;m.quality=1;m.stableSeconds=duration;return m;};
    const auto note=[](const String& id,double start,const String& consonant={})
    {A::ScoreNote n;n.id=id;n.label=consonant+"a";n.currentConsonant=consonant;n.currentVowel="a";
        n.startSeconds=start;n.durationSeconds=.2;n.midi=60;return n;};
    const auto candidate=[&](const String& id,std::size_t start,std::size_t entry,const String& consonant={})
    {A::Candidate c;c.id=id;c.firstNote=start;c.sourceIdentity="source:"+id;c.entryIndices={entry};c.perNote={metric()};
        c.sourceContextKnown=c.contextVerified=c.geometryVerified=true;c.nucleusVowel=c.trailingVowel="a";c.leadingConsonant=consonant;return c;};
    auto chain=candidate("tiny-V-physical-chain",0,0);chain.kind=A::Kind::Chain;chain.noteCount=2;chain.chainVerified=true;
    chain.entryIndices={0,1};chain.perNote={metric(),metric()};chain.perNote[0].articulation=sharedLeft;chain.perNote[1].articulation=sharedRight;
    auto independentA=candidate("independent-a",0,2),independentGa=candidate("independent-ga",1,3,"g");
    independentA.perNote[0].articulation=isolatedLeft;independentGa.acceptsIncomingBridge=true;
    A::BridgeCandidate bridge;bridge.id="proved-full-C-VC";bridge.firstNote=1;bridge.entryIndex=4;bridge.sourceIdentity="independent-donor";
    bridge.previousCandidateId=independentA.id;bridge.currentCandidateId=independentGa.id;bridge.previousVowel="a";bridge.currentConsonant="g";
    bridge.contextVerified=bridge.geometryVerified=bridge.noDuplicateRelease=bridge.completeSyllableCvvc=true;
    bridge.sourceBeginSeconds=.1;bridge.sourceEndSeconds=.299;bridge.fixedSeconds=.199;bridge.approvedMaxLead=.2;bridge.metrics=metric(60,.199);
    A::Options options;options.automaticContinuity=true;options.allOrNone=true;options.topKPerPositionAndKind=0;options.continuityBonus=1.e6;
    const auto fallback=A::plan({note("a",.4),note("ga",.6,"g")},{chain,independentA,independentGa},{bridge},5,options);
    check("tiny_positive_V_chain_falls_back_to_independent_CVVC_without_holes",fallback.ready&&fallback.uncovered.empty()
        &&fallback.steps.size()==2&&fallback.steps[0].candidateId==independentA.id&&fallback.steps[1].candidateId==independentGa.id
        &&fallback.steps[1].incomingBridge&&fallback.steps[1].incomingBridge->completeSyllableCvvc);
    check("articulation_decline_is_explicit_not_silent_note_rejection",std::any_of(fallback.diagnostics.begin(),fallback.diagnostics.end(),
        [](const auto& d){return d.reason.startsWith("articulationBudget:");}));

    std::vector<A::ScoreNote> manyNotes;std::vector<A::Candidate> alternatives;
    auto poor=candidate("many-edges-poor-fit",0,0);poor.kind=A::Kind::Chain;poor.noteCount=12;poor.chainVerified=true;
    poor.entryIndices.clear();poor.perNote.clear();
    for(std::size_t i=0;i<12;++i)
    {manyNotes.push_back(note("m"+String(int(i)),i*.2));alternatives.push_back(candidate("fit-"+String(int(i)),i,i));
        poor.entryIndices.push_back(i);poor.perNote.push_back(metric(72));}
    alternatives.push_back(poor);const auto many=A::plan(manyNotes,alternatives,{},12,options);
    check("many_continuous_edges_and_million_bonus_cannot_buy_octave_worse_fit",many.ready&&many.uncovered.empty()&&many.steps.size()==12
        &&std::none_of(many.steps.begin(),many.steps.end(),[&](const auto& step){return step.candidateId==poor.id;}));
    auto equal=poor;equal.id="equal-fit-many-edges";for(auto& m:equal.perNote)m=metric();alternatives.back()=equal;
    const auto legitimate=A::plan(manyNotes,alternatives,{},12,options);
    check("equal_fit_legitimate_continuity_still_breaks_ties",legitimate.ready&&legitimate.steps.size()==1&&legitimate.steps[0].candidateId==equal.id);

    // Long incoming C is not evidence of too little following V. The actual V
    // remains usable even for a short mora; no universal 45% pre-P cap is used.
    auto shortMora=right;shortMora.completeRows.reset();shortMora.row=second;shortMora.row.regionStartSeconds=0;
    shortMora.row.alignmentSeconds=.15;shortMora.row.fixedDurationSeconds=.15;shortMora.row.regionEndSeconds=.35;
    shortMora.scoreStart=.4;shortMora.scoreDuration=.04;shortMora.consonantVelocityKnown=false;
    std::vector<NativeScoreMaterialGroup> shortClock;
    const bool longCOK=planNativeScoreMaterialClocks({shortMora},shortClock,error)&&shortClock.size()==1;
    const auto shortBudget=longCOK?nativeScoreArticulationBudget(shortMora,shortClock.front()):NativeArticulationBudget{};
    check("short_mora_long_incoming_C_with_valid_V_is_not_arbitrarily_compressed",longCOK&&shortBudget.usable()
        &&close(shortBudget.targetVSeconds,.04)&&close(shortClock.front().targetBegin,.25)
        &&shortClock.front().memberConsonants.size()==1&&close(shortClock.front().memberConsonants[0].targetConsonantSeconds,.15));
    auto compatibility=shortMora;compatibility.automaticQuality.coverEveryScoredNote=true;compatibility.automaticQuality.maximumIncomingLeadFraction=.45;
    std::vector<NativeScoreMaterialGroup> capped;
    check("explicit_legacy_fraction_opt_in_remains_available",planNativeScoreMaterialClocks({compatibility},capped,error)&&capped.size()==1
        &&close(compatibility.scoreStart-capped.front().targetBegin,.018)&&capped.front().memberConsonants.front().effectiveVelocity>100);
    auto authored=compatibility;authored.preutteranceKnown=true;authored.targetPreutterance=.09;authored.consonantVelocityKnown=true;authored.consonantVelocity=134.5;
    std::vector<NativeScoreMaterialGroup> authoredClock;
    check("explicit_P_wins_over_fraction_cap_without_applying_velocity_twice",planNativeScoreMaterialClocks({authored},authoredClock,error)
        &&close(authored.scoreStart-authoredClock.front().targetBegin,.09)
        &&close(authoredClock.front().memberConsonants.front().targetConsonantSeconds,.09)
        &&authoredClock.front().memberConsonants.front().authoredVelocity&&authoredClock.front().memberConsonants.front().explicitPreutterance
        &&close(authored.consonantVelocity,134.5)&&close(authored.targetPreutterance,.09));
    auto fractional=shortMora;fractional.consonantVelocityKnown=true;fractional.consonantVelocity=134.5;
    std::vector<NativeScoreMaterialGroup> fractionalClock;
    check("explicit_fractional_velocity_formula_preserved_in_actual_C_receipt",planNativeScoreMaterialClocks({fractional},fractionalClock,error)
        &&close(fractionalClock.front().memberConsonants.front().targetConsonantSeconds,.15*backend::consonantVelocityScale(134.5))
        &&close(fractionalClock.front().memberConsonants.front().effectiveVelocity,134.5));

    // P is allowed inside C, and a shared owner may carry distinct velocities.
    // The old group-first/pre-P scalar would falsely stamp both members alike.
    auto memberA=first;memberA.materialRegionId="ca";memberA.connectedNextRegionId="cb";
    memberA.alignmentSeconds=.02;memberA.fixedDurationSeconds=.03;memberA.regionEndSeconds=.13;
    auto memberB=second;memberB.materialRegionId="cb";memberB.regionStartSeconds=.13;memberB.alignmentSeconds=.18;
    memberB.fixedDurationSeconds=.05;memberB.regionEndSeconds=.38;
    const auto memberRows=std::make_shared<const std::vector<SampleRegionSetting>>(std::vector<SampleRegionSetting>{memberA,memberB});
    auto nodeA=left,nodeB=right;nodeA.row=memberA;nodeA.regionId="ca";nodeA.completeRows=memberRows;nodeA.consonantVelocityKnown=false;
    nodeB.row=memberB;nodeB.regionId="cb";nodeB.completeRows=memberRows;nodeB.consonantVelocityKnown=true;nodeB.consonantVelocity=200;
    std::vector<NativeScoreMaterialGroup> memberClock;
    const bool memberOK=planNativeScoreMaterialClocks({nodeA,nodeB},memberClock,error)&&memberClock.size()==1&&memberClock.front().memberConsonants.size()==2;
    check("each_chain_member_exposes_its_own_actual_C_speed_not_group_first_P_ratio",memberOK
        &&close(memberClock.front().memberConsonants[0].targetConsonantSeconds,.03)
        &&close(memberClock.front().memberConsonants[0].effectiveVelocity,100)
        &&!memberClock.front().memberConsonants[0].authoredVelocity
        &&close(memberClock.front().memberConsonants[1].targetConsonantSeconds,.025)
        &&close(memberClock.front().memberConsonants[1].effectiveVelocity,200)
        &&memberClock.front().memberConsonants[1].authoredVelocity);

    // Existing PCM evidence is projected through the clock. Zero F0 is never
    // consulted; quiet whisper/legitimate Japanese UV is not digital silence.
    NativeMaterialRmsProfile whisper;whisper.durationSeconds=.5;whisper.frameSeconds=.005;whisper.rms.assign(100,1.e-5f);
    const auto uvBudget=clockOK?nativeScoreArticulationBudget(left,isolated.front(),&whisper):NativeArticulationBudget{};
    check("quiet_whisper_and_full_UV_have_usable_PCM_support_without_voiced_F0",uvBudget.usable()&&uvBudget.supportMeasured
        &&close(uvBudget.targetSupportSeconds,.2)&&close(uvBudget.longestTargetSupportSeconds,.2)&&!uvBudget.kernelKnown);
    auto uv=metric();uv.pitchSupport.status=NativePitchSupportStatus::fullUV;uv.pitchSupport.voicedFraction=0;uv.pitchSupport.unvoicedFraction=1;
    uv.pitchSupport.longestUnvoicedSeconds=.2;uv.articulation=uvBudget;auto uvCandidate=independentA;uvCandidate.perNote={uv};
    const auto onlyUV=A::plan({note("uv",.4)},{uvCandidate},{},5,options);
    check("legitimate_zero_F0_material_is_selected_not_silenced",onlyUV.ready&&onlyUV.steps.size()==1&&onlyUV.uncovered.empty());
    auto quietGap=whisper;for(std::size_t i=2;i<20;i+=3)quietGap.rms[i]=0;
    const auto fragmented=clockOK?nativeScoreArticulationBudget(left,isolated.front(),&quietGap):NativeArticulationBudget{};
    check("disconnected_support_cannot_accumulate_into_one_contiguous_kernel",fragmented.supportMeasured&&fragmented.targetSupportSeconds>.03
        &&fragmented.longestTargetSupportSeconds<.021&&!fragmented.usable());
    auto silent=whisper;silent.rms.assign(100,0);
    const auto absent=clockOK?nativeScoreArticulationBudget(left,isolated.front(),&silent):NativeArticulationBudget{};
    check("actual_digital_silence_has_no_fabricated_support",absent.supportMeasured&&absent.targetSupportSeconds==0&&!absent.usable());

    // OFF's exact OTO winner list belongs to the adapter. No new alternatives,
    // pitch/PCM taste or continuity reward may replace a preselected winner.
    A::Options off=options;off.automaticContinuity=false;off.continuityBonus=off.sourceSwitchPenalty=off.seamPenalty=0;
    off.preferCapabilityTiers=false;
    const auto offPlan=A::plan({note("off-a",.4),note("off-ga",.6,"g")},{independentA,independentGa},{bridge},5,off);
    check("off_preselected_original_winners_and_real_bridge_are_unchanged",offPlan.ready&&offPlan.steps.size()==2
        &&offPlan.steps[0].entryIndices==independentA.entryIndices&&offPlan.steps[1].entryIndices==independentGa.entryIndices
        &&offPlan.steps[1].incomingBridge&&offPlan.steps[1].incomingBridge->bridgeId==bridge.id);
    auto wrong=independentGa;wrong.leadingConsonant="k";wrong.nucleusVowel="i";
    auto cover=options;cover.coverEveryScoredNote=true;
    const auto wrongPlan=A::plan({note("a",.4),note("ga",.6,"g")},{independentA,wrong},{},5,cover);
    check("coverage_policy_cannot_accept_wrong_phones_as_blanket_gap_fallback",!wrongPlan.ready&&!wrongPlan.uncovered.empty());
    auto missingC=independentGa;missingC.requiresIncomingBridge=true;
    const auto bodyPlan=A::plan({note("a",.4),note("ga",.6,"g")},{independentA,missingC},{},5,cover);
    check("coverage_policy_never_relabels_a_requires_bridge_V_body_as_full_CV",!bodyPlan.ready&&!bodyPlan.uncovered.empty());

    log+="checks="+String(checks)+"\n";if(output.createDirectory().failed())return false;
    return output.getChildFile("native-articulation-budget-smoke.txt").replaceWithText(log)&&ok;
}
}
