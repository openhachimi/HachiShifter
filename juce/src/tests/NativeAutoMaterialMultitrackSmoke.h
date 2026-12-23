#pragma once
#include "../NativeAutoMaterialProjectBuilder.h"
#include <iostream>

namespace hachi
{
// Assembly-only: real Model codec/cold validation, without fabricated NN facts,
// source roots or claims that this synthetic fixture proves tt11 acoustic quality.
inline bool runNativeAutoMaterialMultitrackSmoke(const juce::File& output)
{
    const auto root=output.getChildFile("multitrack-assembly-"+juce::Uuid().toString());if(root.createDirectory().failed())return false;
    bool ok=true;juce::String log,error;
    const auto check=[&](const char* name,bool pass){ok&=pass;log+=juce::String(pass?"PASS ":"FAIL ")+name+"\n";std::cout<<name<<"="<<pass<<std::endl;};
    const auto note=[](const juce::String& id,const juce::String& lyric,double at,float midi)
    {NoteData n;n.id=id;n.label=lyric;n.startSeconds=at;n.durationSeconds=.5;n.midiNote=n.sourceMidiCenter=midi;n.pitchControlPoints={{0,midi,PitchCurveShape::linear},{.5,midi+1,PitchCurveShape::linear}};return n;};
    ProjectData original;original.name="Original multi-lane score";original.bpm=174;original.tempoChanges={{0,174},{16,180}};
    TrackData empty;empty.id="empty";empty.name="Track1";empty.trackType=TrackType::hachi;empty.pan=-.25f;
    TrackData a;a.id="original-a";a.name="Main1";a.trackType=TrackType::hachi;a.pan=.15f;a.volume=.8f;
    ClipData ac;ac.id="original-ac";ac.startSeconds=4;ac.durationSeconds=1;ac.notes={note("original-an0","to",0,60),note("original-an1","ha",.5,62)};a.clips={ac};
    TrackData b;b.id="original-b";b.name="Wisper";b.trackType=TrackType::hachi;b.muted=true;b.solo=true;
    ClipData bc;bc.id="original-bc";bc.startSeconds=7;bc.durationSeconds=.5;bc.notes={note("original-bn0","a",0,64)};b.clips={bc};
    original.tracks={empty,a,b};
    const auto lane=[&](int index,const juce::String& prefix)
    {
        ProjectData p=original;p.tracks={original.tracks[std::size_t(index)]};auto& t=p.tracks.front();t.id=prefix+"track";
        for(auto& c:t.clips){c.id=prefix+"clip";for(std::size_t i=0;i<c.notes.size();++i)c.notes[i].id=prefix+"note"+juce::String(int(i));}
        return p;
    };
    auto first=lane(1,"a-");NativeConnection connection;connection.id="a-connection";connection.leftNoteId="a-note0";connection.rightNoteId="a-note1";
    connection.boundarySeconds=4.5;connection.pitchCurve={{4.45,60,PitchCurveShape::linear},{4.55,62,PitchCurveShape::linear}};first.nativeConnections={connection};
    auto second=lane(2,"b-");auto merged=original;
    check("empty_first_lane_not_selected_instead_of_voice_lane",NativeAutoMaterialProjectBuilder::Input{}.sourceTrackIndex==-1);
    check("first_lane_full_graph_merge",NativeAutoMaterialProjectBuilder::mergeTrackResult(merged,1,first,error));
    check("second_lane_merge_original_order",NativeAutoMaterialProjectBuilder::mergeTrackResult(merged,2,second,error));
    check("all_three_lanes_and_empty_metadata_preserved",merged.tracks.size()==3&&merged.tracks[0].id=="empty"&&merged.tracks[0].clips.empty()
        &&merged.tracks[0].pan==-.25f&&merged.tracks[1].name=="Main1"&&merged.tracks[2].name=="Wisper"&&merged.tracks[2].muted&&merged.tracks[2].solo);
    check("graph_endpoints_unchanged_not_renumbered",merged.nativeConnections.size()==1&&merged.nativeConnections[0].id=="a-connection"&&merged.nativeConnections[0].leftNoteId=="a-note0");
    ProjectModel model;model.resetDocument(merged);const auto file=root.getChildFile("all-tracks.hjpx");ProjectModel cold;
    check("real_Model_save_and_cold_load",model.save(file,error)&&cold.load(file,error));
    const auto decoded=cold.snapshot();
    check("cold_lane_note_counts_positions_and_targets",decoded.tracks.size()==3&&decoded.tracks[0].clips.empty()
        &&decoded.tracks[1].clips.size()==1&&decoded.tracks[1].clips[0].notes.size()==2&&decoded.tracks[2].clips[0].notes.size()==1
        &&decoded.tracks[1].clips[0].startSeconds==4&&decoded.tracks[2].clips[0].startSeconds==7
        &&decoded.tracks[1].clips[0].notes[0].pitchControlPoints.size()==2);
    const auto unchanged=[&](const ProjectData& p){ProjectModel m;m.resetDocument(p);return m.contentFingerprint();};
    const auto before=unchanged(merged);
    auto collision=second;collision.tracks[0].clips[0].notes[0].id="a-note0";
    check("cross_lane_ID_collision_rejects_transactionally",!NativeAutoMaterialProjectBuilder::mergeTrackResult(merged,2,collision,error)&&unchanged(merged)==before);
    auto wrong=lane(2,"wrong-");NativeConnection cross;cross.id="cross";cross.leftNoteId="wrong-note0";cross.rightNoteId="a-note0";wrong.nativeConnections={cross};
    check("cross_lane_graph_reference_rejects_transactionally",!NativeAutoMaterialProjectBuilder::mergeTrackResult(merged,2,wrong,error)&&unchanged(merged)==before);
    auto roundoff=lane(2,"roundoff-");roundoff.tracks[0].clips[0].startSeconds+=1.e-12;
    auto roundoffDestination=original;
    check("parent_local_time_roundoff_not_false_duration_edit",NativeAutoMaterialProjectBuilder::mergeTrackResult(roundoffDestination,2,roundoff,error));
    auto changed=lane(2,"changed-");changed.tracks[0].clips[0].notes[0].durationSeconds=.4;
    check("author_duration_mismatch_rejects",!NativeAutoMaterialProjectBuilder::mergeTrackResult(merged,2,changed,error)&&unchanged(merged)==before);
    auto absorbed=lane(2,"absorbed-");absorbed.tempoChanges.erase(absorbed.tempoChanges.begin());absorbed.name="lane display name";absorbed.assetManagerVisible=true;absorbed.hamoodState="{\"display\":true}";
    auto headerDestination=original;juce::StringArray headerDifferences;
    check("redundant_zero_tempo_cold_normalization_is_not_music_mismatch",NativeAutoMaterialProjectBuilder::mergeTrackResult(headerDestination,2,absorbed,error,&headerDifferences)
        &&headerDifferences.joinIntoString("\n").contains("normalizedRedundantTempo"));
    check("imported_header_including_display_fields_remains_authority",headerDestination.name==original.name&&headerDestination.assetManagerVisible==original.assetManagerVisible&&headerDestination.hamoodState==original.hamoodState
        &&headerDestination.bpm==174&&headerDestination.tempoChanges.size()==2&&headerDestination.tempoChanges[0].quarterPosition==0&&headerDestination.tempoChanges[0].bpm==174&&headerDestination.tempoChanges[1].quarterPosition==16);
    auto nonzero=lane(2,"nonzero-");nonzero.tempoChanges.insert(nonzero.tempoChanges.begin(),{1.e-8,174});auto strict=original;
    check("nonzero_tempo_is_never_absorbed",!NativeAutoMaterialProjectBuilder::mergeTrackResult(strict,2,nonzero,error)&&error.contains("tempoChanges"));
    auto differentOrigin=lane(2,"origin-");differentOrigin.tempoChanges.front().bpm=180;
    check("different_zero_tempo_is_never_absorbed",!NativeAutoMaterialProjectBuilder::mergeTrackResult(strict,2,differentOrigin,error)&&error.contains("tempoChanges"));
    check("resume_is_explicit_and_producer_semantics_are_stamped",!NativeAutoMaterialProjectBuilder::Input{}.reuseCompletedTracks&&juce::String(NativeAutoMaterialProjectBuilder::producerSemanticsVersion).isNotEmpty());
    auto tempo=lane(2,"tempo-");tempo.bpm=120;
    check("tempo_header_mismatch_rejects",!NativeAutoMaterialProjectBuilder::mergeTrackResult(merged,2,tempo,error)&&error.contains("bpm")&&unchanged(merged)==before);
    auto owner=lane(2,"owner-");ClipData part;part.id="owner-part";owner.tracks[0].clips[0].parts={part};owner.tracks[0].clips[0].notes[0].clipPartId="a-clip";
    check("cross_parent_source_owner_rejects",!NativeAutoMaterialProjectBuilder::mergeTrackResult(merged,2,owner,error)&&unchanged(merged)==before);
    log+="last_expected_rejection="+error+"\n";
    const juce::File realScore(juce::SystemStats::getEnvironmentVariable("HACHI_MULTITRACK_REAL_SCORE",{}));
    const juce::File realLane(juce::SystemStats::getEnvironmentVariable("HACHI_MULTITRACK_REAL_LANE_PROJECT",{}));
    if(realScore.existsAsFile()&&realLane.existsAsFile())
    {
        const auto scoreSHA=juce::SHA256(realScore).toHexString(),laneSHA=juce::SHA256(realLane).toHexString();ProjectModel importer,produced;
        juce::StringArray warnings;const bool read=importer.addUstFile(realScore,error,warnings,ProjectModel::UstImportMode::replaceProject,nullptr,0,TrackType::hachi)&&produced.load(realLane,error);
        check("actual_tt11_and_read_only_Main1_evidence_loaded_without_DP_or_NN",read);
        if(read)
        {
            const auto authority=importer.snapshot();const auto evidence=produced.snapshot();auto actual=authority;int index=-1;
            if(evidence.tracks.size()==1)for(std::size_t i=0;i<authority.tracks.size();++i)if(authority.tracks[i].name==evidence.tracks.front().name){if(index>=0){index=-2;break;}index=int(i);}
            check("actual_tt11_has_12_original_lanes_with_empty_Track1",authority.tracks.size()==12&&authority.tracks.front().name=="Track1"&&authority.tracks.front().clips.empty()&&index==1);
            juce::StringArray differences;const bool joined=index>=0&&NativeAutoMaterialProjectBuilder::mergeTrackResult(actual,index,evidence,error,&differences);
            log+="actual_header_diff="+differences.joinIntoString(" | ")+"\nactual_merge_error="+error+"\n";
            check("actual_cold_Main1_merges_without_header_false_rejection",joined);
            const auto basic=[](const ProjectData& x,const ProjectData& y)
            {return x.name==y.name&&x.bpm==y.bpm&&x.beatOriginSeconds==y.beatOriginSeconds&&x.numerator==y.numerator&&x.denominator==y.denominator
                &&x.gridDivision==y.gridDivision&&x.noteEditDivision==y.noteEditDivision&&x.baseScale==y.baseScale&&x.assetManagerVisible==y.assetManagerVisible&&x.hamoodState==y.hamoodState;};
            bool exactTempo=actual.tempoChanges.size()==authority.tempoChanges.size();for(std::size_t i=0;exactTempo&&i<authority.tempoChanges.size();++i)
                exactTempo=actual.tempoChanges[i].quarterPosition==authority.tempoChanges[i].quarterPosition&&actual.tempoChanges[i].bpm==authority.tempoChanges[i].bpm;
            check("actual_all_tracks_keeps_imported_header_as_only_authority",joined&&basic(actual,authority)&&exactTempo&&actual.tracks.size()==12&&actual.tracks.front().id==authority.tracks.front().id);
            ProjectModel saved,loaded;saved.resetDocument(actual);const auto file=root.getChildFile("tt11-12lane-header-regression.hjpx");
            const bool coldOK=joined&&saved.save(file,error)&&loaded.load(file,error);check("actual_12_lane_header_fixture_cold_read",coldOK);
            if(coldOK)
            {
                const auto after=loaded.snapshot();bool clock=basic(after,authority)&&after.tracks.size()==12;
                for(int q=0;clock&&q<=1000;++q)clock=after.tempoAtQuarterPosition(q)==authority.tempoAtQuarterPosition(q)&&std::abs(after.secondsForQuarterPosition(q)-authority.secondsForQuarterPosition(q))<1.e-9;
                check("actual_cold_tempo_meter_grid_and_1001_clock_probes_match_original_USTX",clock);
            }
        }
        check("actual_USTX_and_existing_Main1_evidence_bytes_unchanged",juce::SHA256(realScore).toHexString()==scoreSHA&&juce::SHA256(realLane).toHexString()==laneSHA);
        log+="actual_scope=header/identity/graph merge of one previously validated lane into original 12-lane structure; NOT a completed new 12-track material production\n";
    }
    else log+="actual_tt11_header_regression=NOT_REQUESTED (set HACHI_MULTITRACK_REAL_SCORE and HACHI_MULTITRACK_REAL_LANE_PROJECT)\n";
    return root.getChildFile("verification.txt").replaceWithText(log)&&ok;
}
}
