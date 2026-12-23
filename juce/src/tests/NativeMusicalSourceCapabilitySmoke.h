#pragma once
#include "../NativeAutoMaterialPlan.h"
#include <iostream>
#include <juce_cryptography/juce_cryptography.h>
namespace hachi
{
inline bool runNativeMusicalSourceCapabilitySmoke(const juce::File& output)
{
    namespace A=native_auto_material;output.createDirectory();bool ok=true;juce::String log;
    const auto check=[&](const char* name,bool pass){ok&=pass;log+=juce::String(pass?"PASS ":"FAIL ")+name+"\n";std::cout<<name<<"="<<pass<<std::endl;};
    struct Point{double sourceSeconds=0;float midi=0,withoutVibratoMidi=0;bool voiced=true;bool operator==(const Point&) const=default;};
    const auto grid=[](double seconds,const std::function<double(double)>& baseline,double vibrato)
    {std::vector<Point> p;for(int i=0;i<=int(std::floor(seconds/.005+1.e-7));++i){const auto t=i*.005,b=baseline(t);p.push_back({t,float(b+vibrato*std::sin(t*juce::MathConstants<double>::twoPi*5)),float(b),true});}return p;};
    const auto linear=[](double t){return t;};
    auto multi=grid(2.64,[](double t){return t<.13?68.:74.49;},.2);
    auto steady=grid(.65,[](double){return 70.;},2.2);const auto multiBefore=multi,steadyBefore=steady;
    const std::vector<A::MusicalSourceNoteSpan> sourceNotes{{0,.13,68.},{.13,2.64,74.49}};
    const auto bad=A::assessMusicalSourceCapability(multi,{0,2.64,{},{}},sourceNotes,linear,A::MusicalSourceIntent::retainedHeld,true);
    const auto good=A::assessMusicalSourceCapability(steady,{0,.65,{},{}},{{0,.65,70.}},linear,A::MusicalSourceIntent::retainedHeld,true);
    check("substantive_source_slur_is_held_incompatible_not_unsafe_audio",bad.capability==A::MusicalSourceCapability::incompatible&&bad.reason==A::MusicalCapabilityReason::substantiveSourceMultiNote&&bad.substantiveSourceNotes==2);
    check("stable_slow_baseline_with_wide_raw_vibrato_supports_held",good.capability==A::MusicalSourceCapability::compatible&&good.slowBaselineExcursionSemitones&&*good.slowBaselineExcursionSemitones<.001);
    A::ScoreNote note;note.id="generic-held-note";note.label="custom-vowel";note.durationSeconds=2.64;note.midi=75;note.musicalIntent=A::MusicalSourceIntent::retainedHeld;
    const auto candidate=[](const char* id,double duration,const A::MusicalCapabilityAssessment& capability)
    {A::Candidate c;c.id=c.sourceIdentity=id;c.geometryVerified=true;c.noteCount=1;c.entryIndices={0};A::Metrics m;m.durationSeconds=duration;m.toneMidi=75;m.musicalCapability=capability;c.perNote={m};return c;};
    const auto longSlur=candidate("exact_duration_slur",2.64,bad),shortVibrato=candidate("shorter_stable_wide_vibrato",.65,good);
    const auto held=A::plan({note},{longSlur,shortVibrato},{},1);
    check("held_eligibility_precedes_duration_and_continuity",held.ready&&held.steps.size()==1&&held.steps[0].candidateId==shortVibrato.id&&!longSlur.perNote[0].unsafe);
    note.musicalIntent=A::MusicalSourceIntent::expressive;const auto expressive=A::plan({note},{longSlur,shortVibrato},{},1);
    check("same_slur_remains_selectable_for_explicit_expressive_intent",expressive.ready&&expressive.steps[0].candidateId==longSlur.id);
    note.musicalIntent=A::MusicalSourceIntent::authoredPitch;check("authored_pitch_not_subject_to_retained_held_qualification",A::plan({note},{longSlur},{},1).ready);
    auto low=grid(.5,[](double){return 40.;},.4);
    const auto lowAssessment=A::assessMusicalSourceCapability(low,{0,.5,{},{}},{{0,.5,40.}},linear,A::MusicalSourceIntent::retainedHeld,true);
    note.midi=80;note.musicalIntent=A::MusicalSourceIntent::retainedHeld;auto transposed=candidate("arbitrary_register",.5,lowAssessment);transposed.perNote[0].toneMidi=40;
    check("absolute_transposition_is_not_a_musical_shape_failure",lowAssessment.capability==A::MusicalSourceCapability::compatible&&A::plan({note},{transposed},{},1).ready);
    auto uv=steady;for(auto& p:uv)p.voiced=false;
    const auto uvAssessment=A::assessMusicalSourceCapability(uv,{0,.65,{},{}},{},linear,A::MusicalSourceIntent::retainedHeld,true);
    check("full_UV_is_unknown_not_bad_or_filled",uvAssessment.capability==A::MusicalSourceCapability::unknown&&A::musicalSourceEligible(A::MusicalSourceIntent::retainedHeld,uvAssessment));
    const auto release=A::assessMusicalSourceCapability(uv,{0,.65,{},{}},{},linear,A::MusicalSourceIntent::vowelRelease,true);
    check("explicit_vowel_release_preserves_UV_and_is_not_held",release.reason==A::MusicalCapabilityReason::notRequested&&A::musicalSourceEligible(A::MusicalSourceIntent::vowelRelease,bad));
    auto sparse=grid(.5,[](double){return 70.;},0);for(std::size_t i=0;i<sparse.size();++i)sparse[i].sourceSeconds=i*.02;
    const auto gap=A::assessMusicalSourceCapability(sparse,{0,1.6,{},{}},{},linear,A::MusicalSourceIntent::retainedHeld,true);
    check("source_grid_gap_is_unknown_not_interpolated_evidence",gap.capability==A::MusicalSourceCapability::unknown&&gap.reason==A::MusicalCapabilityReason::sourceGapOrUV);
    A::MusicalCapabilityConfig cap;cap.maximumSourcePoints=8;
    const auto capped=A::assessMusicalSourceCapability(steady,{0,.65,{},{}},{},linear,A::MusicalSourceIntent::retainedHeld,true,cap);
    check("budget_overflow_is_unknown_not_partial_pass",capped.capability==A::MusicalSourceCapability::unknown&&capped.reason==A::MusicalCapabilityReason::budgetExceeded);
    const auto absent=A::assessMusicalSourceCapability(steady,{0,.65,{},{}},{},linear,A::MusicalSourceIntent::retainedHeld,false);
    check("unverified_reference_cannot_qualify_or_condemn_source",absent.capability==A::MusicalSourceCapability::unknown&&absent.reason==A::MusicalCapabilityReason::unverifiedReference);
    auto edges=grid(1.,[](double t){return t<.06?65.:t>.94?80.:72.;},2.5);
    const auto protectedClock=[](double s){return s<.06?s:s<=.94?.06+(s-.06)*3.:2.70+(s-.94);};
    const auto kernel=A::assessMusicalSourceCapability(edges,{0,1.,.06,.94},{{0,.06,65.},{.06,.94,72.},{.94,1.,80.}},protectedClock,A::MusicalSourceIntent::retainedHeld,true);
    check("kernel_uses_real_elastic_body_not_fixed_attack_release_or_raw_vibrato",kernel.capability==A::MusicalSourceCapability::compatible&&std::abs(kernel.protectedTargetSeconds-.12)<1.e-7);
    const auto centralOnly=A::assessMusicalSourceCapability(multi,{.264,2.376,{},{}},{},linear,A::MusicalSourceIntent::retainedHeld,true);
    check("early_130ms_source_note_not_hidden_by_central80_percent",centralOnly.capability==A::MusicalSourceCapability::compatible&&bad.capability==A::MusicalSourceCapability::incompatible);
    auto drift=grid(.5,[](double t){return 69.+t*9.;},.4);
    const auto slow=A::assessMusicalSourceCapability(drift,{0,.5,{},{}},{{0,.5,70.}},linear,A::MusicalSourceIntent::retainedHeld,true);
    check("single_annotation_note_cannot_hide_observed_large_slow_baseline_drift",slow.capability==A::MusicalSourceCapability::incompatible&&slow.reason==A::MusicalCapabilityReason::slowBaselineMismatch);
    const auto boundary=A::assessMusicalSourceCapability(steady,{0,.65,{},{}},{{0,.00129,90.},{.00129,.65,70.}},linear,A::MusicalSourceIntent::retainedHeld,true);
    check("tiny_annotation_overlap_is_not_a_substantive_second_note",boundary.capability==A::MusicalSourceCapability::compatible&&boundary.substantiveSourceNotes==1);
    auto slurUvTail=multi;for(auto& p:slurUvTail)if(p.sourceSeconds>2.50)p.voiced=false;const auto slurUvBefore=slurUvTail;
    const auto slurWithTail=A::assessMusicalSourceCapability(slurUvTail,{0,2.64,{},{}},sourceNotes,linear,A::MusicalSourceIntent::retainedHeld,true);
    check("UV_tail_does_not_erase_two_positive_source_note_runs",slurWithTail.capability==A::MusicalSourceCapability::incompatible&&slurWithTail.reason==A::MusicalCapabilityReason::substantiveSourceMultiNote&&slurWithTail.substantiveSourceNotes==2);
    auto driftUv=drift;for(auto& p:driftUv)if(p.sourceSeconds>.355)p.voiced=false;const auto driftUvBefore=driftUv;
    const auto driftWithTail=A::assessMusicalSourceCapability(driftUv,{0,.5,{},{}},{{0,.5,70.}},linear,A::MusicalSourceIntent::retainedHeld,true);
    check("UV_tail_does_not_erase_observed_355ms_slow_drift",driftWithTail.capability==A::MusicalSourceCapability::incompatible&&driftWithTail.reason==A::MusicalCapabilityReason::slowBaselineMismatch);
    auto stableUv=steady;for(auto& p:stableUv)if(p.sourceSeconds>.50)p.voiced=false;
    const auto stableWithTail=A::assessMusicalSourceCapability(stableUv,{0,.65,{},{}},{{0,.65,70.}},linear,A::MusicalSourceIntent::retainedHeld,true);
    check("stable_observed_run_with_unsupported_tail_is_only_unknown",stableWithTail.capability==A::MusicalSourceCapability::unknown&&stableWithTail.reason==A::MusicalCapabilityReason::sourceGapOrUV);
    auto plateaus=grid(1.,[](double t){return t<.45?68.:72.;},.3);for(auto& p:plateaus)if(p.sourceSeconds>=.4&&p.sourceSeconds<.5)p.voiced=false;
    const auto conflict=A::assessMusicalSourceCapability(plateaus,{0,1.,{},{}},{{0,1.,70.}},linear,A::MusicalSourceIntent::retainedHeld,true);
    check("separately_supported_pitches_conflict_without_cross_UV_median",conflict.capability==A::MusicalSourceCapability::incompatible&&conflict.reason==A::MusicalCapabilityReason::observedSupportedPitchConflict);
    auto substantialHead=grid(1.,[](double t){return t<.13?65.:72.;},2.5);
    const auto fixedMusic=A::assessMusicalSourceCapability(substantialHead,{0,1.,.13,.94},{{0,.13,65.},{.13,1.,72.}},linear,A::MusicalSourceIntent::retainedHeld,true);
    check("fixed_130ms_substantive_second_music_note_is_not_a_short_phonetic_edge",fixedMusic.capability==A::MusicalSourceCapability::incompatible&&fixedMusic.reason==A::MusicalCapabilityReason::substantiveSourceMultiNote);
    check("same_fixed_music_note_still_selectable_for_expressive_intent",A::musicalSourceEligible(A::MusicalSourceIntent::expressive,fixedMusic));
    check("UV_tail_flags_and_all_original_source_values_never_filled_or_removed",slurUvTail==slurUvBefore&&driftUv==driftUvBefore);
    auto dominantHead=grid(.24,[](double t){return t<.125?69.:64.;},2.4);const auto dominantBefore=dominantHead;
    const auto dominantHash=juce::SHA256(dominantHead.data(),dominantHead.size()*sizeof(Point)).toHexString();
    const auto shortHeld=A::assessMusicalSourceCapability(dominantHead,{0,.24,.125,.23},{{0,.24,64.}},linear,A::MusicalSourceIntent::retainedHeld,true);
    check("125ms_fixed_head_dominates_240ms_held_note_and_cannot_hide_behind_kernel",shortHeld.capability==A::MusicalSourceCapability::incompatible&&shortHeld.reason==A::MusicalCapabilityReason::dominantProtectedEdgeMismatch&&shortHeld.protectedTargetFraction>.5);
    const auto longClock=[](double s){return s<=.125?s:s<=.23?.125+(s-.125)*(2.115/.105):2.24+(s-.23);};
    const auto longHeld=A::assessMusicalSourceCapability(dominantHead,{0,.24,.125,.23},{{0,.24,64.}},longClock,A::MusicalSourceIntent::retainedHeld,true);
    check("same_source_head_small_fraction_of_2250ms_target_keeps_accepted_long_note_policy",longHeld.capability==A::MusicalSourceCapability::compatible&&longHeld.protectedTargetFraction<.1);
    const auto halfClock=[](double s){return s<=.125?s:s<=.23?.125+(s-.125)*(.135/.105):.26+(s-.23);};
    const auto half=A::assessMusicalSourceCapability(dominantHead,{0,.24,.125,.23},{{0,.24,64.}},halfClock,A::MusicalSourceIntent::retainedHeld,true);
    check("exact_50_percent_protected_target_boundary_does_not_trigger",half.capability==A::MusicalSourceCapability::compatible&&std::abs(half.protectedTargetFraction-.5)<1.e-8);
    auto shortEdges=grid(.18,[](double){return 64.;},.4);
    const auto shortEdgeUnknown=A::assessMusicalSourceCapability(shortEdges,{0,.18,.05,.13},{{0,.18,64.}},linear,A::MusicalSourceIntent::retainedHeld,true);
    check("dominant_total_fixed_fraction_without_80ms_edge_evidence_is_unknown",shortEdgeUnknown.capability==A::MusicalSourceCapability::unknown&&shortEdgeUnknown.reason==A::MusicalCapabilityReason::sourceGapOrUV);
    auto uvHead=dominantHead;for(auto& p:uvHead)if(p.sourceSeconds<.125)p.voiced=false;const auto uvHeadBefore=uvHead;
    const auto edgeUv=A::assessMusicalSourceCapability(uvHead,{0,.24,.125,.23},{{0,.24,64.}},linear,A::MusicalSourceIntent::retainedHeld,true);
    check("dominant_fixed_UV_edge_stays_unknown_without_fake_pitch",edgeUv.capability==A::MusicalSourceCapability::unknown&&edgeUv.reason==A::MusicalCapabilityReason::sourceGapOrUV);
    auto sameRegister=grid(.23,[](double){return 40.;},3.5);
    const auto registerOk=A::assessMusicalSourceCapability(sameRegister,{0,.23,.125,.23},{{0,.23,40.}},linear,A::MusicalSourceIntent::retainedHeld,true);
    check("dominant_fixed_timing_alone_large_register_and_wide_raw_vibrato_not_penalized",registerOk.capability==A::MusicalSourceCapability::compatible);
    for(const auto intent:{A::MusicalSourceIntent::expressive,A::MusicalSourceIntent::authoredPitch,A::MusicalSourceIntent::vowelRelease})
    {const auto bypass=A::assessMusicalSourceCapability(dominantHead,{0,.24,.125,.23},{{0,.24,64.}},linear,intent,true);
     check("nonheld_intent_keeps_existing_policy_despite_dominant_head",bypass.reason==A::MusicalCapabilityReason::notRequested&&A::musicalSourceEligible(intent,shortHeld));}
    check("new_edge_qualification_never_changes_any_raw_source_bytes_or_UV",dominantHead==dominantBefore&&uvHead==uvHeadBefore&&juce::SHA256(dominantHead.data(),dominantHead.size()*sizeof(Point)).toHexString()==dominantHash);
    check("raw_source_grid_vibrato_and_baseline_never_rewritten",multi==multiBefore&&steady==steadyBefore);
    return output.getChildFile("musical-source-capability.txt").replaceWithText(log)&&ok;
}
}
