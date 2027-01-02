#pragma once
#include "../NativePitchCurveTimeWarp.h"
#include "../NativeSourceReplacementPlan.h"
#include "../NativeNoteTiming.h"
#include "../AudioEngine.h"
#include "../backend/UstxImporter.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <iostream>

namespace hachi
{
inline bool runNativeNonlinearTimingSmoke(const juce::File& output)
{
    const auto root=output.getChildFile("nonlinear-timing-"+juce::Uuid().toString());
    if(root.createDirectory().failed())return false;
    bool ok=true;juce::String log,error;
    const auto check=[&](const char* key,bool pass){ok&=pass;log+=juce::String(key)+"="+(pass?"PASS":"FAIL")+" | "+error+"\n";error.clear();};
    const auto map=[](double t){if(t<=0||t>=1)return t;return t<=.2?t*.5:.1+(t-.2)*.9/.8;};
    const std::vector<double> corners{0,.2,1};
    std::vector<PitchCurveEditPoint> bezier{{0,60},{1,72,PitchCurveShape::customBezier}};
    bezier.back().bezierX1=.18f;bezier.back().bezierX2=.81f;bezier.back().bezierY1=.87f;bezier.back().bezierY2=.12f;
    bezier.back().highPrecisionBezier=true;
    const auto maximumError=[&](const auto& before,const auto& after)
    {double worst=0;for(int i=0;i<=4000;++i){const auto t=i/4000.;worst=std::max(worst,double(std::abs(evaluatePitchCurve(before,t)-evaluatePitchCurve(after,map(t)))));}return worst;};
    std::vector<PitchCurveEditPoint> warped;
    check("nonlinear_Bezier_exact_time_composition",warpNativePitchCurveExact(bezier,corners,map,warped)&&maximumError(bezier,warped)<.0005);
    check("old_anchor_only_scaling_is_a_real_pitch_error",maximumError(bezier,bezier)>.1);
    log+="Bezier_max_error_MIDI="+juce::String(maximumError(bezier,warped),9)+"\n";
    std::vector<PitchCurveEditPoint> natural{{0,60},{.3,63},{.6,62},{1,65}};
    check("natural_cubic_split_keeps_original_tangent_context",warpNativePitchCurveExact(natural,corners,map,warped)&&maximumError(natural,warped)<.0005);
    std::vector<PitchCurveEditPoint> stepped{{0,60},{.4,61},{.4,68},{1,69}};
    const bool stepWarp=warpNativePitchCurveExact(stepped,{0,.2,.4,1},map,warped);
    int stepCount=0;for(const auto& p:warped)if(p.timeSeconds==map(.4))++stepCount;
    check("directional_jump_has_no_synthetic_ramp",stepWarp&&stepCount==2&&evaluatePitchCurve(warped,map(.4))==68&&maximumError(stepped,warped)<.0005);
    // A bridge starts before the last control of the first piece and ends
    // before the next piece takes over. Both slices and the hold are audible.
    {
        ClipData group;group.startSeconds=20.;
        NoteData voice;voice.id="shared";voice.durationSeconds=1.;
        voice.pitchControlPoints=natural;group.notes={voice};
        auto line=std::make_shared<SharedPitchLine>();
        line->pieces={
            {-std::numeric_limits<double>::infinity(),{{20.,60},{20.2,61},{20.5,64}}},
            {20.4,{{20.4,63},{20.401,65,PitchCurveShape::linear}}},
            {20.42,{{20.42,65},{20.7,67},{21.,62}}}};
        SharedPitchLines lines;auto& member=lines.byNote[voice.id];
        member.line=line;member.renderSharedCurve=true;
        std::map<juce::String,std::vector<PitchCurveEditPoint>> quick,scan;
        const bool ready=prepareNativeSharedNaturalWarp(group,lines,quick)
            &&prepareNativeSharedNaturalWarpLinear(group,lines,scan)
            &&quick.count(voice.id)&&nativeSharedWarpDigest(quick)==nativeSharedWarpDigest(scan);
        check("shared_bridge_scan_and_index_agree",ready);
        const auto& local=quick[voice.id];
        // 20.2 - 20 and the local corner .2 differ by less than a picosecond.
        const bool composed=ready&&warpNativePitchCurveExact(local,corners,map,warped);
        double worst=0;
        if(composed)for(int i=0;i<=10000;++i)
        {
            const auto t=i/10000.;
            worst=std::max(worst,double(std::abs(line->midiAt(20.+t)-evaluatePitchCurve(warped,map(t)))));
        }
        check("shared_bridge_no_rewind_or_phantom_corner",composed&&worst<.0005);
        group.notes[0].startSeconds=.405;group.notes[0].durationSeconds=.01;
        group.notes[0].pitchControlPoints={{0,65},{.01,65}};
        quick.clear();scan.clear();
        check("shared_hold_after_last_handle",prepareNativeSharedNaturalWarp(group,lines,quick)
            &&prepareNativeSharedNaturalWarpLinear(group,lines,scan)&&quick.count(voice.id)
            &&nativeSharedWarpDigest(quick)==nativeSharedWarpDigest(scan)
            &&evaluatePitchCurve(quick.at(voice.id),.005)==65);
    }
    auto untouched=bezier;
    check("undisclosed_nonlinear_clock_corner_rejected",!warpNativePitchCurveExact(bezier,{},map,untouched)&&untouched.size()==bezier.size());

    const auto wave=root.getChildFile("source.wav");juce::WavAudioFormat format;auto stream=wave.createOutputStream();
    std::unique_ptr<juce::AudioFormatWriter> writer(stream?format.createWriterFor(stream.release(),48000,1,24,{},0):nullptr);
    juce::AudioBuffer<float> pcm(1,96000);for(int i=0;i<96000;++i)pcm.setSample(0,i,.1f*float(std::sin(i*2*juce::MathConstants<double>::pi*220./48000)));
    check("owned_source_written",writer&&writer->writeFromAudioSampleBuffer(pcm,0,96000));writer.reset();const auto sourceSHA=juce::SHA256(wave).toHexString();
    TrackData track;track.id="native";track.trackType=TrackType::hachi;track.pitchAlgorithm=PitchAlgorithm::world;
    ClipData clip;clip.id="native-clip";clip.sourceFile=wave;clip.durationSeconds=clip.sourceDurationSeconds=1.;clip.sourceTimeMap={{0,0},{1,1}};
    NoteData note;note.id="native-note";note.label="a";note.durationSeconds=1;note.consonantSeconds=.2;
    note.utauConsonantVelocity=100;note.midiNote=60;note.sourceMidiCenter=57; // generated PCM is exactly220Hz/A3
    note.nativeIndependentPitch=true;note.sourcePitchMeasured=true;
    note.pitchControlPoints=bezier;note.contour={{0,0,0,true},{1,0,0,true}};clip.notes={note};track.clips={clip};ProjectData data;data.tracks={track};
    {
        auto joined=data;
        auto& pair=joined.tracks.front().clips.front();
        pair.startSeconds=20.;
        auto first=note,second=note;
        first.id="first";second.id="second";first.connectedToNext=second.connectedToPrevious=true;
        first.durationSeconds=second.startSeconds=second.durationSeconds=.5;
        first.consonantSeconds=second.consonantSeconds=0.;
        first.pitchControlPoints={{.016304347826086956,60},{.5085,60}};
        second.midiNote=64;second.pitchControlPoints={{0,64},{.49,64}};
        pair.notes={first,second};
        const auto originalLines=sharedPitchLines(joined.tracks.front());
        const auto* before=originalLines.memberFor(first.id);
        ProjectModel stretch;stretch.resetDocument(joined);
        bool connected=before&&before->line&&before->joinsNext;
        double worst=0;
        for(const auto delta:{-.1,.2,-.1})
        {
            if(!connected||!stretch.resizeNativeNoteEdge(second.id,delta,true)){connected=false;break;}
            const auto state=stretch.snapshot();
            const auto& changedClip=state.tracks.front().clips.front();
            const auto clock=nativeClipClock(changedClip);
            const auto mappedLines=sharedPitchLines(state.tracks.front());
            const auto* after=mappedLines.memberFor(first.id);
            if(!after||!after->line||!after->joinsNext){connected=false;break;}
            for(int i=-100;i<=100;++i)
            {
                const auto t=.5+i*.00001;
                const auto mapped=changedClip.startSeconds+nativeTargetTimeAt(clock,t);
                worst=std::max(worst,double(std::abs(before->line->midiAt(20.+t)-after->line->midiAt(mapped))));
            }
        }
        check("asymmetric_resize_preserves_both_halves_of_shared_bridge",connected&&worst<.0005);
        log+="shared_bridge_max_error_MIDI="+juce::String(worst,9)+"\n";
    }
    ProjectModel model;model.resetDocument(data);const auto original=model.contentFingerprint();
    model.setNotesUtauConsonantVelocity({note.id},200);const auto changed=model.snapshot();const auto& edited=changed.tracks[0].clips[0].notes[0];
    check("actual_Model_velocity_keeps_nonlinear_pitch",std::abs(edited.consonantSeconds-.1)<1.e-9&&maximumError(bezier,edited.pitchControlPoints)<.0005);
    check("actual_source_clock_and_curve_share_attack_map",std::abs(nativeSourceTimeAt(nativeClipClock(changed.tracks[0].clips[0]),.1)-.2)<1.e-8);
    check("velocity_is_one_atomic_undo",model.undo()&&model.contentFingerprint()==original);model.redo();
    const auto project=root.getChildFile("nonlinear.hjpx");ProjectModel cold;
    check("nonlinear_curve_cold_read",model.save(project,error)&&cold.load(project,error)&&maximumError(bezier,cold.snapshot().tracks[0].clips[0].notes[0].pitchControlPoints)<.0005);
    check("source_PCM_never_rewritten",juce::SHA256(wave).toHexString()==sourceSHA);
    // Export the REAL host controller target for a separate offline audio/F0
    // check. The 220Hz source reference above is truthful, not a fabricated C4.
    const auto coldData=cold.snapshot();juce::String expected="seconds,midi\n";bool targetReady=false;
    if(!coldData.tracks.empty())for(const auto& p:AudioEngine::projectTrackNotePitch(coldData.tracks[0],coldData.nativeConnections))
        if(p.noteId==note.id&&p.continuousLocalCents)
        {
            for(int i=0;i<=400;++i){const auto t=i*.0025;expected+=juce::String(t,9)+","+juce::String(p.midiNote+p.continuousLocalCents(t)/100.f,9)+"\n";}
            targetReady=true;
        }
    check("offline_audio_oracle_uses_actual_host_target",targetReady&&root.getChildFile("expected-target.csv").replaceWithText(expected));

    // Regression: a source contour is linear between detector samples. The
    // clock corner is generally NOT on that grid and must split that interval.
    auto contourData=data;contourData.tracks[0].clips[0].notes[0].pitchControlPoints.clear();
    contourData.tracks[0].clips[0].notes[0].contour={{0,0,0,true},{1,1200,1200,true}};
    ProjectModel contourModel;contourModel.resetDocument(contourData);contourModel.setNotesUtauConsonantVelocity({note.id},200);
    const auto contourNote=contourModel.snapshot().tracks[0].clips[0].notes[0];
    check("raw_source_contour_split_at_actual_clock_corner",contourNote.contour.size()==3
        &&std::abs(evaluatePitchCurve(ownPitchPoints(contourNote),.05)-61.2)<.0005);

    auto partsData=data;auto child=partsData.tracks[0].clips[0];child.id="physical-child";child.notes.clear();
    auto& parent=partsData.tracks[0].clips[0];parent.sourceFile=juce::File{};parent.sourceTimeMap.clear();
    parent.parts={child};parent.notes[0].clipPartId=child.id;parent.nativeAudioLinked=true;
    ProjectModel partsModel;partsModel.resetDocument(partsData);const auto partsBefore=partsModel.contentFingerprint();
    check("velocity_success_reports_true",partsModel.setNotesUtauConsonantVelocity({note.id},200,&error));const auto partsChanged=partsModel.snapshot();
    const auto& actualChild=partsChanged.tracks[0].clips[0].parts[0];
    check("velocity_retimes_real_clipPart_owner_not_parent",std::abs(nativeSourceTimeAt(nativeClipClock(actualChild),.1)-.2)<1.e-8
        &&partsChanged.tracks[0].clips[0].sourceTimeMap.empty());
    check("parts_velocity_is_one_atomic_undo",partsModel.undo()&&partsModel.contentFingerprint()==partsBefore);
    partsModel.redo();const auto partsFile=root.getChildFile("parts-velocity.hjpx");ProjectModel partsCold;
    check("actual_parts_clock_cold_read",partsModel.save(partsFile,error)&&partsCold.load(partsFile,error)
        &&std::abs(nativeSourceTimeAt(nativeClipClock(partsCold.snapshot().tracks[0].clips[0].parts[0]),.1)-.2)<1.e-8);
    auto overlapData=partsData;auto overlapping=overlapData.tracks[0].clips[0].notes[0];
    overlapping.id="unrelated-overlapping-reader";overlapping.startSeconds=.05;
    overlapData.tracks[0].clips[0].notes.push_back(overlapping);ProjectModel refused;refused.resetDocument(overlapData);
    const auto refusedBefore=ProjectModel::canonicalStateFingerprint(refused.snapshot());juce::String refusal;
    const auto refusedResult=refused.setNotesUtauConsonantVelocity({note.id},200,&refusal);
    check("ambiguous_physical_owner_rejects_without_state_or_undo",!refusedResult&&!refusal.isEmpty()
        &&ProjectModel::canonicalStateFingerprint(refused.snapshot())==refusedBefore&&!refused.undo());
    juce::String noChangeError="stale error";const auto unchangedRevision=model.revisionNumber();
    check("unchanged_velocity_clears_error_without_edit",!model.setNotesUtauConsonantVelocity({note.id},200,&noChangeError)
        &&noChangeError.isEmpty()&&model.revisionNumber()==unchangedRevision);

    auto scoreData=partsData;auto& scoreParent=scoreData.tracks[0].clips[0];auto& scoreChild=scoreParent.parts[0];
    scoreParent.durationSeconds=2;scoreParent.notes[0].startSeconds=1;scoreParent.notes[0].consonantSeconds=0;
    scoreParent.notes[0].nativeScoreMaterialAligned=true;scoreParent.notes[0].nativeSourceStartSeconds=0;
    scoreParent.notes[0].nativeSourceEndSeconds=1.2;scoreParent.notes[0].materialSourceStartSeconds=0;
    scoreParent.notes[0].materialSourceEndSeconds=1.2;
    NativeSegment scoreC;scoreC.role=NativeSegmentRole::consonant;scoreC.sourceStartSeconds=0;scoreC.sourceEndSeconds=.2;scoreC.alignmentSeconds=.2;
    NativeSegment scoreV;scoreV.role=NativeSegmentRole::vowel;scoreV.sourceStartSeconds=.2;scoreV.sourceEndSeconds=1.2;scoreV.alignmentSeconds=.2;scoreV.stretchable=true;
    scoreParent.notes[0].nativeSegments={scoreC,scoreV};scoreChild.startSeconds=.8;
    scoreChild.durationSeconds=scoreChild.sourceDurationSeconds=1.2;scoreChild.sourceTimeMap={{0,0},{1.2,1.2}};
    ProjectModel scoreModel;scoreModel.resetDocument(scoreData);scoreModel.setNotesUtauConsonantVelocity({note.id},200);
    const auto scoreChanged=scoreModel.snapshot();const auto& scoreOwner=scoreChanged.tracks[0].clips[0].parts[0];
    check("score_preP_C_equals_P_velocity_changes_actual_audio",std::abs(scoreOwner.startSeconds-.9)<1.e-8
        &&std::abs(nativeSourceTimeAt(nativeClipClock(scoreOwner),1.-scoreOwner.startSeconds)-.2)<1.e-8
        &&scoreChanged.tracks[0].clips[0].notes[0].startSeconds==1.);
    // Real CVVC segmentation uses C.align=C.start, V.align=P. The
    // syllable score P must come from its owner clock, never min(zone.align).
    auto cvvcData=scoreData;auto& cvvcParent=cvvcData.tracks[0].clips[0];auto& cvvcOwner=cvvcParent.parts[0];
    auto& cvvcNote=cvvcParent.notes[0];cvvcNote.nativeSegments[0].alignmentSeconds=0;
    cvvcNote.materialAudioId="cvvc-audio";cvvcNote.materialRegionId="cvvc-row";cvvcOwner.materialSourceFingerprint=sourceSHA;
    auto cvvcLocal=cvvcNote;cvvcLocal.startSeconds-=cvvcOwner.startSeconds;const auto cvvcClock=nativeClipClock(cvvcOwner);
    const auto cvvcRow=nativeNoteSourceTiming(cvvcLocal,cvvcOwner,cvvcClock);
    const auto legacyClock = [](const ClipData& clip)
    {
        auto result = nativeSourceTimeMap(nativeAudioPreviewClip(clip));
        for (auto& point : result) point.targetSeconds += clip.audioStartSeconds;
        return result;
    };
    const auto matchesLegacyClock = [&](const ClipData& clip)
    {
        const auto before = legacyClock(clip), after = nativeClipClock(clip);
        return before.size() == after.size() && std::equal(before.begin(), before.end(), after.begin(), [](auto a, auto b)
            { return a.targetSeconds == b.targetSeconds && a.sourceSeconds == b.sourceSeconds; });
    };
    auto padded = cvvcOwner;
    padded.durationSeconds = 2.; padded.audioStartSeconds = .2; padded.audioDurationSeconds = 1.3;
    padded.sourceDurationSeconds = 0.; // exercise the effective-duration fallback
    padded.sourceTimeMap = {{.2, 0.}, {.5, .6}, {1.5, 1.3}};
    check("clock_projection_matches_copied_preview_with_explicit_anchors", matchesLegacyClock(cvvcOwner) && matchesLegacyClock(padded));
    padded.sourceTimeMap.clear();
    padded.notes = {cvvcLocal};
    padded.notes.front().startSeconds = .31;
    padded.notes.front().consonantSeconds = .13;
    padded.notes.front().attackSpeed = 1.6f;
    check("clock_projection_matches_copied_preview_with_implicit_attack", matchesLegacyClock(padded));
    NativeScoreMaterialSupport projectedSupport, copiedSupport;
    check("score_support_accepts_explicit_owner_local_onset_identically",
        nativeScoreMaterialAudioSupportAt(cvvcNote, cvvcNote.startSeconds - cvvcOwner.startSeconds, cvvcOwner, cvvcClock, projectedSupport, error)
        && nativeScoreMaterialAudioSupport(cvvcLocal, cvvcOwner, cvvcClock, copiedSupport, error)
        && projectedSupport.alignmentSource == copiedSupport.alignmentSource
        && projectedSupport.targetBegin == copiedSupport.targetBegin && projectedSupport.targetEnd == copiedSupport.targetEnd);
    check("CVVC_zone_C_alignment_does_not_replace_physical_score_P",std::abs(cvvcRow.alignmentSeconds-.2)<1.e-8
        &&cvvcRow.segments.size()==2&&cvvcRow.segments[0].alignmentSeconds==0&&cvvcRow.segments[1].alignmentSeconds==.2
        &&cvvcNote.nativeSegments[0].alignmentSeconds==0&&cvvcOwner.materialSourceFingerprint==sourceSHA);
    NativeScoreMaterialSupport cvvcSupport;
    check("CVVC_score_audio_support_uses_existing_clock_P",nativeScoreMaterialAudioSupport(cvvcLocal,cvvcOwner,cvvcClock,cvvcSupport,error)
        &&std::abs(cvvcSupport.alignmentSource-.2)<1.e-8&&std::abs(cvvcSupport.targetBegin)<1.e-8);
    NativeScoreMaterialSource retained;retained.noteId=cvvcNote.id;retained.audio=wave;retained.audioId=cvvcNote.materialAudioId;
    retained.regionId=cvvcNote.materialRegionId;retained.scoreStart=cvvcNote.startSeconds;retained.scoreDuration=cvvcNote.durationSeconds;
    retained.row=cvvcRow;retained.consonantVelocityKnown=false;std::vector<NativeScoreMaterialGroup> retainedClocks;
    bool retainedExact=planNativeScoreMaterialClocks({retained},retainedClocks,error)&&retainedClocks.size()==1;
    if(retainedExact)for(const auto t:{.8,1.,1.1,1.5,2.})retainedExact&=std::abs(nativeSourceTimeAt(retainedClocks[0].clock,t)
        -nativeSourceTimeAt(cvvcClock,t-cvvcOwner.startSeconds))<1.e-8;
    check("CVVC_unselected_node_context_rebuild_keeps_original_P_and_source_clock",retainedExact);
    auto budgetData=scoreData;auto& budgetParent=budgetData.tracks[0].clips[0];auto& budgetOwner=budgetParent.parts[0];
    budgetParent.notes[0].utauConsonantVelocity=inheritedUtauConsonantVelocity;
    budgetOwner.startSeconds=.976;budgetOwner.durationSeconds=1.024;budgetOwner.sourceTimeMap={{0,0},{.024,.2},{1.024,1.2}};
    // This is an independent, unsourced protocol score predecessor, not a
    // second physical reader in the linked parent. Do not clone the measured
    // 1s source contour into a .03s stub: that creates an actual cross-note
    // shared handle (.97..1.97) which the production clock gate MUST refuse.
    ClipData priorScore;priorScore.id="previous-short-score-owner";priorScore.startSeconds=.97;
    priorScore.durationSeconds=priorScore.sourceDurationSeconds=.03;
    NoteData previous;previous.id="previous-short-score";previous.label="a";previous.durationSeconds=.03;
    previous.midiNote=60;previous.sourceMidiCenter=-1;previous.sourcePitchMeasured=false;
    previous.contour={{0,0,0,true},{.03,0,0,true}};priorScore.notes={previous};
    budgetData.tracks[0].clips.push_back(std::move(priorScore));
    ProjectModel budgetModel;budgetModel.resetDocument(budgetData);
    const auto budgetExplicit=budgetModel.setNotesUtauConsonantVelocity({note.id},200,&error);
    const auto explicitBegin=budgetModel.snapshot().tracks[0].clips[0].parts[0].startSeconds;
    log+="budget_explicit_changed="+juce::String(int(budgetExplicit))+" owner_begin="+juce::String(explicitBegin,9)+" reason="+error+"\n";
    check("explicit_speed_after_unknown_budget_uses_physical_source_C",budgetExplicit&&error.isEmpty()&&std::abs(explicitBegin-.9)<1.e-8);
    const auto budgetReset=budgetModel.setNotesUtauConsonantVelocity({note.id},inheritedUtauConsonantVelocity,&error);
    const auto resetBegin=budgetModel.snapshot().tracks[0].clips[0].parts[0].startSeconds;
    log+="budget_reset_changed="+juce::String(int(budgetReset))+" owner_begin="+juce::String(resetBegin,9)+" reason="+error+"\n";
    check("reset_unknown_speed_consumes_actual_previous_note_budget",budgetReset&&error.isEmpty()&&std::abs(resetBegin-.976)<1.e-8);

    // The real shared line has a neighbour tangent of 8 MIDI/s at A's last
    // handle; the two-point local reconstruction incorrectly has tangent zero.
    auto sharedClip=clip;sharedClip.id="shared-natural";sharedClip.durationSeconds=sharedClip.sourceDurationSeconds=2;
    sharedClip.sourceTimeMap={{0,0},{2,2}};
    auto a=note;a.id="shared-A";a.nativeIndependentPitch=false;a.consonantSeconds=0;a.materialTargetPitchLocked=true;
    a.pitchControlPoints={{0,60},{.5,64}};
    auto b=a;b.id="shared-B";b.startSeconds=1;b.pitchControlPoints={{0,68},{1,76}};
    sharedClip.notes={a,b};TrackData sharedTrack=track;sharedTrack.clips={sharedClip};
    const auto sharedBefore=sharedPitchLines(sharedTrack);const auto* beforeMember=sharedBefore.memberFor(a.id);
    const auto rigidMove=planNativeNoteMove(sharedClip,{a.id,b.id},.1,0,NativeNoteTimeEdit::move,false,&sharedBefore);
    bool rigidExact=rigidMove.has_value()&&beforeMember;
    if(rigidExact){auto afterTrack=sharedTrack;afterTrack.clips={rigidMove->clip};const auto after=sharedPitchLines(afterTrack);
        const auto* member=after.memberFor(a.id);rigidExact=member&&std::abs(beforeMember->line->midiAt(.125)-member->line->midiAt(.225))<.0005;}
    check("rigid_shared_natural_move_keeps_global_tangent",rigidExact);
    const auto stretch=planNativeNoteMove(sharedClip,{a.id},.2,0,NativeNoteTimeEdit::rightEdge,false,&sharedBefore);
    bool stretchExact=stretch.has_value()&&beforeMember;
    if(stretchExact){auto afterTrack=sharedTrack;afterTrack.clips={stretch->clip};const auto after=sharedPitchLines(afterTrack);
        const auto* member=after.memberFor(a.id);const auto oldClock=nativeClipClock(sharedClip),newClock=nativeClipClock(stretch->clip);
        if(!member)stretchExact=false;else for(int i=0;i<=2000;++i){const auto t=i/1000.;
            const auto mapped=stretch->clip.startSeconds+nativeTargetTimeAt(newClock,nativeSourceTimeAt(oldClock,t));
            stretchExact&=std::abs(beforeMember->line->midiAt(t)-member->line->midiAt(mapped))<.0005;}}
    check("nonlinear_shared_natural_uses_global_not_note_local_context",stretchExact);
    auto velocityShared=sharedTrack;velocityShared.clips[0].notes[0].consonantSeconds=.2;
    ProjectData velocitySharedData;velocitySharedData.tracks={velocityShared};ProjectModel velocitySharedModel;
    velocitySharedModel.resetDocument(velocitySharedData);const auto naturalHash=velocitySharedModel.contentFingerprint();
    velocitySharedModel.setNotesUtauConsonantVelocity({a.id},200);const auto velocitySharedAfter=sharedPitchLines(velocitySharedModel.snapshot().tracks[0]);
    const auto* velocityMember=velocitySharedAfter.memberFor(a.id);bool velocityNatural=velocityMember&&beforeMember;
    // One pitch line per track: a velocity edit retimes the whole line, so the
    // frozen-natural guarantee is that THIS note own span keeps its heard curve
    // (the neighbouring span is retimed by its own clock, not by this edit).
    if(velocityNatural){const auto span=a.durationSeconds;
        for(int i=0;i<=std::max(1,int(span*1000.));++i){const auto t=i/1000.;
            if(t>span)break;
            velocityNatural&=std::abs(beforeMember->line->midiAt(t)-velocityMember->line->midiAt(map(t)))<.0005;}}
    check("actual_Model_velocity_freezes_full_shared_natural_context",velocityNatural);
    check("shared_natural_velocity_undo_restores_original_handles",velocitySharedModel.undo()&&velocitySharedModel.contentFingerprint()==naturalHash);
    auto longHandleData=velocitySharedData;longHandleData.tracks[0].clips[0].notes[0].pitchControlPoints.push_back({1.5,72});
    longHandleData.tracks[0].clips[0].notes[1].consonantSeconds=.2;
    ProjectModel longHandleModel;longHandleModel.resetDocument(longHandleData);
    const auto longHandleBefore=ProjectModel::canonicalStateFingerprint(longHandleModel.snapshot());juce::String longHandleError;
    check("cross_note_long_handle_velocity_refusal_is_atomic_and_diagnostic",!longHandleModel.setNotesUtauConsonantVelocity({b.id},200,&longHandleError)
        &&!longHandleError.isEmpty()&&ProjectModel::canonicalStateFingerprint(longHandleModel.snapshot())==longHandleBefore&&!longHandleModel.undo());
    ProjectModel alignmentModel;ProjectData alignmentData;alignmentData.tracks={sharedTrack};alignmentModel.resetDocument(alignmentData);
    const auto alignmentBefore=ProjectModel::canonicalStateFingerprint(alignmentModel.snapshot());juce::String alignmentError;
    check("alignment_shared_natural_refusal_preserves_original_state",!alignmentModel.alignNotePreutteranceToGrid(a.id,.25,alignmentError)
        &&!alignmentError.isEmpty()&&ProjectModel::canonicalStateFingerprint(alignmentModel.snapshot())==alignmentBefore&&!alignmentModel.undo());
    auto externalTrack=sharedTrack;auto externalA=sharedClip,externalB=sharedClip;
    externalA.id="external-A-owner";externalA.durationSeconds=externalA.sourceDurationSeconds=1;
    externalA.sourceTimeMap={{0,0},{1,1}};externalA.notes={a};externalA.nativePitchGroupId="external-shared-natural";
    externalB=externalA;externalB.id="external-B-owner";externalB.startSeconds=1;auto externalNote=b;externalNote.startSeconds=0;
    externalB.notes={externalNote};externalTrack.clips={externalA,externalB};const auto externalLines=sharedPitchLines(externalTrack);
    check("cross_parent_natural_partial_transaction_is_rejected",!planNativeNoteMove(externalA,{a.id},.2,0,NativeNoteTimeEdit::rightEdge,false,&externalLines));

    const auto ust=root.getChildFile("fractional-velocity.ust");
    ust.replaceWithText("[#VERSION]\nUST Version1.2\n[#SETTING]\nTempo=120\n[#0000]\nLength=480\nLyric=ka\nNoteNum=60\nVelocity=123.5\n[#TRACKEND]\n");
    ProjectModel fractionalUst;juce::StringArray ustWarnings;
    bool ustExact=fractionalUst.addUstFile(ust,error,ustWarnings,ProjectModel::UstImportMode::replaceProject);
    if(ustExact){const auto importedUst=fractionalUst.snapshot();ustExact=importedUst.tracks.size()==1&&importedUst.tracks[0].clips.size()==1
        &&importedUst.tracks[0].clips[0].notes.size()==1&&importedUst.tracks[0].clips[0].notes[0].importedConsonantVelocity==123.5;}
    check("UST_fractional_velocity_not_rounded_in_native_carrier",ustExact);
    const auto ustColdFile=root.getChildFile("ust-fractional-cold.hjpx");ProjectModel ustCold;
    check("UST_fractional_velocity_cold_read",ustExact&&fractionalUst.save(ustColdFile,error)&&ustCold.load(ustColdFile,error)
        &&ustCold.snapshot().tracks[0].clips[0].notes[0].importedConsonantVelocity==123.5);

    SampleRegionSetting bridge;bridge.name="i_g";bridge.pronunciationKind=PronunciationKind::transition;
    bridge.regionStartSeconds=.1;bridge.regionEndSeconds=.24;bridge.nativeTransition=NativeTransitionShape{1,.14,"test-source"};
    NativeScoreMaterialGroup bridgeClock;
    check("unknown_speed_uses_real_short_note_budget",planNativeAutomaticBridgeClock(bridge,1.,.2,.08,100.,false,bridgeClock,error)
        &&std::abs(bridgeClock.targetEnd-bridgeClock.targetBegin-.064)<1.e-9&&std::abs(bridgeClock.clock[1].targetSeconds-bridgeClock.targetBegin-.04)<1.e-9);
    check("explicit_velocity_is_not_silently_clamped",!planNativeAutomaticBridgeClock(bridge,1.,.2,.08,100.,true,bridgeClock,error));
    check("fractional_source_velocity_is_not_rounded",planNativeAutomaticBridgeClock(bridge,1.,.2,.5,123.5,true,bridgeClock,error)
        &&std::abs(bridgeClock.targetEnd-bridgeClock.clock[1].targetSeconds-.1*std::exp2((100.-123.5)/100.))<1.e-9);
    check("unknown_long_note_preserves_natural_consonant",planNativeAutomaticBridgeClock(bridge,1.,.2,.5,100.,false,bridgeClock,error)
        &&std::abs(bridgeClock.targetEnd-bridgeClock.clock[1].targetSeconds-.1)<1.e-9);

    const auto ustx=root.getChildFile("velocity.ustx");
    ustx.replaceWithText("ustx_version: '0.10'\nresolution: 480\ntracks: [{track_name: Empty}, {track_name: Voice}]\nvoice_parts:\n- track_no: 1\n  position: 0\n  notes:\n  - {position: 0, duration: 480, tone: 60, lyric: ka, phoneme_expressions: [{index: 0, abbr: vel, value: 123.5}]}\n  - {position: 480, duration: 480, tone: 60, lyric: ta}\n  - {position: 960, duration: 480, tone: 60, lyric: shi, phoneme_expressions: [{index: 0, abbr: vel, value: 120}, {index: 1, abbr: vel, value: 160}]}\n");
    juce::StringArray warnings;ProjectModel imported;
    check("USTX_empty_lane_and_original_order_retained",imported.addUstFile(ustx,error,warnings,ProjectModel::UstImportMode::replaceProject)
        &&imported.snapshot().tracks.size()==2&&imported.snapshot().tracks[0].name=="Empty"&&imported.snapshot().tracks[0].clips.empty());
    if(imported.snapshot().tracks.size()==2&&imported.snapshot().tracks[1].clips.size()==1)
    {
        const auto notes=imported.snapshot().tracks[1].clips[0].notes;
        check("USTX_explicit_fractional_velocity_preserved",notes.size()==3&&notes[0].importedConsonantVelocity&&*notes[0].importedConsonantVelocity==123.5);
        check("USTX_missing_velocity_remains_unknown",notes.size()==3&&!notes[1].importedConsonantVelocity&&notes[1].utauConsonantVelocity==inheritedUtauConsonantVelocity);
        check("different_phoneme_velocities_never_silently_collapse",notes.size()==3&&notes[2].importedConsonantVelocityAmbiguous&&!notes[2].importedConsonantVelocity);
        const auto file=root.getChildFile("velocity-cold.hjpx");ProjectModel loaded;
        check("import_velocity_semantics_cold_read",imported.save(file,error)&&loaded.load(file,error)
            &&loaded.snapshot().tracks[1].clips[0].notes[0].importedConsonantVelocity==notes[0].importedConsonantVelocity
            &&loaded.snapshot().tracks[1].clips[0].notes[2].importedConsonantVelocityAmbiguous);
    }
    const auto real=juce::File(juce::SystemStats::getEnvironmentVariable("HACHI_TIMING_REAL_USTX",{}));
    if(real.existsAsFile())
    {
        const auto hash=juce::SHA256(real).toHexString();juce::StringArray w;ProjectModel actual;
        const auto parsed=backend::UstxImporter::read(real,error,w);
        const bool loaded=parsed&&actual.addUstFile(real,error,w,ProjectModel::UstImportMode::replaceProject);
        check("real_multitrack_USTX_all_lanes_imported",loaded&&actual.snapshot().tracks.size()==parsed->orderedTracks.size());
        if(loaded)
        {
            bool exact=true;std::size_t count=0;const auto snapshot=actual.snapshot();
            for(std::size_t t=0;t<snapshot.tracks.size();++t)
            {
                exact&=snapshot.tracks[t].name==parsed->orderedTracks[t].name;std::size_t expected=0,actualCount=0;
                for(const auto& n:parsed->orderedTracks[t].notes)expected+=!n.isRest();
                for(const auto& c:snapshot.tracks[t].clips)actualCount+=c.notes.size();
                exact&=actualCount==expected;count+=actualCount;
                log+="real_track="+juce::String(int(t))+" name="+snapshot.tracks[t].name+" notes="+juce::String(int(actualCount))+"\n";
            }
            check("real_track_names_order_and_sounding_note_counts_exact",exact);
            log+="real_total_tracks="+juce::String(int(snapshot.tracks.size()))+" notes="+juce::String(int(count))+"\n";
            const auto file=root.getChildFile("tt11-import-all-tracks.hjpx");ProjectModel loaded;
            check("real_multitrack_one_HJPX_cold_read",actual.save(file,error)&&loaded.load(file,error)&&loaded.snapshot().tracks.size()==snapshot.tracks.size());
        }
        check("original_user_USTX_full_SHA_unchanged",juce::SHA256(real).toHexString()==hash);
    }
    std::cout<<log;root.getChildFile("verification.txt").replaceWithText(log);return ok;
}
}
