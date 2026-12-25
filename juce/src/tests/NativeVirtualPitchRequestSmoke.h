#pragma once
#include "../AudioEngine.h"
#include "../NativeVirtualRenderPlan.h"
#include "../NativeOverlapConnection.h"
#include <iostream>
namespace hachi
{
// Production makeRenderRequest/applyNativeSharedPitch through the existing
// project-aware diagnostic. No NN or media decode needed; not a PCM quality test.
inline bool runNativeVirtualPitchRequestSmoke(const juce::File& output)
{
    if(output.createDirectory().failed())return false;bool ok=true;juce::String log,error;
    const auto check=[&](const char* name,bool pass){ok&=pass;log+=juce::String(name)+"="+(pass?"PASS":"FAIL")+" | "+error+"\n";std::cout<<name<<"="<<pass<<std::endl;error.clear();};
    ProjectData data;TrackData track;track.id="native";track.trackType=TrackType::hachi;track.pitchAlgorithm=PitchAlgorithm::nsfHifigan;track.compose=true;track.smoothOverlaps=false;
    for(int i=0;i<3;++i)
    {
        const juce::String id=i==0?"left":i==1?"bridge":"right";
        ClipData clip;clip.id="owner-"+id;clip.sourceFile=output.getChildFile(id+".wav");clip.startSeconds=i==0?0.:i==1?.8:1.;clip.durationSeconds=clip.sourceDurationSeconds=i==0?1.2:i==1?.6:1.;clip.sourceTimeMap={{0,0},{clip.durationSeconds,clip.durationSeconds}};
        NoteData note;note.id=id;note.label="-";note.durationSeconds=clip.durationSeconds;note.midiNote=note.sourceMidiCenter=i==2?64:60;note.sourcePitchMeasured=true;
        for(int f=0;f<=juce::roundToInt(clip.durationSeconds/.005);++f)
        {const auto time=std::min(clip.durationSeconds,f*.005);note.contour.push_back({time,float(time*2),float(time*2),i!=1&&!(i==0&&time>.98&&time<1.02)});}
        if(i==1){note.nativeUnpitched=true;note.pronunciationKind=PronunciationKind::transition;note.nativeTransition=NativeTransitionShape{1,.3,"fixture"};}
        clip.notes={note};track.clips.push_back(clip);
    }
    data.tracks={track};ProjectModel model;model.resetDocument(data);const auto id=model.createNativeVirtualConnection({"left","bridge","right"},false,error);
    check("valid_route_created",id.isNotEmpty());if(id.isEmpty())return false;
    const auto withoutPitch=model.snapshot();auto withPitch=withoutPitch;withPitch.nativeVirtualGroups[0].automaticPitch=true;
    ProjectData projected;std::vector<NativeVirtualRenderGroup> groups;
    check("active_pitch_derived_in_production_projection",prepareNativeVirtualRender(withPitch,projected,groups,error)&&groups.size()==1&&groups[0].pitch.active);
    if(groups.empty()||!groups[0].pitch.active)return false;
    const auto curves=nativeVirtualResolvedPitchCurves(groups,track.id);const auto& pitch=groups[0].pitch;
    int changed=0,voiced=0,unvoiced=0;bool masks=true,outside=true,finite=true;
    for(int clip=0;clip<3;++clip)
    {
        const auto off=AudioEngine::diagnosticNativeTargetMidi(withoutPitch,0,clip),on=AudioEngine::diagnosticNativeTargetMidi(withPitch,0,clip);
        if(off.empty()||off.size()!=on.size()){masks=outside=finite=false;continue;}
        for(std::size_t f=0;f<off.size();++f)
        {
            const auto time=track.clips[std::size_t(clip)].startSeconds+std::min(track.clips[std::size_t(clip)].durationSeconds,f*.005);
            if(off[f]>0)++voiced;else ++unvoiced;
            masks&=(off[f]>0)==(on[f]>0);finite&=std::isfinite(on[f]);
            if(time<pitch.points.front().timeSeconds-1.e-8||time>pitch.points.back().timeSeconds+1.e-8)outside&=std::abs(off[f]-on[f])<1.e-5;
            else if(off[f]>0&&std::abs(off[f]-on[f])>.01)++changed;
        }
        if(clip==1)check("fully_unvoiced_transition_request_stays_zero",std::all_of(on.begin(),on.end(),[](const auto value){return value==0;}));
    }
    check("voiced_target_frames_really_change",changed>10&&voiced>0);
    check("original_UV_mask_retained_including_internal_dropouts",masks&&unvoiced>0);
    check("far_pitch_and_original_trends_not_rewritten",outside&&finite);
    auto offGroup=withPitch;offGroup.nativeVirtualGroups[0].enabled=false;
    bool exact=true;for(int clip=0;clip<3;++clip)exact&=AudioEngine::diagnosticNativeTargetMidi(data,0,clip)==AudioEngine::diagnosticNativeTargetMidi(offGroup,0,clip);
    check("disabled_group_restores_original_request_bit_exact",exact);
    const auto suffix=nativeVirtualPitchCacheSuffix(curves,track.clips[0]);auto edited=curves;edited[0].points[edited[0].points.size()/2].targetMidi+=.5f;
    check("virtual_pitch_changes_invalidate_native_request_cache",!suffix.empty()&&suffix!=nativeVirtualPitchCacheSuffix(edited,track.clips[0]));
    auto unrelated=track.clips[0];unrelated.notes[0].id="not-in-group";
    check("unrelated_or_no_pitch_requests_keep_legacy_cache_key",nativeVirtualPitchCacheSuffix(curves,unrelated).empty()&&nativeVirtualPitchCacheSuffix({},track.clips[0]).empty());
    auto protectedProject=withPitch;protectedProject.tracks[0].clips[0].notes[0].pitchControlPoints={{0,60},{1.2,61}};
    auto protectedOff=protectedProject;protectedOff.nativeVirtualGroups[0].automaticPitch=false;
    check("automatic_glide_does_not_override_manual_note_curve",AudioEngine::diagnosticNativeTargetMidi(protectedProject,0,0)==AudioEngine::diagnosticNativeTargetMidi(protectedOff,0,0));
    auto legacy=data;legacy.tracks[0].clips.erase(legacy.tracks[0].clips.begin()+1);auto& head=legacy.tracks[0].clips[0];head.durationSeconds=head.sourceDurationSeconds=head.notes[0].durationSeconds=1.;head.sourceTimeMap={{0,0},{1,1}};
    NativeConnection graph;graph.id="legacy-host-curve";graph.leftNoteId="left";graph.rightNoteId="right";graph.type="pitch-portamento";graph.pitchCurve={{.95,60},{1.05,64}};legacy.nativeConnections={graph};
    const auto legacyResolved=resolvedConnectionPitchCurves(legacy.tracks[0],legacy.nativeConnections);
    check("legacy_overlay_control_fixture_is_nonvacuously_active",legacyResolved.size()==1&&legacyResolved[0].active);
    const auto base=sharedPitchLines(legacy.tracks[0],legacy.nativeConnections);
    const auto same=overlayResolvedConnectionPitchCurves(legacy.tracks[0],sharedPitchLines(legacy.tracks[0]),resolvedConnectionPitchCurves(legacy.tracks[0],legacy.nativeConnections));
    bool equivalent=base.byNote.size()==same.byNote.size();for(const auto& [note,member]:base.byNote){const auto* other=same.memberFor(note);if(!other){equivalent=false;continue;}for(double time=0;time<2.;time+=.005)equivalent&=member.line->midiAt(time)==other->line->midiAt(time);}
    check("legacy_and_virtual_share_exact_same_overlay_authority",equivalent);
    // Unlike the legacy fixture above, this VC has real voiced F0 and can
    // contaminate the target if its OWN controls accidentally become authority.
    auto pitched=withPitch;
    for(auto& clip:pitched.tracks[0].clips)for(auto& note:clip.notes)
    {
        note.nativeUnpitched=false;
        note.materialTargetPitchLocked=note.nativeSourceTrendTranspose=true;
        note.drift=0;note.modulation=1;
        for(auto& point:note.contour)point.voiced=note.id=="bridge"||!(note.id=="left"&&point.timeSeconds>.70&&point.timeSeconds<.74);
    }
    const auto samples=[&](const ProjectData& project,const juce::String& note)
    {return AudioEngine::diagnosticPreparedNativeTargetMidi(project,note);};
    const auto leftRequest=samples(pitched,"left"),rightRequest=samples(pitched,"right"),vcRequest=samples(pitched,"bridge");
    projected={};groups.clear();
    const bool pitchedPrepared=prepareNativeVirtualRender(pitched,projected,groups,error)&&groups.size()==1&&groups[0].pitch.active;
    check("pitched_VC_prepares_actual_active_request_without_media",pitchedPrepared&&!leftRequest.empty()&&!rightRequest.empty()
        &&std::count_if(vcRequest.begin(),vcRequest.end(),[](const auto& frame){return frame.second>0;})>20);
    auto adversarial=pitched;auto& vc=adversarial.tracks[0].clips[1].notes[0];
    vc.midiNote=109;vc.sourceMidiCenter=35;vc.drift=3.5f;vc.modulation=2.75f;
    vc.pitchControlPoints={{0,101},{.3,118},{.6,107}};
    vc.vibratoEnabled=true;vc.vibratoLengthPercent=100;vc.vibratoDepthCents=650;vc.vibratoCycleMs=37;
    for(auto& point:vc.contour){point.relativeCents+=4300;point.withoutVibratoCents-=2100;point.hasManualTarget=true;point.manualTargetCents=1700;}
    const auto adversarialLeft=samples(adversarial,"left"),adversarialRight=samples(adversarial,"right");
    check("pitched_VC_own_pitch_controls_do_not_change_ordinary_prepared_requests",
        !leftRequest.empty()&&!rightRequest.empty()&&leftRequest==adversarialLeft&&rightRequest==adversarialRight);
    int uvCount=0;bool uvRetained=leftRequest.size()==adversarialLeft.size();
    for(std::size_t i=0;i<leftRequest.size()&&i<adversarialLeft.size();++i)
    {if(leftRequest[i].second==0){++uvCount;uvRetained&=adversarialLeft[i].second==0;}}
    check("pitched_VC_adversarial_controls_preserve_ordinary_UV_frames",uvRetained&&uvCount>0);
    // Prove the adversarial controls are meaningful, not a dummy mutation: the
    // same voiced VC without group authority really does request another pitch.
    auto vcOwn=pitched,vcOwnEdited=adversarial;vcOwn.nativeVirtualGroups.clear();vcOwnEdited.nativeVirtualGroups.clear();
    check("pitched_VC_adversarial_own_controls_are_nonvacuous",samples(vcOwn,"bridge")!=samples(vcOwnEdited,"bridge"));
    auto ordinaryEdit=pitched;ordinaryEdit.tracks[0].clips[2].notes[0].midiNote+=1;
    check("ordinary_target_edit_changes_actual_prepared_requests",!rightRequest.empty()&&samples(ordinaryEdit,"right")!=rightRequest);
    auto windowEdit=pitched;windowEdit.nativeVirtualGroups[0].pitchDurationSeconds=.04;
    check("glide_window_edit_changes_actual_prepared_requests",!leftRequest.empty()&&!rightRequest.empty()
        &&(samples(windowEdit,"left")!=leftRequest||samples(windowEdit,"right")!=rightRequest));
    check("prepared_request_lookup_rejects_missing_ID",samples(pitched,"missing").empty());
    auto duplicate=pitched;duplicate.nativeVirtualGroups.clear();duplicate.tracks[0].clips.push_back(duplicate.tracks[0].clips[0]);
    check("prepared_request_lookup_rejects_ambiguous_ID",samples(duplicate,"left").empty());

    // Put the same three independent owners inside ONE parent. Index lookup
    // cannot select right/bridge here; stable IDs must expand to their own clocks.
    auto compound=pitched;ClipData parent;parent.id="compound";parent.startSeconds=7.;parent.durationSeconds=2.;
    parent.nativeAudioLinked=false;
    for(auto clip:pitched.tracks[0].clips)
    {
        for(auto note:clip.notes){note.clipPartId=clip.id;note.startSeconds+=clip.startSeconds;parent.notes.push_back(std::move(note));}
        clip.notes.clear();parent.parts.push_back(std::move(clip));
    }
    compound.tracks[0].clips={parent};
    bool expandedExact=true;
    for(const auto* note:{"left","bridge","right"})
    {
        const auto before=samples(pitched,note),after=samples(compound,note);
        expandedExact&=!before.empty()&&before.size()==after.size();
        for(std::size_t i=0;i<before.size()&&i<after.size();++i)
            expandedExact&=std::abs(after[i].first-before[i].first-7.)<1.e-8&&std::abs(after[i].second-before[i].second)<1.e-4f;
    }
    check("stable_note_ID_selects_compound_expanded_physical_request",expandedExact);
    auto compoundAdversarial=compound;compoundAdversarial.tracks[0].clips[0].notes[1]=vc;
    compoundAdversarial.tracks[0].clips[0].notes[1].clipPartId=parent.notes[1].clipPartId;
    compoundAdversarial.tracks[0].clips[0].notes[1].startSeconds=parent.notes[1].startSeconds;
    check("compound_pitched_VC_own_controls_leave_ordinary_requests_unchanged",
        !samples(compound,"right").empty()&&samples(compound,"left")==samples(compoundAdversarial,"left")
        &&samples(compound,"right")==samples(compoundAdversarial,"right"));

    // Independent normalization oracle: extended empty rectangle is not the
    // physical request's start/duration. Do not infer timestamps from frame index.
    ProjectData bounds;auto bounded=track;bounded.clips={track.clips[2]};auto& boundedClip=bounded.clips[0];
    boundedClip.startSeconds=4.;boundedClip.durationSeconds=1.5;boundedClip.audioStartSeconds=.25;boundedClip.audioDurationSeconds=.5;
    boundedClip.sourceDurationSeconds=.5;boundedClip.sourceTimeMap={{.25,0},{.75,.5}};
    boundedClip.notes[0].startSeconds=.25;boundedClip.notes[0].durationSeconds=.5;bounds.tracks={bounded};
    const auto boundedRequest=samples(bounds,"right");
    check("prepared_request_uses_normalized_audio_bounds_and_absolute_timestamps",boundedRequest.size()==101
        &&std::abs(boundedRequest.front().first-4.25)<1.e-8&&std::abs(boundedRequest.back().first-4.75)<1.e-8);

    // Native-overlap needs the original compound proof even though requests
    // themselves consume expanded children. Build the physical fixture directly;
    // no source files, Model force-connection side effects or renderer needed.
    ProjectData physical;auto physicalTrack=track;physicalTrack.clips.clear();ClipData linked;
    linked.id="physical-compound";linked.startSeconds=3.;linked.durationSeconds=1.75;linked.nativeAudioLinked=true;
    for(int i=0;i<2;++i)
    {
        auto part=track.clips[i?2:0];part.id=i?"part-b":"part-a";part.startSeconds=i?.75:0.;
        part.durationSeconds=part.sourceDurationSeconds=1.;part.sourceTimeMap={{0,0},{1,1}};
        auto note=part.notes[0];note.id=i?"physical-b":"physical-a";note.clipPartId=part.id;note.startSeconds=part.startSeconds;note.durationSeconds=1.;
        note.pitchControlPoints={{0,note.midiNote},{1,note.midiNote}};note.contour={{0,0,0,true},{1,0,0,true}};
        linked.notes.push_back(note);part.notes.clear();linked.parts.push_back(part);
    }
    physicalTrack.clips={linked};physical.tracks={physicalTrack};NativeConnection overlap;
    overlap.id="physical-overlap";overlap.type="native-overlap";overlap.leftNoteId="physical-a";overlap.rightNoteId="physical-b";
    overlap.boundarySeconds=3.875;overlap.pitchCurveEndpointRelative=true;overlap.pitchCurve={{0,0},{1,0}};
    // Stored offsets are from left END/right P, not the overlap midpoint. The
    // default +/-50ms would reverse this overlapping pair's pitch window.
    overlap.pitchStartOffsetSeconds=-.175;overlap.pitchEndOffsetSeconds=.175;physical.nativeConnections={overlap};
    ResolvedNativeOverlapBoundary proof;
    const auto physicalA=samples(physical,"physical-a"),physicalB=samples(physical,"physical-b");
    const auto at=[](const auto& request,double time)->float
    {for(const auto& frame:request)if(std::abs(frame.first-time)<1.e-8)return frame.second;return -1;};
    const auto physicalCurves=resolvedConnectionPitchCurves(physicalTrack,physical.nativeConnections);
    const bool physicalProof=resolveNativeOverlapBoundary(physicalTrack,overlap,proof,error);
    const auto sharedPhysical=sharedPitchLines(physicalTrack,physical.nativeConnections);
    const auto* member=sharedPhysical.memberFor("physical-a");
    check("physical_protection_limited_to_authored_seam",member&&member->inSplitPitch(3.875)&&!member->inSplitPitch(3.8)&&!member->inSplitPitch(3.95));
    bool identical=true;
    for(int i=-9;i<=9;++i){const double t=3.875+i*.005;
        identical&=at(physicalA,t)>0&&std::abs(at(physicalA,t)-at(physicalB,t))<1.e-4;}
    check("physical_overlap_both_owners_read_same_curve",identical);
    error+=" A_mid="+juce::String(at(physicalA,3.875),6)+" B_mid="+juce::String(at(physicalB,3.875),6)
        +" curves="+juce::String(int(physicalCurves.size()));
    if(!physicalCurves.empty())error+=" active="+juce::String(physicalCurves[0].active?1:0)+" issue="+physicalCurves[0].issue;
    check("native_overlap_uses_unexpanded_physical_authority_with_expanded_requests",
        physicalProof&&physicalCurves.size()==1&&physicalCurves[0].active&&!physicalA.empty()&&!physicalB.empty()
        &&std::abs(at(physicalA,3.875)-62.f)<1.e-4f&&std::abs(at(physicalB,3.875)-62.f)<1.e-4f
        &&std::abs(physicalA.front().first-3.)<1.e-8&&std::abs(physicalB.front().first-3.75)<1.e-8);
    output.getChildFile("verification.txt").replaceWithText(log);return ok;
}
}
