#pragma once
#include "../NativeAutoMaterialPitchModes.h"
#include "../NativeVirtualPitchPlan.h"
#include "../NativeVirtualSinglePitch.h"
#include <juce_cryptography/juce_cryptography.h>
#include <iostream>
#include <cmath>
#include <limits>

namespace hachi
{
// Free entry for the parent's unified build/CLI. Planning/source-fact regression,
// NOT an acoustic-output or listening pass; actual bad-note WAV/F0 is separate.
inline bool runNativeAutoGlidePitchGuardSmoke(const juce::File& output)
{
    if(output.createDirectory().failed())return false;
    bool ok=true;juce::String log,error;
    const auto check=[&](const char* name,bool pass){ok&=pass;log+=juce::String(name)+"="+(pass?"PASS":"FAIL")+" | "+error+"\n";error.clear();};
    const auto clip=[&](juce::String id,double from,double duration,float midi,bool bridge=false)
    {
        ClipData c;c.id="owner-"+id;c.sourceFile=output.getChildFile(id+".wav");c.startSeconds=from;
        c.durationSeconds=c.sourceDurationSeconds=duration;c.sourceTimeMap={{0,0},{duration,duration}};
        NoteData n;n.id=id;n.label=id;n.durationSeconds=duration;n.midiNote=n.sourceMidiCenter=midi;
        n.sourcePitchMeasured=true;n.materialTargetPitchLocked=n.nativeSourceTrendTranspose=true;
        n.drift=n.modulation=1;n.utauAutoPitchTransition=false;
        for(int i=0;i<=int(std::ceil(duration/.005));++i)
        {const auto t=std::min(duration,i*.005);if(n.contour.empty()||t>n.contour.back().timeSeconds)n.contour.push_back({t,0,0,!bridge});}
        if(bridge){n.pronunciationKind=PronunciationKind::transition;n.nativeUnpitched=true;n.nativeTransition=NativeTransitionShape{1,.07,"explicit-source-middle"};}
        c.notes={n};return c;
    };
    TrackData track;track.id="guard-track";track.trackType=TrackType::hachi;track.pitchAlgorithm=PitchAlgorithm::world;track.compose=true;
    track.clips={clip("ka",39.63,.24,63),clip("typed-bridge",39.6882,.1818,91,true),clip("ge",39.87,.24,63)};
    NativeVirtualGroup group;group.id="guard-route";group.trackId=track.id;group.orderedNoteIds={"ka","typed-bridge","ge"};group.automaticPitch=true;group.pitchDurationSeconds=.1;
    NativeVirtualConnectionPlan geometry;
    const auto valid=planNativeVirtualConnection(track,group.orderedNoteIds,geometry,error);
    check("real_typed_geometry",valid);
    const auto guarded=[&](const TrackData& t){return planNativeVirtualPitch(t,group,geometry,
        -std::numeric_limits<double>::infinity(),std::numeric_limits<double>::infinity(),true);};
    const auto stable=guarded(track);
    check("supported_flat_ordinary_targets_generate_existing_plan",valid&&stable.active&&stable.points.size()>2);
    bool flat=stable.active;for(const auto& p:stable.points)flat&=std::abs(p.targetMidi-63.f)<1.e-5f;
    check("typed_bridge_91_is_never_a_third_target",flat);
    auto bad=track;
    for(auto& p:bad.clips[0].notes[0].contour)p.relativeCents=p.withoutVibratoCents=p.timeSeconds<.100?680.f:0.f;
    for(auto& p:bad.clips[2].notes[0].contour)p.relativeCents=p.withoutVibratoCents=p.timeSeconds<.100?400.f:0.f;
    const auto sourceFingerprint=[](const TrackData& t){juce::MemoryOutputStream b;for(const auto& c:t.clips){b.writeString(c.id);for(const auto& m:c.sourceTimeMap){b.writeDouble(m.targetSeconds);b.writeDouble(m.sourceSeconds);}for(const auto& n:c.notes){b.writeFloat(n.midiNote);b.writeFloat(n.sourceMidiCenter);for(const auto& p:n.contour){b.writeDouble(p.timeSeconds);b.writeFloat(p.relativeCents);b.writeFloat(p.withoutVibratoCents);b.writeBool(p.voiced);b.writeBool(p.hasManualTarget);}}}return juce::SHA256(b.getData(),b.getDataSize()).toHexString();};
    // Real wa->hi failure: the incoming full CV is already the dominant audio
    // contributor while wa still owns the score body. Its held shared edge is
    // 64, but wa's raw source detail reaches 74.85 outside every glide window.
    auto overlap=track;overlap.clips.erase(overlap.clips.begin()+1);
    for(auto& p:overlap.clips[0].notes[0].contour)p.relativeCents=p.withoutVibratoCents=1185.f;
    NativeVirtualConnectionPlan overlapPlan;
    overlapPlan.members={{"ka",{},{},{},{},{},39.63,39.87,0,false},
        {"ge",{},{},{},{},{},39.70,40.11,0,false}};
    overlapPlan.contributionMembers=overlapPlan.members;
    overlapPlan.contributionRanges={{0,0},{1,1}};
    overlapPlan.handovers={{"ka","ge",39.70,39.87,false}};
    SharedPitchLines overlapLines;
    const auto constantLine=[](float midi){auto line=std::make_shared<SharedPitchLine>();
        line->pieces.push_back({39.63,{{39.63,midi,PitchCurveShape::linear},{40.11,midi,PitchCurveShape::linear}}});return line;};
    overlapLines.byNote["ka"].line=constantLine(74.85f);
    overlapLines.byNote["ge"].line=constantLine(64.f);
    const auto overlapBefore=sourceFingerprint(overlap);
    const auto baselineSingle=nativeVirtualContinuityCurves(overlap,"overlap-route",overlapPlan,overlapLines);
    const auto sampleSingle=[](const auto& cs,double t){return cs.empty()||!cs.front().active?-1000.f:evaluatePitchCurve(cs.front().points,t);};
    check("incoming_preutterance_reproduces_dominant_physical_contribution",
        nativeVirtualMemberContribution(overlapPlan,1,39.85)>nativeVirtualMemberContribution(overlapPlan,0,39.85));
    check("nominal_Mod100_body_wins_over_incoming_physical_weight",
        std::abs(sampleSingle(baselineSingle,39.85)-74.85f)<1.e-5f);
    check("exact_nominal_seam_is_right_owned",sampleSingle(baselineSingle,39.87)==64.f);
    // Explicit local curves retain precedence and half-open right restoration.
    overlapLines.byNote["ge"].connectionPitchWindows={{39.84,39.86}};
    const auto localSingle=nativeVirtualContinuityCurves(overlap,"overlap-route",overlapPlan,overlapLines);
    check("explicit_local_window_overrides_nominal_body",sampleSingle(localSingle,39.85)==64.f);
    check("local_window_end_restores_unchanged_source_target",
        std::abs(sampleSingle(localSingle,39.86)-74.85f)<1.e-5f);
    check("ownership_planning_retains_source_contour_UV_clock_and_score",sourceFingerprint(overlap)==overlapBefore);
    const auto before=sourceFingerprint(bad);auto historical=bad;
    for(auto& c:historical.clips)for(auto& n:c.notes)n.nativeSourceTrendTranspose=false; // reproduce the historical unguarded policy only
    const auto legacy=planNativeVirtualPitch(historical,group,geometry);const auto safe=guarded(bad);
    const auto application=planNativeVirtualPitch(bad,group,geometry);
    check("ordinary_application_auto_uses_same_reliable_source_policy",!application.active&&application.issue==safe.issue);
    check("legacy_fixture_reproduces_high_onset_spread",legacy.active&&evaluatePitchCurve(legacy.points,39.75)>67.f);
    check("unsupported_body_anchor_skips_with_specific_reason",!safe.active&&safe.issue.contains("Mod100 automatic glide skipped")&&safe.issue.contains("body anchor"));
    check("skip_keeps_all_source_residual_and_UV_and_clock",sourceFingerprint(bad)==before&&bad.clips[0].notes[0].contour.front().relativeCents==680.f);
    auto earlyUV=track;for(auto& p:earlyUV.clips[0].notes[0].contour)if(p.timeSeconds<.11)p.voiced=false;
    const auto earlyUVBefore=sourceFingerprint(earlyUV);const auto lateSupported=guarded(earlyUV);
    check("irrelevant_early_UV_does_not_remove_a_supported_late_seam_anchor",lateSupported.active&&sourceFingerprint(earlyUV)==earlyUVBefore);
    auto uv=track;for(auto& p:uv.clips[0].notes[0].contour)if(p.timeSeconds>.15)p.voiced=false;
    const auto uvBefore=sourceFingerprint(uv);const auto uvPlan=guarded(uv);
    check("missing_late_anchor_support_never_expands_glide_back_into_early_body",!uvPlan.active&&sourceFingerprint(uv)==uvBefore);
    auto slope=track;
    // Stable measured target, but a local +12st/s tangent at the desired left
    // endpoint would make a same-height Hermite arch with no source-body support.
    for(auto& p:slope.clips[0].notes[0].contour)if(p.timeSeconds>=.015&&p.timeSeconds<=.020)p.relativeCents=p.withoutVibratoCents=float((p.timeSeconds-.015)*1200.);
    const auto sloped=guarded(slope);
    bool inBody=true;if(sloped.active)for(const auto& p:sloped.points)inBody&=std::abs(p.targetMidi-63.f)<=1.e-4f;
    check("no_unproven_Hermite_overshoot_is_persisted",inBody&&(!sloped.active||sloped.points.size()>2));
    NativeVirtualGroup explicitGroup=group,encoded;explicitGroup.automaticPitch=false;
    const std::vector<PitchCurveEditPoint> controls={{39.75,63,PitchCurveShape::linear},{39.99,63,PitchCurveShape::linear}};
    check("manual_V2_endpoint_codec_remains_original_authority",prepareNativeVirtualPitchCurve(track,explicitGroup,geometry,controls,encoded,error));
    const auto decoded=planNativeVirtualPitch(track,encoded,geometry);
    check("manual_codec_round_trip_not_guarded_or_rewritten",decoded.active&&std::abs(evaluatePitchCurve(decoded.points,39.8)-63.f)<1.e-5f);
    // Stay below the independent 7st codec limit so this specifically tests
    // rejection of unsupported ordinary BODY targets, not the musical-span gate.
    auto wrong=controls;wrong.insert(wrong.begin()+1,{39.8,69.8f,PitchCurveShape::linear});
    NativeVirtualGroup badEncoded;
    const auto badEncodedReady=prepareNativeVirtualPitchCurve(track,explicitGroup,geometry,wrong,badEncoded,error);
    ProjectData broken;broken.tracks={track};broken.nativeVirtualGroups={badEncoded};
    NativeAutoMaterialPitchModes::Report preparation,proof;preparation.attemptedPairs=1;
    const auto falselyPassed=badEncodedReady&&NativeAutoMaterialPitchModes::verify(broken,track.id,
        NativeAutoMaterialPitchModes::Mode::sourceTrendMod100,preparation,proof,error);
    check("finite_valid_endpoint_unsupported_6_8st_window_cannot_pass_verification",badEncodedReady&&!falselyPassed
        &&proof.checkedGlidePoints>=3&&proof.maximumGlideBodyOvershootCents>670&&error.contains("current ordinary endpoint targets"));
    // A source-complete V1 checkpoint can still carry sourceTrend=true
    // underneath frozen explicit PB. The temporary target shadow must not be
    // classified as a new natural-source glide after it clears those controls.
    ProjectData frozenV1;frozenV1.tracks={track};frozenV1.nativeVirtualGroups={group};
    auto& leftV1=frozenV1.tracks[0].clips[0].notes[0];auto& rightV1=frozenV1.tracks[0].clips[2].notes[0];
    const auto v1Origin=frozenV1.tracks[0].clips[0].startSeconds,v1Seam=frozenV1.tracks[0].clips[2].startSeconds;
    leftV1.durationSeconds=v1Seam-v1Origin;
    // One original global author line: the RIGHT-owned exact joint is 69 on
    // both frozen supports, while the absolute left-ULP remains 63. Avoid a
    // conflicting synthetic overlap caused by independently rounded .24s.
    leftV1.pitchControlPoints={{0,63,PitchCurveShape::linear},
        {std::nextafter(v1Seam,-std::numeric_limits<double>::infinity())-v1Origin,63,PitchCurveShape::linear},
        {v1Seam-v1Origin,69,PitchCurveShape::linear}};
    rightV1.pitchControlPoints={{0,69,PitchCurveShape::linear},{.100,69,PitchCurveShape::linear},
        {.105,64,PitchCurveShape::linear},{.24,64,PitchCurveShape::linear}};
    leftV1.nativePitchHandlesPlaced=leftV1.pitchSupportAuthored=rightV1.nativePitchHandlesPlaced=rightV1.pitchSupportAuthored=true;
    const auto originalPB=rightV1.pitchControlPoints;
    NativeAutoMaterialPitchModes::ConnectionOptions v1Options;v1Options.followImportedTarget=true;v1Options.requireChangingCurve=false;
    NativeAutoMaterialPitchModes::Report v1Connection,v1Verified;
    const auto v1Connected=NativeAutoMaterialPitchModes::connect(frozenV1,track.id,v1Options,v1Connection,error);
    check("V1_target_shadow_does_not_inherit_Mod100_policy",v1Connected&&v1Connection.virtualCurves>0);
    const auto& retainedPB=frozenV1.tracks[0].clips[2].notes[0].pitchControlPoints;bool samePB=originalPB.size()==retainedPB.size();
    if(samePB)for(std::size_t i=0;i<originalPB.size();++i)samePB&=originalPB[i].timeSeconds==retainedPB[i].timeSeconds&&originalPB[i].targetMidi==retainedPB[i].targetMidi;
    check("V1_sourceTrend_flag_and_authored_PB_remain_verbatim",samePB&&frozenV1.tracks[0].clips[2].notes[0].nativeSourceTrendTranspose);
    check("V1_new_window_preserves_complete_imported_target",v1Connected&&NativeAutoMaterialPitchModes::verify(frozenV1,track.id,
        NativeAutoMaterialPitchModes::Mode::importedUtauTarget,v1Connection,v1Verified,error)&&v1Verified.maximumOutsideGlideErrorCents<=.05);
    output.getChildFile("verification.txt").replaceWithText(log,false,false,nullptr);
    std::cout<<"native_auto_glide_pitch_guard="<<ok<<"|output="<<output.getFullPathName()<<std::endl;
    if(!ok)std::cerr<<log<<std::endl;return ok;
}
}
