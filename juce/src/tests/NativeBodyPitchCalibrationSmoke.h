#pragma once
#include "../NativeAutoMaterialPitchModes.h"
#include "../NativeBodyPitchCalibration.h"
#include "../AudioEngine.h"
#include "../NativeVirtualRenderPlan.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <iostream>

namespace hachi
{
inline bool runNativeBodyPitchCalibrationSmoke(const juce::File& output)
{
    using Modes=NativeAutoMaterialPitchModes;
    const auto root=output.getChildFile("native-body-pitch-"+juce::Uuid().toString());
    if(root.createDirectory().failed())return false;
    bool ok=true;juce::String log,error;
    const auto check=[&](const char* name,bool pass){ok&=pass;log+=juce::String(name)+"="+(pass?"PASS":"FAIL")+" | "+error+"\n";error.clear();};
    const auto wave=root.getChildFile("measured.wav");
    {
        juce::AudioBuffer<float> pcm(1,57600);double phase=0;
        for(int i=0;i<pcm.getNumSamples();++i){phase+=2*juce::MathConstants<double>::pi*220/48000;pcm.setSample(0,i,.1f*float(std::sin(phase)));}
        auto stream=wave.createOutputStream();juce::WavAudioFormat format;
        std::unique_ptr<juce::AudioFormatWriter> writer(stream?format.createWriterFor(stream.release(),48000,1,24,{},0):nullptr);
        check("actual_request_fixture_WAV",writer&&writer->writeFromAudioSampleBuffer(pcm,0,pcm.getNumSamples()));
    }
    const auto fixture=[&](int shape)
    {
        ProjectData data;TrackData track;track.id="body-track";track.trackType=TrackType::hachi;track.nativeNsfAudio=true;track.pitchAlgorithm=PitchAlgorithm::mld5;
        ClipData clip;clip.id="body-owner";clip.sourceFile=wave;clip.startSeconds=142.83;clip.durationSeconds=1;
        clip.sourceOffsetSeconds=.1;clip.sourceDurationSeconds=.9;clip.sourceTimeMap={{0,0},{.4,.25},{1,.9}};
        auto raw=std::make_shared<std::vector<NativeSourcePitchPoint>>();
        for(int i=0;i<=240;++i)
        {
            const auto s=i*.005;
            const auto trend=shape==0?1.6*(s-.6):shape==1?3*std::pow(s-.6,2)-.35:.32*std::sin(2*juce::MathConstants<double>::pi*5*s);
            const auto midi=float(61+trend+(s<.2?5:0)); // wrong global/body centre + high C/onset
            raw->push_back({s,midi,float(61+trend),!(s>=.85&&s<=.875)});
        }
        // Non-grid sharp corner: dropping raw knots would turn this 0.1ms
        // excursion into a 1/5ms ramp. It is expression, not a reason to flatten.
        raw->push_back({.54321,67.f,67.f,true});raw->push_back({.54331,61.f,61.f,true});
        std::sort(raw->begin(),raw->end(),[](const auto& a,const auto& b){return a.sourceSeconds<b.sourceSeconds;});
        clip.nativeSourcePitch=raw;clip.nativeSourcePitchComplete=true;
        NoteData note;note.id="ordinary";note.label="ka";note.durationSeconds=1;note.midiNote=64;note.sourceMidiCenter=55;
        note.sourcePitchMeasured=true;note.nativeSourceTrendTranspose=note.materialTargetPitchLocked=true;
        note.nativeScoreMaterialAligned=true;note.materialAudioId="audio";note.materialRegionId="row";
        note.materialSourceStartSeconds=note.nativeSourceStartSeconds=.1;note.materialSourceEndSeconds=note.nativeSourceEndSeconds=1;
        NativeSegment consonant;consonant.role=NativeSegmentRole::consonant;consonant.sourceStartSeconds=0;consonant.sourceEndSeconds=.1;
        NativeSegment vowel;vowel.role=NativeSegmentRole::vowel;vowel.sourceStartSeconds=.1;vowel.sourceEndSeconds=.9;
        note.nativeSegments={consonant,vowel};note.utauAutoPitchTransition=false;
        const auto clock=nativeClipClock(clip);
        for(int i=0;i<=200;++i){const auto t=i*.005;const auto ref=nativeReferencePitchAt(clip,.1+nativeSourceTimeAt(clock,t));
            note.contour.push_back({t,ref?(ref->midi-55)*100:0,ref?(ref->withoutVibratoMidi-55)*100:0,bool(ref&&ref->voiced)});}
        clip.notes={note};track.clips={clip};data.tracks={track};return data;
    };
    Modes::PrepareOptions aggressive;aggressive.modulationSlopeLimitSemitonesPerSecond=.001;aggressive.minimumModulation=.01;
    auto protocol=fixture(0);auto& unbound=protocol.tracks[0].clips[0];unbound.nativeSourcePitch.reset();unbound.nativeSourcePitchComplete=false;
    unbound.notes[0].sourcePitchMeasured=false;unbound.notes[0].pitchControlPoints={{0,70},{1,40}};unbound.notes[0].vibratoEnabled=true;
    Modes::Report deferred;
    check("preplacement_clears_protocol_and_defers_not_fabricates",Modes::prepare(protocol,"body-track",Modes::Mode::sourceBodyCenteredTrend,deferred,error,aggressive)
        &&protocol.tracks[0].clips[0].notes[0].contour.empty()&&protocol.tracks[0].clips[0].notes[0].pitchControlPoints.empty()
        &&protocol.tracks[0].clips[0].notes[0].drift==1&&protocol.tracks[0].clips[0].notes[0].modulation==1
        &&!protocol.tracks[0].clips[0].notes[0].vibratoEnabled&&deferred.unavailableBodyNotes==1);
    for(int shape=0;shape<3;++shape)
    {
        auto data=fixture(shape);const auto original=data;const auto raw=data.tracks[0].clips[0].nativeSourcePitch;
        Modes::Report prepared,verified;
        const bool ready=Modes::prepare(data,"body-track",Modes::Mode::sourceBodyCenteredTrend,prepared,error,aggressive);
        check(shape==0?"slow_rise_calibrated":shape==1?"U_expression_calibrated":"vibrato_calibrated",ready&&prepared.calibratedBodyNotes==1
            &&prepared.bodyCalibrations[0].correctionCents < -500&&prepared.bodyCalibrations[0].reliableVSeconds>=.060
            &&prepared.maximumTrendPreservationErrorCents<.002&&prepared.slopeLimitedNotes==0);
        if(!ready)continue;
        const auto& clip=data.tracks[0].clips[0];const auto& note=clip.notes[0];const auto& before=original.tracks[0].clips[0].notes[0];
        bool stable=clip.nativeSourcePitch==raw&&note.sourceMidiCenter==55&&note.midiNote==64&&note.drift==1&&note.modulation==1;
        stable&=clip.sourceTimeMap.size()==original.tracks[0].clips[0].sourceTimeMap.size()&&note.contour.size()==before.contour.size();
        for(size_t i=0;i<note.contour.size();++i)stable&=note.contour[i].voiced==before.contour[i].voiced&&note.contour[i].relativeCents==before.contour[i].relativeCents;
        for(size_t i=0;i<clip.sourceTimeMap.size();++i)stable&=clip.sourceTimeMap[i].sourceSeconds==original.tracks[0].clips[0].sourceTimeMap[i].sourceSeconds
            &&clip.sourceTimeMap[i].targetSeconds==original.tracks[0].clips[0].sourceTimeMap[i].targetSeconds;
        check("immutable_center_raw_UV_clock_and_full_factors",stable);
        check("dense_independent_raw_clock_verification",Modes::verify(data,"body-track",Modes::Mode::sourceBodyCenteredTrend,{},verified,error)
            &&verified.checkedSourcePoints>1000&&verified.maximumTrendPreservationErrorCents<=.05);
        const auto correction=prepared.bodyCalibrations[0].correctionCents/100.;double maxDelta=0;int checked=0;
        for(const auto& p:note.pitchControlPoints){const auto source=.1+nativeSourceTimeAt(nativeClipClock(clip),p.timeSeconds);const auto ref=nativeReferencePitchAt(clip,source);
            if(ref&&ref->voiced){maxDelta=std::max(maxDelta,std::abs(double(p.targetMidi)-(64+double(ref->midi)-55+correction)));++checked;}}
        check("one_constant_only_retains_entire_expression",checked>1000&&maxDelta*100<.002);
        auto uvPayloadChanged=data;int changedUV=0;
        for(auto& p:uvPayloadChanged.tracks[0].clips[0].notes[0].contour)if(!p.voiced)
        {p.relativeCents+=1700;p.withoutVibratoCents-=900;++changedUV;}
        check("unused_derived_UV_payload_cannot_change_independent_expected_target",changedUV>0
            &&Modes::verify(uvPayloadChanged,"body-track",Modes::Mode::sourceBodyCenteredTrend,{},verified,error)
            &&verified.maximumTrendPreservationErrorCents<=.05);
        auto refreshed=data;auto& refreshedClip=refreshed.tracks[0].clips[0];
        refreshNativeTrimPitch(refreshedClip.notes[0],refreshedClip);
        check("canonical_raw_refresh_cannot_change_UV_adjacent_target_policy",Modes::verify(refreshed,"body-track",Modes::Mode::sourceBodyCenteredTrend,{},verified,error)
            &&verified.maximumTrendPreservationErrorCents<=.05);
        const auto corner=nativeTargetTimeAt(nativeClipClock(clip),.54321-.1);
        check("non_grid_raw_corner_retained_exactly",std::any_of(note.pitchControlPoints.begin(),note.pitchControlPoints.end(),[&](const auto& p){return p.timeSeconds==corner;})
            &&std::abs(double(evaluatePitchCurve(note.pitchControlPoints,corner))-(64+67-55+correction))*100<.002);
        const auto request=AudioEngine::diagnosticPreparedNativeTargetMidi(data,"ordinary");double worstGain=0;int requestSamples=0;
        int closerToCentred=0,checkedSamples=0;
        for(const auto& sample:request)if(sample.second>0&&sample.first>clip.startSeconds+.08&&sample.first<clip.startSeconds+.8)
        {
            const auto local=sample.first-clip.startSeconds;
            const auto expected=evaluatePitchCurve(note.pitchControlPoints,local);
            // The uncalibrated alternative: the same raw trend WITHOUT the body
            // constant. The two differ by exactly correctionCents.
            const auto uncentred=expected-static_cast<float>(correction);
            ++checkedSamples;
            if(std::abs(sample.second-expected)<std::abs(sample.second-uncentred))++closerToCentred;
            if(std::abs(expected-note.midiNote)>1.e-4)
                worstGain=std::max(worstGain,double(std::abs(sample.second-note.midiNote))/std::abs(expected-note.midiNote));
            ++requestSamples;
        }
        // The request must still be built from the centred target. The correction
        // here is about -5 semitones, so every sample must sit closer to the
        // calibrated curve than to the uncalibrated one, whatever the final
        // musical budget does to the excursion.
        check("actual_prepared_render_request_uses_centred_target",requestSamples>30&&checkedSamples>0
            &&closerToCentred*100>=checkedSamples*98);
        check("final_budget_never_increases_deviation",requestSamples>30&&worstGain<=1.+1.e-6);
        const auto fingerprint=ProjectModel::canonicalStateFingerprint(data);Modes::Report repeat;
        check("reapply_exact_no_op",Modes::prepare(data,"body-track",Modes::Mode::sourceBodyCenteredTrend,repeat,error,aggressive)
            &&ProjectModel::canonicalStateFingerprint(data)==fingerprint);
        ProjectModel saved;saved.resetDocument(data);const auto file=root.getChildFile("cold-"+juce::String(shape)+".hjpx");ProjectModel cold;
        check("saved_cold_verifies_without_preparation_report",saved.save(file,error)&&cold.load(file,error)
            &&Modes::verify(cold.snapshot(),"body-track",Modes::Mode::sourceBodyCenteredTrend,{},verified,error));
        auto forged=cold.snapshot();for(auto& p:forged.tracks[0].clips[0].notes[0].pitchControlPoints)p.targetMidi+=.5f;
        Modes::Report fake;fake.bodyCalibrations=prepared.bodyCalibrations;fake.bodyCalibrations[0].correctionCents+=50;
        check("forged_saved_target_and_report_rejected",!Modes::verify(forged,"body-track",Modes::Mode::sourceBodyCenteredTrend,fake,verified,error));
    }
    auto shortBody=fixture(0);shortBody.tracks[0].clips[0].notes[0].nativeSegments[1].sourceEndSeconds=.14;
    Modes::Report shortReport,proof;
    check("short_body_disclosed_full_trend_not_silenced",Modes::prepare(shortBody,"body-track",Modes::Mode::sourceBodyCenteredTrend,shortReport,error)
        &&shortReport.unavailableBodyNotes==1&&!shortReport.bodyCalibrations[0].issue.isEmpty()&&shortReport.bodyCalibrations[0].correctionCents==0
        &&Modes::verify(shortBody,"body-track",Modes::Mode::sourceBodyCenteredTrend,{},proof,error));
    auto ambiguous=fixture(0);auto raw=std::make_shared<std::vector<NativeSourcePitchPoint>>(*ambiguous.tracks[0].clips[0].nativeSourcePitch);
    for(auto& p:*raw){p.voiced=!(p.sourceSeconds>=.59&&p.sourceSeconds<=.61);p.midi=p.withoutVibratoMidi=p.sourceSeconds<.6?60.f:64.f;}
    ambiguous.tracks[0].clips[0].nativeSourcePitch=raw;
    const auto policy=nativeBodyPitch::measure(ambiguous.tracks[0].clips[0].notes[0],ambiguous.tracks[0].clips[0],0);
    check("competing_V_bodies_disclosed_not_guessed",!policy.calibrated&&policy.issue.contains("Ambiguous"));
    auto typed=fixture(0);auto& vc=typed.tracks[0].clips[0].notes[0];vc.pronunciationKind=PronunciationKind::transition;
    vc.pitchControlPoints={{0,72},{1,45}};const auto vcBefore=ProjectModel::canonicalStateFingerprint(typed);Modes::Report vcReport;
    check("typed_VC_not_calibrated_or_flattened",Modes::prepare(typed,"body-track",Modes::Mode::sourceBodyCenteredTrend,vcReport,error)
        &&vcReport.bodyCalibrations.empty()&&ProjectModel::canonicalStateFingerprint(typed)==vcBefore);
    auto routed=fixture(0);auto right=routed.tracks[0].clips[0];right.id="right-owner";right.startSeconds+=1;
    right.notes[0].id="right-ordinary";right.notes[0].midiNote=66;
    auto carrier=routed.tracks[0].clips[0];carrier.id="VC-owner";carrier.startSeconds=right.startSeconds-.08;
    carrier.sourceOffsetSeconds=.4;carrier.durationSeconds=carrier.sourceDurationSeconds=.16;carrier.sourceTimeMap={{0,0},{.16,.16}};
    carrier.notes[0].id="VC";carrier.notes[0].label="a_k";carrier.notes[0].durationSeconds=.16;
    carrier.notes[0].pronunciationKind=PronunciationKind::transition;carrier.notes[0].nativeScoreMaterialAligned=false;
    carrier.notes[0].nativeTransition=NativeTransitionShape{1,.48,"fixture-C-onset"};
    carrier.notes[0].nativeSourceStartSeconds=carrier.notes[0].materialSourceStartSeconds=.4;
    carrier.notes[0].nativeSourceEndSeconds=carrier.notes[0].materialSourceEndSeconds=.56;
    carrier.notes[0].pitchControlPoints={{0,95},{.16,95}};carrier.notes[0].midiNote=95;
    carrier.notes[0].contour={{0,600,600,true},{.08,600,600,true},{.16,600,600,true}};
    routed.tracks[0].clips.push_back(carrier);routed.tracks[0].clips.push_back(right);
    Modes::Report routePolicy;ProjectModel routeModel;
    const auto routePrepared=Modes::prepare(routed,"body-track",Modes::Mode::sourceBodyCenteredTrend,routePolicy,error);
    routeModel.resetDocument(routed);
    const auto routeReady=routePrepared&&routeModel.setNativeVirtualConnectionForNotes({"ordinary","VC","right-ordinary"},true,false,error,.1,true,nullptr,true);
    routed=routeModel.snapshot();const auto carrierRequest=AudioEngine::diagnosticPreparedNativeTargetMidi(routed,"VC");
    int carrierSamples=0;bool ordinaryPitch=true;
    for(const auto& p:carrierRequest)if(p.second>0){++carrierSamples;ordinaryPitch&=p.second>50&&p.second<80;}
    check("actual_typed_VC_request_uses_ordinary_centred_line_not_95_MIDI",routeReady&&carrierSamples>5&&ordinaryPitch
        &&routePolicy.bodyCalibrations.size()==2);
    Modes::ConnectionOptions glides;glides.requireChangingCurve=false;Modes::Report connection,routeProof;
    check("bounded_new_mode_glide_keeps_current_centred_expression",routeReady&&Modes::connect(routed,"body-track",glides,connection,error)
        &&Modes::verify(routed,"body-track",Modes::Mode::sourceBodyCenteredTrend,connection,routeProof,error)
        &&routeProof.maximumTrendPreservationErrorCents<=.05);
    const auto seam=routed.tracks[0].clips[0].startSeconds+1.;
    const auto roundedInterior=routed.tracks[0].clips[0].startSeconds+std::nextafter(1.,0.);
    const auto seamLines=overlayNativeVirtualSingleLine(routed.tracks[0],sharedPitchLines(routed.tracks[0],routed.nativeConnections),routed.nativeVirtualGroups);
    const auto* rightLine=seamLines.memberFor("right-ordinary");const auto* leftLine=seamLines.memberFor("ordinary");
    check("absolute_half_open_seam_owned_by_right_not_rounded_left_local",roundedInterior==seam&&rightLine&&rightLine->line&&leftLine&&leftLine->line
        &&std::abs(rightLine->line->midiAt(seam)-leftLine->line->midiAt(seam))*100<.05);
    // A genuine 0.5ms interior edit must STILL fail; the ownership fix is one
    // exact timestamp, not the old broad final-1ms verification exemption.
    auto interior=fixture(0);Modes::Report interiorPolicy,interiorProof;
    const auto interiorReady=Modes::prepare(interior,"body-track",Modes::Mode::sourceBodyCenteredTrend,interiorPolicy,error);
    auto& interiorPoints=interior.tracks[0].clips[0].notes[0].pitchControlPoints;
    const auto editTime=.9995;const auto editMidi=evaluatePitchCurve(interiorPoints,editTime)+.5f;
    interiorPoints.push_back({editTime,editMidi,PitchCurveShape::linear});
    std::stable_sort(interiorPoints.begin(),interiorPoints.end(),[](const auto& a,const auto& b){return a.timeSeconds<b.timeSeconds;});
    check("representable_last_half_ms_not_exempted",interiorReady
        &&!Modes::verify(interior,"body-track",Modes::Mode::sourceBodyCenteredTrend,{},interiorProof,error));
    // The target-reference shadow can be much denser than its measured 5ms
    // source. Density must neither erase real support nor create it from ULPs.
    const auto anchorFixture=[&](bool dense)
    {
        TrackData t;t.id="density-track";t.trackType=TrackType::hachi;t.nativeNsfAudio=true;t.pitchAlgorithm=PitchAlgorithm::mld5;
        for(int index=0;index<3;++index)
        {
            const auto lead=index?.08:0.;const auto total=.24+lead;const auto offset=index*2.;
            ClipData c;c.id="density-owner-"+juce::String(index);c.sourceFile=wave.getSiblingFile("density-"+juce::String(index)+".wav");
            c.startSeconds=142.83+index*.24-lead;c.durationSeconds=c.sourceDurationSeconds=total;c.sourceOffsetSeconds=offset;c.sourceTimeMap={{0,0},{total,total}};
            NoteData n;n.id="density-note-"+juce::String(index);n.label="a";n.startSeconds=lead;n.durationSeconds=.24;
            n.midiNote=n.sourceMidiCenter=60.f+index*2;n.sourcePitchMeasured=true;n.nativeSourceTrendTranspose=n.materialTargetPitchLocked=true;
            n.nativeScoreMaterialAligned=true;n.materialAudioId="density-audio";n.materialRegionId="density-region-"+juce::String(index);
            n.nativeSourceStartSeconds=n.materialSourceStartSeconds=offset;n.nativeSourceEndSeconds=n.materialSourceEndSeconds=offset+total;
            if(lead>0){NativeSegment consonant;consonant.role=NativeSegmentRole::consonant;consonant.sourceEndSeconds=lead;consonant.alignmentSeconds=lead;n.nativeSegments.push_back(consonant);}
            NativeSegment vowel;vowel.role=NativeSegmentRole::vowel;vowel.sourceStartSeconds=lead;vowel.sourceEndSeconds=total;vowel.alignmentSeconds=lead;n.nativeSegments.push_back(vowel);
            const auto count=dense?241:48;
            for(int k=0;k<=count;++k)
            {
                const auto time=.24*k/count;n.contour.push_back({time,0,0,true});
                if(dense&&k<count)
                {n.contour.push_back({std::nextafter(time,std::numeric_limits<double>::infinity()),0,0,true});n.contour.push_back({time+1.e-8,0,0,true});}
            }
            auto reference=std::make_shared<std::vector<NativeSourcePitchPoint>>();
            for(int k=0;k<=int(std::ceil(total/.005));++k)reference->push_back({offset+std::min(total,k*.005),n.midiNote,n.midiNote,true});
            c.nativeSourcePitch=reference;c.nativeSourcePitchComplete=true;c.notes={n};t.clips.push_back(c);
        }
        return t;
    };
    const auto sparseAnchors=anchorFixture(false),denseAnchors=anchorFixture(true);
    const auto sparseRange=nativeVirtualReliableTargetRange(sparseAnchors.clips[1].notes[0]);
    const auto denseRange=nativeVirtualReliableTargetRange(denseAnchors.clips[1].notes[0]);
    check("sparse_5ms_dense_sub_ms_and_ULP_guards_same_duration_weighted_body",sparseRange&&denseRange&&*sparseRange==*denseRange);
    auto signedSparse=sparseAnchors.clips[1].notes[0],signedDense=denseAnchors.clips[1].notes[0];
    signedSparse.pitchControlPoints={{0,62.12f,PitchCurveShape::linear},{.021,62.37f,PitchCurveShape::linear},
        {.077,61.58f,PitchCurveShape::linear},{.133,62.36f,PitchCurveShape::linear},
        {.189,61.76f,PitchCurveShape::linear},{.24,62.05f,PitchCurveShape::linear}};
    signedDense.pitchControlPoints=signedSparse.pitchControlPoints;
    const auto signedSparseRange=nativeVirtualReliableTargetRange(signedSparse),signedDenseRange=nativeVirtualReliableTargetRange(signedDense);
    check("signed_nonflat_current_curve_body_range_independent_of_sparse_dense_midpoints",signedSparseRange&&signedDenseRange&&*signedSparseRange==*signedDenseRange);
    // Match the producer's transient target-reference projection: absolute
    // controls become note-relative contour samples including every real corner.
    for(const auto& p:signedSparse.pitchControlPoints)signedDense.contour.push_back({p.timeSeconds,0,0,true});
    std::sort(signedDense.contour.begin(),signedDense.contour.end(),[](const auto& a,const auto& b){return a.timeSeconds<b.timeSeconds;});
    for(auto& p:signedDense.contour)p.relativeCents=p.withoutVibratoCents=(evaluatePitchCurve(signedSparse.pitchControlPoints,p.timeSeconds)-signedDense.midiNote)*100;
    signedDense.pitchControlPoints.clear();
    const auto signedShadowRange=nativeVirtualReliableTargetRange(signedDense);
    check("signed_target_reference_shadow_same_body_range_within_float_precision",signedSparseRange&&signedShadowRange
        &&std::abs(signedSparseRange->first-signedShadowRange->first)*100<.005
        &&std::abs(signedSparseRange->second-signedShadowRange->second)*100<.005);
    NativeVirtualGroup densityGroup;densityGroup.id="density-group";densityGroup.trackId=sparseAnchors.id;densityGroup.automaticPitch=true;densityGroup.pitchDurationSeconds=.1;
    for(const auto& c:sparseAnchors.clips)densityGroup.orderedNoteIds.push_back(c.notes[0].id);
    NativeVirtualConnectionPlan densityGeometry;
    const auto densityReady=planNativeVirtualConnection(sparseAnchors,densityGroup.orderedNoteIds,densityGeometry,error);
    const auto sparsePlan=planNativeVirtualPitch(sparseAnchors,densityGroup,densityGeometry,-std::numeric_limits<double>::infinity(),std::numeric_limits<double>::infinity(),true,&nativeVirtualDefaultAutomaticBodyPolicy());
    const auto densePlan=planNativeVirtualPitch(denseAnchors,densityGroup,densityGeometry,-std::numeric_limits<double>::infinity(),std::numeric_limits<double>::infinity(),true,&nativeVirtualDefaultAutomaticBodyPolicy());
    bool sameAnchors=densityReady&&sparsePlan.segments.size()==2&&densePlan.segments.size()==2;
    if(sameAnchors)for(size_t k=0;k<2;++k)
    {
        const auto& a=sparsePlan.segments[k];const auto& b=densePlan.segments[k];
        sameAnchors&=a.active&&b.active&&!a.points.empty()&&!b.points.empty();
        if(!a.points.empty()&&!b.points.empty())sameAnchors&=std::abs(a.points.front().timeSeconds-b.points.front().timeSeconds)<1.e-8
            &&std::abs(a.points.back().timeSeconds-b.points.back().timeSeconds)<1.e-8
            &&a.points.front().targetMidi==b.points.front().targetMidi&&a.points.back().targetMidi==b.points.back().targetMidi;
    }
    check("sparse_dense_guarded_planner_both_create_same_two_bounded_glides",sameAnchors);
    auto shortDense=denseAnchors.clips[1].notes[0];
    std::erase_if(shortDense.contour,[](const auto& p){return p.timeSeconds>.029;});
    check("sub_ms_density_cannot_fabricate_30ms_body_support",!nativeVirtualReliableTargetRange(shortDense));
    auto ulpOnly=shortDense;ulpOnly.contour.clear();double ulpTime=.1;
    for(int k=0;k<100;++k){ulpOnly.contour.push_back({ulpTime,0,0,true});ulpTime=std::nextafter(ulpTime,1.);}
    check("ULP_only_knots_do_not_create_real_duration",!nativeVirtualReliableTargetRange(ulpOnly));
    std::cout<<"native_body_pitch_calibration="<<ok<<"|output="<<root.getFullPathName()<<std::endl;
    if(!ok)std::cerr<<log<<std::endl;
    return root.getChildFile("verification.txt").replaceWithText(log,false,false,nullptr)&&ok;
}
}
