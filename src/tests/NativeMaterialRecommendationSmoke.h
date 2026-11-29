#pragma once
#include "../NativeAutoMaterialPlan.h"
#include <iostream>
namespace hachi
{
inline bool runNativeMaterialRecommendationSmoke(const juce::File& output)
{
    namespace A=native_auto_material;output.createDirectory();bool ok=true;juce::String log;
    const auto check=[&](const char* name,bool pass){ok&=pass;log+=juce::String(pass?"PASS ":"FAIL ")+name+"\n";std::cout<<name<<"="<<pass<<std::endl;};
    A::ScoreNote note;note.id="not-a-song-id";note.label="custom-phone";note.midi=75;note.durationSeconds=.75;
    const auto candidate=[&](const char* id,double source,double target,double pitch,std::optional<double> clarity)
    {A::Candidate c;c.id=id;c.sourceIdentity=id;c.geometryVerified=true;c.noteCount=1;c.entryIndices={0};A::Metrics m;m.durationSeconds=source;m.sourceElasticSeconds=source;m.targetElasticSeconds=target;m.toneMidi=pitch;m.phoneticClarity=clarity;c.perNote={m};return c;};
    auto shortAttack=candidate("pitch-perfect-tiny-vowel",.0357,.7005,75,{}),clearLong=candidate("duration-fit",.65,.7005,66,{});
    auto plan=A::plan({note},{shortAttack,clearLong},{},1);
    check("duration_elastic_budget_beats_perfect_pitch",plan.ready&&plan.steps.size()==1&&plan.steps[0].candidateId==clearLong.id);
    const auto a=A::metricRecommendation(shortAttack.perNote[0],75,.75),b=A::metricRecommendation(clearLong.perNote[0],75,.75);
    check("shared_rank_reports_actual_19x_not_whole_sample",a.duration>b.duration&&A::recommendationLess(b,a));
    auto unclear=candidate("unclear-shortcut",.7005,.7005,75,.1),clear=candidate("clear-longer-fit",.55,.7005,40,.95);
    plan=A::plan({note},{unclear,clear},{},1);
    check("explicit_fit_first_policy_does_not_buy_35semitone_shift_for_soft_clarity",plan.ready&&plan.steps[0].candidateId==unclear.id);
    check("unknown_clarity_stays_optional_not_confidence_one",!shortAttack.perNote[0].phoneticClarity&&!shortAttack.perNote[0].quality);
    A::ScoreNote second=note;second.id="other-note";second.startSeconds=.75;
    auto badChain=shortAttack;badChain.id="bad-chain-huge-continuity";badChain.kind=A::Kind::Chain;badChain.noteCount=2;badChain.entryIndices={0,0};badChain.perNote={shortAttack.perNote[0],shortAttack.perNote[0]};badChain.chainVerified=true;
    auto left=clearLong;left.id="good-left";auto right=clearLong;right.id="good-right";right.firstNote=1;
    right.sourceIdentity=left.sourceIdentity;right.continuousPredecessorIds={left.id};
    A::Options policy;policy.continuityBonus=1.e6;policy.preferCapabilityTiers=false;
    plan=A::plan({note,second},{badChain,left,right},{},1,policy);
    check("million_continuity_bonus_cannot_override_vowel_duration",plan.ready&&plan.steps.size()==2&&plan.steps[0].candidateId==left.id&&plan.steps[1].candidateId==right.id);
    policy.exactCandidateThreshold=0;policy.topKPerPositionAndKind=1;
    // The 19x source is hard-excluded BEFORE Top-K, so it cannot prove that
    // pruning is approximate. Compete two eligible sources under fit-first:
    // pitch + actual elastic fit + convex stretch all precede continuity/bonus.
    const auto eligibleShort=candidate("eligible-short",.45,.7005,75,{});
    const auto unpruned=A::plan({note},{eligibleShort,clearLong},{},1);
    plan=A::plan({note},{eligibleShort,clearLong},{},1,policy);
    check("TopK_uses_same_priority_before_DP",plan.ready&&plan.approximate&&unpruned.ready
        &&plan.steps[0].candidateId==unpruned.steps[0].candidateId&&plan.steps[0].candidateId==eligibleShort.id);
    const auto projected=A::metricRecommendation(eligibleShort.perNote[0],75,.75);
    check("fit_is_independent_sort_projection_not_double_charged_total",projected.fit>0&&std::abs(projected.total()-A::metricCost(eligibleShort.perNote[0],75,.75))<1.e-9);
    auto unknown=candidate("unknown-not-unison",.7005,.7005,75,{});unknown.perNote[0].sourcePitchCompatibility=true;unknown.perNote[0].unknownMeasuredPitch=true;
    auto knownSix=candidate("measured-six-semitones",.7005,.7005,81,{});knownSix.perNote[0].sourcePitchCompatibility=true;knownSix.perNote[0].unknownMeasuredPitch=false;
    const auto unknownRank=A::metricRecommendation(unknown.perNote[0],75,.75),knownRank=A::metricRecommendation(knownSix.perNote[0],75,.75);
    const auto fitEvidence=juce::String("FIT_EVIDENCE unknownFit=")+juce::String(unknownRank.fit,6)+" unknownMeasured="+juce::String(unknown.perNote[0].unknownMeasuredPitch?1:0)
        +" known6stFit="+juce::String(knownRank.fit,6)+" known6stUnknownMeasured="+juce::String(knownSix.perNote[0].unknownMeasuredPitch?1:0);
    log+=fitEvidence+"\n";std::cout<<fitEvidence<<std::endl;
    check("unknown_measured_pitch_not_fake_zero_delta_or_cheaper_than_known_6st",unknownRank.fit>knownRank.fit);
    auto invalid=clearLong;invalid.id="nonfinite-budget";invalid.perNote[0].sourceElasticSeconds=std::numeric_limits<double>::quiet_NaN();
    plan=A::plan({note},{invalid},{},1);
    check("nonfinite_elastic_budget_rejected",!plan.ready&&!plan.diagnostics.empty());
    return output.getChildFile("recommendation-priority.txt").replaceWithText(log)&&ok;
}
}
