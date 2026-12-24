#pragma once
#include "../NativeVirtualGroupIO.h"
#include "../NativeVirtualRenderPlan.h"
#include <iostream>

namespace hachi
{
// Real Model transactions/serialization; owned synthetic metadata-grid oracle,
// NOT an acoustic F0 measurement of the silent WAV fixtures. No decoder/NN or
// renderer is run. Each immutable full-file grid covers the actual file and its
// nonzero source-absolute owner offset (0/10/20s), including the physical end.
inline bool runNativeVirtualGeneratePitchSmoke(const juce::File& output)
{
    if(output.createDirectory().failed())return false;bool ok=true;juce::String error,log;
    const auto check=[&](const char* name,bool pass){ok&=pass;log+=juce::String(name)+"="+(pass?"PASS":"FAIL")+" | "+error+"\n";std::cout<<name<<"="<<pass<<std::endl;error.clear();};
    ProjectData data;TrackData track;track.id="generate-track";track.trackType=TrackType::hachi;track.compose=true;track.pitchAlgorithm=PitchAlgorithm::nsfHifigan;
    for(int i=0;i<3;++i)
    {
        const auto lead=i==0?0.:i==1?.09:.12,total=.24+lead;
        ClipData clip;clip.id="owner-"+juce::String(i);clip.sourceFile=output.getChildFile("source-"+juce::String(i)+".wav");clip.startSeconds=i*.24-lead;
        clip.sourceOffsetSeconds=i*10.;const auto fileDuration=clip.sourceOffsetSeconds+total;
        clip.durationSeconds=clip.sourceDurationSeconds=total;clip.sourceTimeMap={{0,0},{total,total}};
        juce::AudioBuffer<float> pcm(1,int(std::ceil(fileDuration*48000)));pcm.clear();auto stream=clip.sourceFile.createOutputStream();juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatWriter> writer(wav.createWriterFor(stream.release(),48000,1,16,{},0));
        if(!writer||!writer->writeFromAudioSampleBuffer(pcm,0,pcm.getNumSamples()))return false;writer.reset();
        // Two supported legal glides; a 60->70 fixture contradicts the 7st gate.
        const float midi=i==0?63.f:i==1?60.f:66.f;
        auto raw=std::make_shared<std::vector<NativeSourcePitchPoint>>();for(int f=0;f*.005<fileDuration-1.e-9;++f)raw->push_back({f*.005,midi,midi,true});raw->push_back({fileDuration,midi,midi,true});
        clip.nativeSourcePitch=raw;clip.nativeSourcePitchComplete=true;
        NoteData n;n.id="note-"+juce::String(i);n.label="ordinary";n.startSeconds=lead;n.durationSeconds=.24;n.midiNote=n.sourceMidiCenter=midi;
        n.sourcePitchMeasured=true;n.nativeSourceTrendTranspose=true;n.materialTargetPitchLocked=true;n.nativeScoreMaterialAligned=true;
        n.nativeProvenance="synthetic-grid-oracle";
        n.materialAudioId="audio-"+juce::String(i);n.materialRegionId="region-"+juce::String(i);n.nativeSourceStartSeconds=n.materialSourceStartSeconds=clip.sourceOffsetSeconds;n.nativeSourceEndSeconds=n.materialSourceEndSeconds=fileDuration;
        if(lead>0){NativeSegment c;c.id="C";c.role=NativeSegmentRole::consonant;c.sourceEndSeconds=c.alignmentSeconds=lead;c.stretchable=false;n.nativeSegments.push_back(c);}
        NativeSegment v;v.id="V";v.role=NativeSegmentRole::vowel;v.sourceStartSeconds=v.alignmentSeconds=lead;v.sourceEndSeconds=total;n.nativeSegments.push_back(v);
        for(int f=0;f<=48;++f){PitchPoint p;p.timeSeconds=f*.005;p.voiced=true;n.contour.push_back(p);}clip.notes.push_back(n);track.clips.push_back(clip);
    }
    NativeVirtualGroup group;group.id="generate-group";group.trackId=track.id;group.sharedPitch=true;group.automaticPitch=true;group.pitchDurationSeconds=.2;
    for(const auto& c:track.clips)group.orderedNoteIds.push_back(c.notes[0].id);data.tracks={track};data.nativeVirtualGroups={group};
    const auto payload=[](const NativeVirtualGroup& g){return nativeVirtualGroupTree(g).toXmlString();};
    const auto authored=[](ProjectData d){d.nativeVirtualGroups.clear();ProjectModel tiny;tiny.resetDocument(std::move(d));return tiny.contentFingerprint();};
    ProjectModel model;model.resetDocument(data);const auto before=model.contentFingerprint();const auto originalNotes=authored(data);
    const auto oldFile=output.getChildFile("old-empty-shared.hjpx");ProjectModel oldCold;
    check("old_saved_shared_group_load_does_not_generate",model.save(oldFile,error)&&oldCold.load(oldFile,error)&&oldCold.snapshot().nativeVirtualGroups[0].hopPitchCurves.empty()&&oldCold.snapshot().nativeVirtualGroups[0].pitchCurve.empty());
    juce::String diagnostic;
    check("explicit_shared_group_generate_commits_actual_local_hops",model.generateNativeVirtualPitch(group.id,error,false,&diagnostic)&&model.snapshot().nativeVirtualGroups[0].sharedPitch&&model.snapshot().nativeVirtualGroups[0].hopPitchCurves.size()==2);
    const auto generated=model.snapshot();const auto generatedFingerprint=model.contentFingerprint();const auto generatedPayload=payload(generated.nativeVirtualGroups[0]);
    NativeVirtualConnectionPlan geometry;resolveNativeVirtualGroup(generated.tracks[0],generated.nativeVirtualGroups[0],geometry,error);
    const auto frozen=planNativeVirtualPitch(generated.tracks[0],generated.nativeVirtualGroups[0],geometry);
    bool dwell=frozen.segments.size()==2;
    if(dwell)dwell=frozen.segments[0].active&&frozen.segments[1].active&&frozen.segments[1].points.front().timeSeconds-frozen.segments[0].points.back().timeSeconds>=.060-1.e-8;
    check("frozen_local_curves_use_common_60ms_body_budget",dwell);
    const auto lines=overlayNativeVirtualSingleLine(generated.tracks[0],sharedPitchLines(generated.tracks[0],generated.nativeConnections),generated.nativeVirtualGroups);
    const auto* middle=lines.memberFor("note-1");bool ownBody=middle&&middle->line&&frozen.segments.size()==2;
    if(ownBody){const auto a=frozen.segments[0].points.back().timeSeconds,b=frozen.segments[1].points.front().timeSeconds;for(double t=a+.005;t<b-.001;t+=.005)ownBody&=std::abs(middle->line->midiAt(t)-60.f)<1.e-4;}
    check("final_single_target_really_visits_middle_own_pitch",ownBody);
    check("note_PB_C_P_clock_raw_reference_factors_unchanged",authored(generated)==originalNotes);
    model.undo();check("one_undo_restores_entire_prior_group_and_no_extra_undo",model.contentFingerprint()==before&&!model.canUndo());
    model.redo();check("redo_restores_all_generated_hops",model.contentFingerprint()==generatedFingerprint);
    const auto revision=model.revisionNumber();
    check("existing_controls_default_refusal_is_atomic",!model.generateNativeVirtualPitch(group.id,error)&&error.contains("explicit confirmation")&&model.contentFingerprint()==generatedFingerprint&&model.revisionNumber()==revision);
    error.clear();check("confirmed_identical_regeneration_is_noop",!model.generateNativeVirtualPitch(group.id,error,true)&&error.isEmpty()&&model.contentFingerprint()==generatedFingerprint&&model.revisionNumber()==revision);
    const auto file=output.getChildFile("generated-shared.hjpx");ProjectModel cold;
    check("save_cold_load_preserves_exact_local_payload",model.save(file,error)&&cold.load(file,error)&&payload(cold.snapshot().nativeVirtualGroups[0])==generatedPayload);
    auto manual=generated;
    if(!manual.nativeVirtualGroups[0].hopPitchCurves.empty()){auto& p=manual.nativeVirtualGroups[0].hopPitchCurves[0].pitchCurve;if(p.size()>2)p[p.size()/2].targetMidi+=.2f;}
    ProjectModel manualModel;manualModel.resetDocument(manual);const auto manualBefore=manualModel.contentFingerprint();
    check("manual_connection_controls_not_inferred_automatic_or_erased",!manualModel.generateNativeVirtualPitch(group.id,error)&&error.contains("explicit confirmation")&&manualModel.contentFingerprint()==manualBefore&&!manualModel.canUndo());
    error.clear();check("confirmed_manual_group_rebuild_is_one_transaction",manualModel.generateNativeVirtualPitch(group.id,error,true)&&payload(manualModel.snapshot().nativeVirtualGroups[0])==generatedPayload&&authored(manualModel.snapshot())==originalNotes);
    manualModel.undo();check("undo_confirmed_rebuild_restores_manual_exactly",manualModel.contentFingerprint()==manualBefore&&!manualModel.canUndo());
    {
        auto both=manual;auto& hops=both.nativeVirtualGroups[0].hopPitchCurves;
        if(hops.size()!=2||hops[1].pitchCurve.size()<3)return false;
        hops[1].pitchCurve[hops[1].pitchCurve.size()/2].targetMidi-=.35f;
        const auto localId=nativeVirtualHopPitchId(group.id,hops[0].leftNoteId,hops[0].rightNoteId);
        ProjectModel local;local.resetDocument(both);const auto fp=local.contentFingerprint();
        check("local_refuses_without_confirmation",!local.generateNativeVirtualPitch(localId,error)&&error.contains("confirmation")&&!local.canUndo());
        check("invalid_pair_no_write",!local.generateNativeVirtualPitch(nativeVirtualHopPitchId(group.id,"note-0","note-2"),error,true)
            &&error.isNotEmpty()&&local.contentFingerprint()==fp&&!local.canUndo());
        check("zero_local_amplitude_preserves_controls",!local.generateNativeVirtualPitch(localId,error,true,nullptr,0)&&local.contentFingerprint()==fp&&!local.canUndo());
        auto expected=both.nativeVirtualGroups[0];expected.hopPitchCurves[0]=generated.nativeVirtualGroups[0].hopPitchCurves[0];
        check("local_rebuild_only_replaces_requested_edge",local.generateNativeVirtualPitch(localId,error,true)
            &&payload(local.snapshot().nativeVirtualGroups[0])==payload(expected)&&authored(local.snapshot())==originalNotes);
        const auto changed=local.contentFingerprint();
        check("local_repeat_noop",!local.generateNativeVirtualPitch(localId,error,true)&&error.isEmpty()&&local.contentFingerprint()==changed);
        check("local_exact_undo_redo",local.undo()&&!local.canUndo()&&local.contentFingerprint()==fp&&local.redo()&&local.contentFingerprint()==changed);
        const auto localFile=output.getChildFile("local-rebuild.hjpx");ProjectModel loaded;
        check("local_rebuild_cold_reopen",local.save(localFile,error)&&loaded.load(localFile,error)&&payload(loaded.snapshot().nativeVirtualGroups[0])==payload(expected));
        both.nativeVirtualGroups[0].enabled=false;local.resetDocument(both);
        check("disabled_route_not_reenabled_by_local_edit",!local.generateNativeVirtualPitch(localId,error,true)&&!local.canUndo()&&!local.snapshot().nativeVirtualGroups[0].enabled);
    }
    const auto safe=manualModel.contentFingerprint();const auto safeRevision=manualModel.revisionNumber();
    check("stale_or_unknown_group_cannot_commit",!manualModel.generateNativeVirtualPitch("removed-group",error,true)&&error.isNotEmpty()&&manualModel.contentFingerprint()==safe&&manualModel.revisionNumber()==safeRevision);
    auto uv=generated;for(auto& c:uv.tracks[0].clips){for(auto& p:c.notes[0].contour)p.voiced=false;auto raw=std::make_shared<std::vector<NativeSourcePitchPoint>>(*c.nativeSourcePitch);for(auto& p:*raw)p.voiced=false;c.nativeSourcePitch=raw;}
    ProjectModel uvModel;uvModel.resetDocument(uv);const auto uvBefore=uvModel.contentFingerprint();
    check("complete_UV_no_active_rebuild_rolls_back_old_controls",!uvModel.generateNativeVirtualPitch(group.id,error,true)&&error.contains("No supported")&&uvModel.contentFingerprint()==uvBefore&&!uvModel.canUndo());
    auto pending=data;pending.tracks[0].clips[1].nativeSourcePitchPending=true;ProjectModel pendingModel;pendingModel.resetDocument(pending);const auto pendingBefore=pendingModel.contentFingerprint();
    check("pending_body_support_not_fabricated",!pendingModel.generateNativeVirtualPitch(group.id,error)&&error.isNotEmpty()&&pendingModel.contentFingerprint()==pendingBefore&&!pendingModel.canUndo());
    bool pendingEndpoints=true;
    for(int endpoint:{0,2})
    {
        auto p=data;auto& c=p.tracks[0].clips[std::size_t(endpoint)];
        if(endpoint==0)c.nativeSourcePitchPending=true;else c.materialSourceAnalysisPending=true;
        ProjectModel test;test.resetDocument(p);const auto beforePending=test.contentFingerprint();const auto rev=test.revisionNumber();
        pendingEndpoints&=!test.generateNativeVirtualPitch(group.id,error)&&error.contains("complete reference support")&&test.contentFingerprint()==beforePending&&test.revisionNumber()==rev&&!test.canUndo();error.clear();
    }
    check("pending_first_or_last_owner_cannot_lend_stale_anchor",pendingEndpoints);
    bool sourceProof=true;
    for(int missing:{0,1,2})
    {
        auto p=data;auto& c=p.tracks[0].clips[2];
        if(missing==0)c.nativeSourcePitch.reset();
        else if(missing==1)c.notes[0].sourcePitchMeasured=false;
        else{auto wrong=std::make_shared<std::vector<NativeSourcePitchPoint>>();for(auto point:*c.nativeSourcePitch)if(point.sourceSeconds>=c.sourceOffsetSeconds){point.sourceSeconds-=c.sourceOffsetSeconds;wrong->push_back(point);}c.nativeSourcePitch=wrong;}
        ProjectModel test;test.resetDocument(p);const auto beforeMissing=test.contentFingerprint();
        sourceProof&=!test.generateNativeVirtualPitch(group.id,error)&&error.contains("complete reference support")&&test.contentFingerprint()==beforeMissing&&!test.canUndo();error.clear();
    }
    check("missing_or_wrong_absolute_source_proof_never_downgrades_to_legacy",sourceProof);
    ProjectModel zeroModel;zeroModel.resetDocument(data);const auto zeroBefore=zeroModel.contentFingerprint();const auto zeroRevision=zeroModel.revisionNumber();
    check("zero_amplitude_generates_no_overlay_revision_or_undo",!zeroModel.generateNativeVirtualPitch(group.id,error,false,&diagnostic,0)
        &&error.isEmpty()&&diagnostic.contains("zero")&&zeroModel.contentFingerprint()==zeroBefore&&zeroModel.revisionNumber()==zeroRevision&&!zeroModel.canUndo());
    ProjectModel halfModel;halfModel.resetDocument(data);
    const auto halfGenerated=halfModel.generateNativeVirtualPitch(group.id,error,false,&diagnostic,.5);
    const auto halfData=halfModel.snapshot();NativeVirtualConnectionPlan halfGeometry;
    const auto halfResolved=halfGenerated&&resolveNativeVirtualGroup(halfData.tracks[0],halfData.nativeVirtualGroups[0],halfGeometry,error);
    const auto halfPitch=halfResolved?planNativeVirtualPitch(halfData.tracks[0],halfData.nativeVirtualGroups[0],halfGeometry):NativeVirtualPitchPlan{};
    bool halfExact=halfResolved&&halfPitch.segments.size()==frozen.segments.size()&&!frozen.segments.empty();
    for(std::size_t i=0;i<halfPitch.segments.size()&&halfExact;++i)
    {
        const auto& h=halfPitch.segments[i];const auto& f=frozen.segments[i];
        const NoteData* left=nullptr;const NoteData* right=nullptr;double leftOrigin=0,rightOrigin=0;
        for(const auto& c:data.tracks[0].clips)for(const auto& n:c.notes)
        {if(n.id==f.noteIds.front()){left=&n;leftOrigin=c.startSeconds+n.startSeconds;}if(n.id==f.noteIds.back()){right=&n;rightOrigin=c.startSeconds+n.startSeconds;}}
        if(!left||!right){halfExact=false;break;}
        for(int k=0;k<=200;++k)
        {
            const auto t=f.points.front().timeSeconds+(f.points.back().timeSeconds-f.points.front().timeSeconds)*k/200.;
            const auto base=t<rightOrigin?evaluatePitchCurve(ownPitchPoints(*left),t-leftOrigin):evaluatePitchCurve(ownPitchPoints(*right),t-rightOrigin);
            halfExact&=std::abs(evaluatePitchCurve(h.points,t)-(base+evaluatePitchCurve(f.points,t))*.5f)<.0005f;
        }
    }
    check("Model_half_amplitude_persists_exact_monotonic_deviation_only",halfExact&&authored(halfData)==originalNotes);
    auto noteManual=data;auto& protectedNote=noteManual.tracks[0].clips[1].notes[0];protectedNote.pitchControlPoints={{0,60},{.24,60.4f}};protectedNote.pitchSupportAuthored=true;
    ProjectModel noteModel;noteModel.resetDocument(noteManual);const auto noteBefore=noteModel.contentFingerprint();
    check("per_note_author_PB_is_never_cleared_to_force_generation",!noteModel.generateNativeVirtualPitch(group.id,error)&&error.isNotEmpty()&&noteModel.contentFingerprint()==noteBefore&&!noteModel.canUndo());
    output.getChildFile("verification.txt").replaceWithText(log);return ok;
}
}
