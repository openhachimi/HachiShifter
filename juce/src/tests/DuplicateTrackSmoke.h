#pragma once
#include "../ProjectModel.h"
#include <iostream>

namespace hachi {
inline bool runDuplicateTrackSmoke(const juce::File& folder)
{
    if(folder.exists()||folder.createDirectory().failed())return false;
    bool ok=true;const auto check=[&](const char* key,bool pass){ok&=pass;std::cout<<key<<'='<<pass<<std::endl;};
    TrackData t;t.id="source";t.name="Lead";t.trackType=TrackType::hachi;t.pitchAlgorithm=PitchAlgorithm::mld5;
    ClipData c;c.id="clip";c.durationSeconds=c.sourceDurationSeconds=1;c.materialSourceUsageGroupId="usage";
    NoteData n;n.id="a";n.label="a";n.durationSeconds=.5;n.spliceFadeOut=.04;n.materialAudioId="audio";n.materialRegionId="region";
    c.notes={n};n.id="b";n.startSeconds=.5;n.originallySoftPreviousNoteId="a";c.notes.push_back(n);t.clips={c};
    ProjectData d;d.tracks={t};NativeConnection edge;edge.id="link";edge.leftNoteId="a";edge.rightNoteId="b";edge.boundarySeconds=.5;
    d.nativeConnections={edge};NativeVirtualGroup group;group.id="group";group.trackId=t.id;group.orderedNoteIds={"a","b"};
    group.handoverWindows.push_back({"a","b",-.01,.02});d.nativeVirtualGroups={group};
    ProjectModel m;m.resetDocument(d);const auto before=m.contentFingerprint();juce::String error;
    std::map<juce::String,juce::String> ids;const auto id=m.duplicateTrack(t.id,&ids,&error);
    auto data=m.snapshot();if(data.tracks.size()!=2||id.isEmpty()){std::cerr<<error<<std::endl;return false;}
    const auto& copy=data.tracks[1].clips.front();
    check("new_ids_same_material",copy.id==ids["clip"]&&copy.id!="clip"&&copy.notes[0].id!="a"&&copy.notes[0].materialAudioId=="audio"&&copy.notes[0].materialRegionId=="region"&&copy.materialSourceUsageGroupId!="usage");
    check("splice_and_neighbour",copy.notes[0].spliceFadeOut==.04&&copy.notes[1].originallySoftPreviousNoteId==ids["a"]);
    check("graph_isolated",data.nativeConnections.size()==2&&data.nativeConnections.back().leftNoteId==ids["a"]&&data.nativeConnections.back().rightNoteId==ids["b"]&&data.nativeConnections.back().id!="link");
    check("virtual_handover_remapped",data.nativeVirtualGroups.size()==2&&data.nativeVirtualGroups.back().trackId==id&&data.nativeVirtualGroups.back().handoverWindows[0].rightNoteId==ids["b"]);
    const auto after=m.contentFingerprint();check("one_undo_redo",m.undo()&&m.contentFingerprint()==before&&m.redo()&&m.contentFingerprint()==after);
    m.setNoteLabel(ids["a"],"edited");check("source_not_edited",m.snapshot().tracks[0].clips[0].notes[0].label=="a"&&m.snapshot().tracks[1].clips[0].notes[0].label=="edited");
    auto repeated=c;repeated.id="clip2";repeated.notes.resize(1);repeated.notes[0].id="other";
    ClipData part;part.id="part-0";part.durationSeconds=part.sourceDurationSeconds=1;
    c.parts={part};repeated.parts={part};for(auto& note:c.notes)note.clipPartId=part.id;repeated.notes[0].clipPartId=part.id;
    t.clips={c,repeated};d.tracks={t};d.nativeConnections.clear();d.nativeVirtualGroups.clear();m.resetDocument(d);
    const auto multi=m.duplicateTrack(t.id);if(multi.isEmpty())return false;
    const auto placed=m.snapshot().tracks[1].clips;
    check("part_ids_scoped_by_parent",placed[0].parts[0].id!=placed[1].parts[0].id&&placed[0].notes.front().clipPartId==placed[0].parts[0].id&&placed[1].notes.front().clipPartId==placed[1].parts[0].id);
    check("usage_group_coherent",placed[0].materialSourceUsageGroupId==placed[1].materialSourceUsageGroupId);
    {
        auto composite=c;composite.parts[0].notes=c.notes;composite.nativePitchGroupId="pitch";
        auto lane=t;lane.clips={composite};auto dst=lane;dst.id="target";dst.clips.clear();
        ProjectData original;original.tracks={lane,dst};original.nativeConnections={edge};original.nativeVirtualGroups={group};
        ProjectModel model;model.resetDocument(original);const auto mark=model.savePoint();std::map<juce::String,juce::String> mapped;
        const auto newClip=model.duplicateClip(c.id,3.,dst.id,&mapped);const auto graph=model.snapshot();
        if(newClip.isEmpty()||graph.tracks[1].clips.size()!=1)return false;
        const auto& pasted=graph.tracks[1].clips.front();
        check("single_copy_rebinds_part_and_source",pasted.parts[0].id!=part.id&&pasted.notes[0].clipPartId==pasted.parts[0].id&&pasted.parts[0].notes[0].id==mapped["a"]
            &&pasted.notes[0].materialRegionId=="region"&&pasted.materialSourceUsageGroupId!="usage"&&pasted.nativePitchGroupId!="pitch");
        check("single_copy_private_connection_and_window",graph.nativeConnections.size()==2&&graph.nativeConnections.back().boundarySeconds==3.5
            &&graph.nativeConnections.back().leftNoteId==mapped["a"]&&graph.nativeVirtualGroups.size()==2&&graph.nativeVirtualGroups.back().trackId==dst.id
            &&graph.nativeVirtualGroups.back().handoverWindows[0].rightNoteId==mapped["b"]);
        check("single_copy_atomic_undo_redo",model.undo()&&model.savePoint()==mark&&!model.canUndo()&&model.redo()&&model.snapshot().tracks[1].clips[0].id==newClip);
        original.tracks[0].clips[0].notes[0].clipPartId="unknown";model.resetDocument(original);
        check("missing_part_rejects_without_history",model.duplicateClip(c.id,4.,dst.id,&mapped).isEmpty()&&mapped.empty()&&!model.canUndo());
    }
    ProjectModel cold;const auto file=folder.getChildFile("copied.hjpx");
    check("cold_reopen",m.save(file,error)&&cold.load(file,error)&&cold.snapshot().tracks.size()==2&&cold.snapshot().tracks[1].clips[1].notes[0].clipPartId==placed[1].parts[0].id);
    TrackData ref;ref.id="score";ref.scoreReferenceOnly=true;ref.compose=false;ref.trackType=TrackType::hachi;
    ClipData rc;rc.id="score-clip";n.id="reference-linked:source:a";rc.notes={n};ref.clips={rc};t.referenceTrackId=ref.id;
    d.tracks={t,ref};m.resetDocument(d);const auto paired=m.duplicateTrack(t.id,&ids);data=m.snapshot();
    check("paired_score_independent",data.tracks.size()==4&&data.tracks[1].referenceTrackId==data.tracks[2].id&&data.tracks[2].id!=ref.id&&data.tracks[2].scoreReferenceOnly
        &&ProjectModel::scoreReferenceTargetId(data.tracks[1],data.tracks[2].clips[0].notes[0])==ids["a"]&&paired==data.tracks[1].id);
    const auto rev=m.revisionNumber();check("no_orphan_reference_copy",m.duplicateTrack(ref.id).isEmpty()&&m.revisionNumber()==rev);
    {
        TrackData other;other.id="other";other.trackType=TrackType::hachi;ProjectData order;order.tracks={t,ref,other};
        ProjectModel sort;sort.resetDocument(order);const auto beforeSort=sort.savePoint();
        const auto names=[&]{juce::StringArray out;for(const auto& lane:sort.snapshot().tracks)out.add(lane.id);return out.joinIntoString(",");};
        check("reject_orphan_or_unknown_reorder",!sort.moveTrackBefore(ref.id,{})&&!sort.moveTrackBefore(t.id,ref.id)&&!sort.moveTrackBefore(t.id,"missing")&&!sort.canUndo());
        check("pair_moves_to_end",sort.moveTrackBefore(t.id,{})&&names()=="other,source,score");
        const auto sorted=folder.getChildFile("sorted.hjpx");ProjectModel loaded;
        check("order_and_binding_cold_reopen",sort.save(sorted,error)&&loaded.load(sorted,error)&&loaded.snapshot().tracks[1].referenceTrackId==ref.id&&loaded.snapshot().tracks.back().scoreReferenceOnly);
        check("pair_undo_redo",sort.undo()&&sort.savePoint()==beforeSort&&!sort.canUndo()&&names()=="source,score,other"&&sort.redo()&&names()=="other,source,score");
        check("insertion_cannot_split_pair",!sort.moveTrackBefore(other.id,ref.id)&&names()=="other,source,score");
        other.referenceTrackId=ref.id;order.tracks={t,ref,other};sort.resetDocument(order);
        check("shared_reference_stays_independent",sort.moveTrackBefore(t.id,{})&&names()=="score,other,source");
        order.tracks.push_back(t);sort.resetDocument(order);check("ambiguous_track_no_order_change",!sort.moveTrackBefore(t.id,{})&&!sort.canUndo());
    }
    {
        ProjectData graph;auto original=t;original.clips.resize(1);original.clips.front().parts.clear();
        for(auto& note:original.clips.front().notes)note.clipPartId.clear();
        TrackData other;other.id="other";other.trackType=TrackType::hachi;other.referenceTrackId=ref.id;
        auto otherClip=original.clips.front();otherClip.id="other-clip";otherClip.notes[0].id="x";otherClip.notes[1].id="y";
        otherClip.notes[1].originallySoftPreviousNoteId="x";other.clips={otherClip};
        graph.tracks={original,ref,other};auto unrelated=edge;unrelated.id="safe";unrelated.leftNoteId="x";unrelated.rightNoteId="y";
        graph.nativeConnections={edge,unrelated};graph.nativeVirtualGroups={group};
        NativeLogicalTransition link;link.evidence.frontNoteId="a";link.evidence.backNoteId="b";graph.logicalTransitions={link};
        NativeConsonantMergeRecord archive;archive.id="archive";archive.trackId=t.id;archive.mergedNoteId="a";graph.consonantMerges={archive};
        graph.trackEditorViews[t.id]={400,1,0,0};graph.lastActiveTrackId=t.id;
        ProjectModel deleted;deleted.resetDocument(graph);const auto revision=deleted.revisionNumber();const auto token=deleted.savePoint();
        check("reject_live_score_removal",!deleted.removeTrack(ref.id)&&!deleted.removeTrack("missing")&&!deleted.removeTrack(t.id,revision+1)&&!deleted.canUndo());
        check("remove_tuning_track",deleted.removeTrack(t.id,revision));const auto clean=deleted.snapshot();
        check("delete_preserves_shared_score",clean.tracks.size()==2&&clean.tracks.front().id==ref.id&&clean.tracks.back().referenceTrackId==ref.id);
        check("delete_prunes_only_owned_graph",clean.nativeVirtualGroups.empty()&&clean.nativeConnections.size()==1&&clean.nativeConnections[0].id=="safe"
            &&clean.logicalTransitions.empty()&&clean.consonantMerges.empty()&&!clean.trackEditorViews.contains(t.id)&&clean.lastActiveTrackId.isEmpty());
        check("delete_undo_recovers_graph_and_view",deleted.undo()&&!deleted.canUndo()&&deleted.savePoint()==token&&deleted.snapshot().nativeVirtualGroups.size()==1
            &&deleted.snapshot().consonantMerges.size()==1&&deleted.snapshot().trackEditorViews.contains(t.id)&&deleted.snapshot().logicalTransitions.size()==1);
        deleted.removeClips({"clip","score-clip"});check("mixed_readonly_clip_delete_is_atomic",deleted.canRedo()&&!deleted.canUndo());
        deleted.removeNote("a");const auto single=deleted.snapshot();
        check("delete_note_prunes_incident_only",single.nativeVirtualGroups.empty()&&single.nativeConnections.size()==1&&single.logicalTransitions.empty()
            &&single.consonantMerges.empty()&&single.tracks[0].clips[0].notes.size()==1&&single.tracks[0].clips[0].notes.front().originallySoftPreviousNoteId.isEmpty()&&deleted.undo());
        deleted.removeClip("clip");const auto empty=deleted.snapshot();check("clip_delete_detaches_all_owned_links",empty.nativeConnections.size()==1&&empty.nativeVirtualGroups.empty()
            &&empty.logicalTransitions.empty()&&empty.consonantMerges.empty()&&empty.tracks[0].clips.empty()&&deleted.undo());
        graph.tracks[2].referenceTrackId=t.id;deleted.resetDocument(graph);
        check("ordinary_reference_detaches_without_cascade",deleted.removeTrack(t.id)&&deleted.snapshot().tracks.size()==2&&deleted.snapshot().tracks.back().referenceTrackId.isEmpty());
        graph.tracks.push_back(original);deleted.resetDocument(graph);check("duplicate_track_id_refuses_delete",!deleted.removeTrack(t.id)&&!deleted.canUndo());
    }
    {
        auto lane=t;lane.clips.clear();lane.referenceTrackId.clear();auto left=c,right=c;
        left.id="left";right.id="right";left.durationSeconds=right.durationSeconds=.5;right.startSeconds=.5;
        left.notes={c.notes.front()};right.notes={c.notes.back()};right.notes[0].startSeconds=0;
        left.notes[0].originallySoftNextNoteId="b";lane.clips={left,right};auto dest=lane;dest.id="dest";dest.clips.clear();
        ProjectData routed;routed.tracks={lane,dest,ref};routed.nativeVirtualGroups={group};routed.nativeConnections={edge};
        NativeConsonantMergeRecord merge;merge.trackId=lane.id;merge.mergedNoteId="b";merge.mergedClipId="right";merge.id="merge";routed.consonantMerges={merge};
        ProjectModel moved;moved.resetDocument(routed);const auto original=moved.savePoint();
        moved.moveClips({"left"},.25,1);moved.moveClips({"left","right"},.25,2);moved.moveClips({"left","right","missing"},.25,1);
        check("partial_route_readonly_or_missing_no_move",moved.savePoint()==original&&!moved.canUndo());
        check("paste_never_falls_back_or_writes_score",moved.duplicateClip("left",2,"missing").isEmpty()&&moved.duplicateClip("left",2,ref.id).isEmpty()
            &&moved.duplicateClip(rc.id,2,lane.id).isEmpty()&&!moved.canUndo());
        moved.moveClips({"left","right"},.25,1);const auto shifted=moved.snapshot();
        check("complete_route_tracks_and_clock",shifted.tracks[0].clips.empty()&&shifted.tracks[1].clips.size()==2&&shifted.nativeVirtualGroups.front().trackId==dest.id
            &&shifted.consonantMerges.front().trackId==dest.id&&shifted.nativeConnections.front().boundarySeconds==.75);
        check("route_move_undo_redo",moved.undo()&&moved.savePoint()==original&&moved.redo()&&moved.snapshot().nativeVirtualGroups.front().trackId==dest.id&&moved.undo());
        const auto pasted=moved.duplicateClip("left",1.,dest.id);const auto placedCopy=moved.snapshot();
        check("single_copy_no_external_soft_link",pasted.isNotEmpty()&&placedCopy.tracks[1].clips[0].notes.front().originallySoftNextNoteId.isEmpty());
        routed.consonantMerges.clear();moved.resetDocument(routed);const auto saved=moved.savePoint();
        std::map<juce::String,juce::String> block;
        const auto created=moved.duplicateClips({"left","right"},4.,dest.id,block);const auto batch=moved.snapshot();
        check("block_keeps_internal_edges",created.size()==2&&batch.nativeConnections.size()==2&&batch.nativeConnections[1].boundarySeconds==4.5
            &&batch.nativeConnections[1].rightNoteId==block["b"]&&batch.nativeVirtualGroups.size()==2&&batch.nativeVirtualGroups[1].trackId==dest.id
            &&batch.tracks[1].clips.back().notes[0].originallySoftPreviousNoteId==block["a"]);
        check("block_undo_redo",moved.undo()&&moved.savePoint()==saved&&moved.redo()&&moved.snapshot().tracks[1].clips.size()==2);
        const auto last=moved.savePoint();
        check("block_refuses_partial_target",created.size()==2&&moved.duplicateClips({"left",created.back()},8.,dest.id,block).empty()&&block.empty()&&last==moved.savePoint());
    }
    group.orderedNoteIds.push_back("missing");d.nativeVirtualGroups={group};m.resetDocument(d);
    check("invalid_group_no_partial_copy",m.duplicateTrack(t.id).isEmpty()&&!m.canUndo()&&m.snapshot().tracks.size()==2);
    return ok;
}
}
