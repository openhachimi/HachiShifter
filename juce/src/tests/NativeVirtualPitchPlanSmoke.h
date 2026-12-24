#pragma once
#include "../NativeVirtualPitchPlan.h"
#include <iostream>
namespace hachi
{
inline bool runNativeVirtualPitchPlanSmoke(const juce::File& output)
{
    if(output.createDirectory().failed())return false;bool ok=true;juce::String log,error;
    const auto check=[&](const char* name,bool pass){ok&=pass;log+=juce::String(name)+"="+(pass?"PASS":"FAIL")+" | "+error+"\n";std::cout<<name<<"="<<pass<<std::endl;error.clear();};
    const auto member=[&](juce::String id,double from,double to,float midi,bool bridge=false)
    {
        ClipData clip;clip.id="owner-"+id;clip.sourceFile=output.getChildFile(id+".wav");clip.startSeconds=from;clip.durationSeconds=clip.sourceDurationSeconds=to-from;clip.sourceTimeMap={{0,0},{to-from,to-from}};
        NoteData note;note.id=id;note.label="any";note.durationSeconds=to-from;note.midiNote=note.sourceMidiCenter=midi;note.sourcePitchMeasured=true;
        for(int frame=0;frame<=juce::roundToInt(note.durationSeconds/.005);++frame){const auto t=std::min(note.durationSeconds,frame*.005);note.contour.push_back({t,float(t*2),float(t*2),!bridge});}
        if(bridge){note.nativeUnpitched=true;note.pronunciationKind=PronunciationKind::transition;note.nativeTransition=NativeTransitionShape{1,(to-from)*.5,"fixture-middle"};}
        clip.notes={note};return clip;
    };
    TrackData track;track.id="native";track.trackType=TrackType::hachi;track.compose=true;track.clips={member("left",0,1.2,60),member("right",1.,2.,64)};
    NativeVirtualGroup group;group.id="virtual";group.trackId=track.id;group.orderedNoteIds={"left","right"};group.pitchDurationSeconds=.1;
    NativeVirtualConnectionPlan geometry;check("direct_geometry_valid",planNativeVirtualConnection(track,group.orderedNoteIds,geometry,error));
    check("automatic_glide_default_off_produces_no_controls",!planNativeVirtualPitch(track,group,geometry).active&&planNativeVirtualPitch(track,group,geometry).points.empty());
    group.automaticPitch=true;const auto pitch=planNativeVirtualPitch(track,group,geometry);
    check("stable_voiced_evidence_generates_three_sparse_editable_anchors",pitch.active&&pitch.points.size()==3&&pitch.points.front().timeSeconds>=.9&&pitch.points.back().timeSeconds<=1.3);
    if(!pitch.active){error=pitch.issue;check("active_pitch_diagnostic",false);return false;}
    const auto& a=track.clips[0].notes[0];const auto& b=track.clips[1].notes[0];
    check("anchors_use_actual_target_contours_not_only_note_centres",std::abs(pitch.points.front().targetMidi-evaluatePitchCurve(ownPitchPoints(a),pitch.points.front().timeSeconds))<1.e-5&&std::abs(pitch.points.back().targetMidi-evaluatePitchCurve(ownPitchPoints(b),pitch.points.back().timeSeconds-1.))<1.e-5);
    check("local_trend_retained_at_both_anchors",pitch.points.front().targetMidi>60&&pitch.points.back().targetMidi>64);
    bool finite=true;for(std::size_t i=0;i<pitch.points.size();++i){const auto& p=pitch.points[i];finite&=std::isfinite(p.targetMidi)&&p.targetMidi>=0&&p.targetMidi<=127&&(i==0||p.timeSeconds>pitch.points[i-1].timeSeconds);}
    check("finite_strictly_monotonic_target_times",finite);
    // Independent polynomial oracle: H(0)=60,H(1)=64,H'(0)=2,H'(1)=6.
    // Thus H(u)=60+2u+2u^2, NOT the natural spline through its midpoint.
    std::vector<PitchCurveEditPoint> oracleCurve;
    check("exact_Hermite_codec_accepts_absolute_tangents",nativeVirtualCurveFromAbsoluteGrips(
        {0,60,PitchCurveShape::linear},{1,64,PitchCurveShape::linear},1./3,60+2./3,2./3,62,oracleCurve,error));
    const auto hermite=[](double u){return 60+2*u+2*u*u;};
    double exactError=0;
    for(int i=0;i<=1000;++i)exactError=std::max(exactError,std::abs(double(evaluatePitchCurve(oracleCurve,i/1000.))-hermite(i/1000.)));
    check("known_Hermite_quarters_and_dense_oracle",exactError<2.e-5
        &&std::abs(evaluatePitchCurve(oracleCurve,.25)-60.625)<2.e-5
        &&std::abs(evaluatePitchCurve(oracleCurve,.75)-62.625)<2.e-5);
    const std::vector<PitchCurveEditPoint> sparseNatural{{0,60,PitchCurveShape::natural},{.5,61.5f,PitchCurveShape::natural},{1,64,PitchCurveShape::natural}};
    check("correct_midpoint_three_natural_knots_are_not_exact_Hermite",std::abs(evaluatePitchCurve(sparseNatural,.25)-hermite(.25))>.05
        &&std::abs(evaluatePitchCurve(sparseNatural,.75)-hermite(.75))>.05);
    std::vector<PitchCurveEditPoint> tinyPiece;
    check("automatic_codec_preserves_sub_ms_source_knot_piece",encodeNativeVirtualAutomaticCubic(
        {20,60,PitchCurveShape::linear},{20.0002,60.001f,PitchCurveShape::linear},20+.0002/3,60.0001,
        20+2*.0002/3,60.0007,tinyPiece,error)&&tinyPiece.front().timeSeconds==20&&tinyPiece.back().timeSeconds==20.0002);
    // Endpoints AND midpoint are 60, but the opposite quarter lobes are +/-4.5.
    const auto lobes=nativeVirtualCubicRange(60,76,44,60);
    check("analytic_extrema_find_opposite_quarter_lobes",std::abs(lobes.first-(60-8/std::sqrt(3.)))<1.e-8
        &&std::abs(lobes.second-(60+8/std::sqrt(3.)))<1.e-8&&lobes.second-lobes.first>9.2);
    std::vector<PitchCurveEditPoint> hiddenLobes;
    check("equal_endpoint_codec_subdivides_without_flattening_lobes",nativeVirtualCurveFromAbsoluteGrips(
        {0,60,PitchCurveShape::linear},{1,60,PitchCurveShape::linear},1./3,76,2./3,44,hiddenLobes,error)
        &&std::abs(evaluatePitchCurve(hiddenLobes,.25)-64.5)<2.e-5&&std::abs(evaluatePitchCurve(hiddenLobes,.75)-55.5)<2.e-5);
    const auto encodedLobes=nativeVirtualPitchCurveRange(hiddenLobes);
    check("curve_range_checks_handles_not_only_knots",std::abs(encodedLobes.first-lobes.first)<2.e-5&&std::abs(encodedLobes.second-lobes.second)<2.e-5);
    std::vector<PitchCurveEditPoint> baseline{{0,60,PitchCurveShape::linear},{.5,60.5f,PitchCurveShape::linear},{1,64,PitchCurveShape::linear}};
    std::vector<PitchCurveEditPoint> zero,half,full;
    const auto blendReady=blendNativeVirtualAutomaticPitch(oracleCurve,baseline,0,zero,error)
        &&blendNativeVirtualAutomaticPitch(oracleCurve,baseline,.5,half,error)&&blendNativeVirtualAutomaticPitch(oracleCurve,baseline,1,full,error);
    bool affine=blendReady&&zero.empty()&&!half.empty()&&full.size()==oracleCurve.size();
    for(int i=0;i<=1000&&affine;++i)
    {
        const auto t=i/1000.,base=double(evaluatePitchCurve(baseline,t)),one=double(evaluatePitchCurve(full,t)),mid=double(evaluatePitchCurve(half,t));
        affine&=std::abs(mid-(base+one)*.5)<2.e-5&&std::abs(mid-base)<=std::abs(one-base)+2.e-5;
    }
    check("amplitude_zero_no_overlay_half_exact_affine_and_one_identity",affine);
    bool invalidAmplitude=true;
    for(const auto value:{-.01,1.01,std::numeric_limits<double>::quiet_NaN(),std::numeric_limits<double>::infinity()})
    {std::vector<PitchCurveEditPoint> rejected;invalidAmplitude&=!blendNativeVirtualAutomaticPitch(oracleCurve,baseline,value,rejected,error)&&rejected.empty();error.clear();}
    check("nonfinite_or_out_of_range_amplitude_rejected",invalidAmplitude);
    std::vector<PitchCurveEditPoint> refused;
    check("positive_amplitude_cannot_bypass_full_cubic_7st_guard",!blendNativeVirtualAutomaticPitch(hiddenLobes,baseline,.5,refused,error)&&refused.empty()&&error.contains("7 semitone"));
    auto nonlinearBase=baseline;nonlinearBase.back().shape=PitchCurveShape::natural;
    check("authored_nonlinear_baseline_not_silently_reinterpreted",!blendNativeVirtualAutomaticPitch(oracleCurve,nonlinearBase,.5,refused,error));
    // Exercise the real planner, not only the standalone affine helper.
    const auto halfPlan=planNativeVirtualPitch(track,group,geometry,-std::numeric_limits<double>::infinity(),std::numeric_limits<double>::infinity(),false,nullptr,.5);
    const auto zeroPlan=planNativeVirtualPitch(track,group,geometry,-std::numeric_limits<double>::infinity(),std::numeric_limits<double>::infinity(),false,nullptr,0);
    bool planAffine=halfPlan.active&&!zeroPlan.active&&zeroPlan.points.empty();
    const auto aOwn=ownPitchPoints(a),bOwn=ownPitchPoints(b);
    for(int i=0;i<=200&&planAffine;++i)
    {
        const auto t=pitch.points.front().timeSeconds+(pitch.points.back().timeSeconds-pitch.points.front().timeSeconds)*i/200.;
        const auto base=t<1.?evaluatePitchCurve(aOwn,t):evaluatePitchCurve(bOwn,t-1.);
        planAffine&=std::abs(evaluatePitchCurve(halfPlan.points,t)-(base+evaluatePitchCurve(pitch.points,t))*.5)<3.e-5;
    }
    check("planner_scale_zero_half_one_monotonic_with_right_owned_source_baseline",planAffine);
    NativeVirtualGroup saved;
    check("generated_exact_cubic_persistent_roundtrip",prepareNativeVirtualPitchCurve(track,group,geometry,pitch.points,saved,error));
    const auto savedZero=planNativeVirtualPitch(track,saved,geometry,-std::numeric_limits<double>::infinity(),std::numeric_limits<double>::infinity(),false,nullptr,0);
    bool savedUnaffected=savedZero.active;
    for(int i=0;i<=200&&savedUnaffected;++i)
    {
        const auto t=pitch.points.front().timeSeconds+(pitch.points.back().timeSeconds-pitch.points.front().timeSeconds)*i/200.;
        savedUnaffected&=std::abs(evaluatePitchCurve(savedZero.points,t)-evaluatePitchCurve(pitch.points,t))<3.e-5;
    }
    check("amplitude_never_scales_saved_or_manual_controls",savedUnaffected);
    auto wide=track;wide.clips[1].notes[0].midiNote=wide.clips[1].notes[0].sourceMidiCenter=70;
    const auto widePlan=planNativeVirtualPitch(wide,group,geometry);
    check("runtime_generated_10st_request_refused_before_amplitude",!widePlan.active&&widePlan.points.empty()&&widePlan.issue.contains("7 semitone"));
    NativeVirtualGroup rejectedGroup;
    const std::vector<PitchCurveEditPoint> hiddenControls{{pitch.points.front().timeSeconds,pitch.points.front().targetMidi,PitchCurveShape::linear},
        {pitch.points.back().timeSeconds,pitch.points.back().targetMidi,PitchCurveShape::customBezier}};
    auto overshootControls=hiddenControls;overshootControls.back().bezierY1=8;overshootControls.back().bezierY2=-7;
    check("persistent_guard_catches_between_knot_excursions",!prepareNativeVirtualPitchCurve(track,group,geometry,overshootControls,rejectedGroup,error)&&error.contains("musical limit"));
    auto silent=track;silent.clips[0].notes[0].nativeUnpitched=true;
    check("unpitched_endpoint_does_not_gain_invented_pitch",!planNativeVirtualPitch(silent,group,geometry).active);
    auto absent=track;absent.clips[0].notes[0].contour.clear();
    check("empty_contour_is_not_voiced_evidence",!planNativeVirtualPitch(absent,group,geometry).active);
    auto spike=track;for(auto& p:spike.clips[0].notes[0].contour)p.voiced=false;spike.clips[0].notes[0].contour[190].voiced=true;
    check("isolated_voiced_spike_is_not_a_stable_anchor",!planNativeVirtualPitch(spike,group,geometry).active);
    auto manual=track;manual.clips[0].notes[0].pitchControlPoints={{0,60},{1.2,61}};
    check("manual_note_handles_protected_from_auto_glide",!planNativeVirtualPitch(manual,group,geometry).active);
    manual=track;manual.clips[1].notes[0].contour[50].hasManualTarget=true;
    check("manual_dense_target_protected_from_auto_glide",!planNativeVirtualPitch(manual,group,geometry).active);
    {
        // Full CVs overlap acoustically by 300 ms, but ordinary notes meet at
        // score P=1. A long or moved VC must NOT stretch a 100 ms musical glide
        // back over most of the preceding vowel.
        auto ordinaryTrack=track;
        ordinaryTrack.clips={member("ordinary-left",0.,1.,60),member("ordinary-right",.7,2.,64)};
        auto& rightNote=ordinaryTrack.clips.back().notes.front();
        rightNote.startSeconds=.3;rightNote.durationSeconds=1.;rightNote.nativeScoreMaterialAligned=true;
        rightNote.materialAudioId="right-audio";rightNote.materialRegionId="right-CV";
        rightNote.materialSourceStartSeconds=rightNote.nativeSourceStartSeconds=0.;
        rightNote.materialSourceEndSeconds=rightNote.nativeSourceEndSeconds=1.3;
        NativeSegment c;c.role=NativeSegmentRole::consonant;c.sourceEndSeconds=.3;c.alignmentSeconds=.3;c.stretchable=false;
        NativeSegment v=c;v.role=NativeSegmentRole::vowel;v.sourceStartSeconds=.3;v.sourceEndSeconds=1.3;v.stretchable=true;
        rightNote.nativeSegments={c,v};rightNote.contour.clear();
        for(int i=0;i<=200;++i)rightNote.contour.push_back({i*.005,float(i*.0001),float(i*.0001),true});
        NativeVirtualGroup direct;direct.id="ordinary-direct";direct.trackId=ordinaryTrack.id;
        direct.orderedNoteIds={"ordinary-left","ordinary-right"};direct.automaticPitch=true;direct.pitchDurationSeconds=.1;
        NativeVirtualConnectionPlan directGeometry;
        const auto directOk=planNativeVirtualConnection(ordinaryTrack,direct.orderedNoteIds,directGeometry,error);
        const auto directPitch=planNativeVirtualPitch(ordinaryTrack,direct,directGeometry,
            -std::numeric_limits<double>::infinity(),std::numeric_limits<double>::infinity(),true);
        check("guarded_direct_CV_uses_late_score_window_not_acoustic_preutterance",directOk&&directPitch.active
            &&directPitch.points.front().timeSeconds>=.95-1.e-8&&directPitch.points.back().timeSeconds<=1.05+1.e-8
            &&directPitch.points.back().timeSeconds-directPitch.points.front().timeSeconds<=.1+1.e-8);
        auto vcTrack=ordinaryTrack;vcTrack.clips.insert(vcTrack.clips.begin()+1,member("carrier",.5,1.,90,true));
        auto via=direct;via.id="ordinary-via-VC";via.orderedNoteIds={"ordinary-left","carrier","ordinary-right"};
        NativeVirtualConnectionPlan viaGeometry;
        const auto viaOk=planNativeVirtualConnection(vcTrack,via.orderedNoteIds,viaGeometry,error);
        const auto viaPitch=planNativeVirtualPitch(vcTrack,via,viaGeometry,
            -std::numeric_limits<double>::infinity(),std::numeric_limits<double>::infinity(),true);
        bool same=directPitch.active&&viaPitch.active&&directPitch.points.size()==viaPitch.points.size();
        for(std::size_t i=0;same&&i<directPitch.points.size();++i)same=
            std::abs(directPitch.points[i].timeSeconds-viaPitch.points[i].timeSeconds)<1.e-9
            &&std::abs(directPitch.points[i].targetMidi-viaPitch.points[i].targetMidi)<1.e-5;
        check("guarded_CV_VC_CV_pitch_identical_to_same_two_ordinary_CVs",viaOk&&same);
        vcTrack.clips[1]=member("carrier",.25,1.,30,true);
        NativeVirtualConnectionPlan longGeometry;
        const auto longOk=planNativeVirtualConnection(vcTrack,via.orderedNoteIds,longGeometry,error);
        const auto longPitch=planNativeVirtualPitch(vcTrack,via,longGeometry,
            -std::numeric_limits<double>::infinity(),std::numeric_limits<double>::infinity(),true);
        bool carrierIndependent=viaPitch.active&&longPitch.active&&viaPitch.points.size()==longPitch.points.size();
        for(std::size_t i=0;carrierIndependent&&i<viaPitch.points.size();++i)carrierIndependent=
            std::abs(viaPitch.points[i].timeSeconds-longPitch.points[i].timeSeconds)<1.e-9
            &&std::abs(viaPitch.points[i].targetMidi-longPitch.points[i].targetMidi)<1.e-5;
        check("changing_VC_length_and_pitch_cannot_move_the_musical_window",longOk&&carrierIndependent);
        bool monotone=viaPitch.active;float previous=-std::numeric_limits<float>::infinity();
        if(viaPitch.active)for(int i=0;i<=1000;++i)
        {
            const auto t=viaPitch.points.front().timeSeconds+(viaPitch.points.back().timeSeconds-viaPitch.points.front().timeSeconds)*i/1000.;
            const auto y=evaluatePitchCurve(viaPitch.points,t);monotone&=y>=previous-1.e-5;previous=y;
        }
        check("new_automatic_cubic_never_bends_away_from_ordinary_endpoint_interval",monotone);
    }
    auto triple=track;triple.clips.insert(triple.clips.begin()+1,member("random-transition-alias",.8,1.4,62,true));group.orderedNoteIds={"left","random-transition-alias","right"};
    check("unvoiced_identified_transition_has_valid_route",planNativeVirtualConnection(triple,group.orderedNoteIds,geometry,error));
    const auto bridge=planNativeVirtualPitch(triple,group,geometry);
    check("one_reference_curve_crosses_uv_bridge_without_competing_pair_curves",bridge.active&&bridge.noteIds==group.orderedNoteIds&&bridge.points.front().timeSeconds<.8&&bridge.points.back().timeSeconds>1.4);
    check("reference_plan_never_changes_transition_voicing_or_source_contours",triple.clips[1].notes[0].nativeUnpitched&&std::none_of(triple.clips[1].notes[0].contour.begin(),triple.clips[1].notes[0].contour.end(),[](const auto& p){return p.voiced;})&&track.clips[0].notes[0].pitchControlPoints.empty());
    auto moved=triple;for(auto& c:moved.clips)c.startSeconds+=3.;NativeVirtualConnectionPlan shifted;
    const auto valid=planNativeVirtualConnection(moved,group.orderedNoteIds,shifted,error);const auto shiftedPitch=planNativeVirtualPitch(moved,group,shifted);
    check("moving_sources_reprojects_same_pitch_shape",valid&&shiftedPitch.active&&bridge.points.size()==shiftedPitch.points.size()&&std::abs(shiftedPitch.points.front().timeSeconds-bridge.points.front().timeSeconds-3.)<1.e-8&&std::abs(shiftedPitch.points.front().targetMidi-bridge.points.front().targetMidi)<1.e-5);
    group.enabled=false;check("disabled_group_has_no_pitch_effect",!planNativeVirtualPitch(triple,group,geometry).active);
    output.getChildFile("verification.txt").replaceWithText(log);return ok;
}
}
