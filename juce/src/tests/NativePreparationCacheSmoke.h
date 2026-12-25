#pragma once
#include "../AudioEngine.h"
#include "../ClipParts.h"
#include <iostream>
#include <cmath>

namespace hachi
{
inline bool runNativePreparationCacheSmoke(const juce::File& output)
{
    const auto root=output.getChildFile("native-preparation-"+juce::Uuid().toString());if(root.createDirectory().failed())return false;
    bool ok=true;int total=0;juce::String log;
    const auto check=[&](const char* name,bool pass){++total;ok&=pass;log+=juce::String(name)+"="+(pass?"PASS":"FAIL")+"\n";};
    const auto field=[](const juce::var& result,int index,const char* key)
    {const auto* rows=result["rows"].getArray();return rows&&juce::isPositiveAndBelow(index,rows->size())?(*rows)[index][key].toString():juce::String{};};
    const auto audio=root.getChildFile("four-seconds.wav");
    {
        juce::AudioBuffer<float> pcm(1,192000);for(int i=0;i<pcm.getNumSamples();++i)pcm.setSample(0,i,float(.1*std::sin(i*juce::MathConstants<double>::twoPi*260./48000.)));
        auto out=audio.createOutputStream();juce::WavAudioFormat wav;std::unique_ptr<juce::AudioFormatWriter> writer(out?wav.createWriterFor(out.release(),48000,1,24,{},0):nullptr);
        check("owned_source_audio",writer&&writer->writeFromAudioSampleBuffer(pcm,0,pcm.getNumSamples()));
    }
    TrackData track;track.id="native";track.trackType=TrackType::hachi;track.compose=true;track.pitchAlgorithm=PitchAlgorithm::nsfHifigan;
    ClipData parent;parent.id="linked-parent";parent.startSeconds=.3;parent.durationSeconds=3.2;parent.nativeAudioLinked=true;parent.gain=.8f;parent.gainEnvelope={{0,-2},{3.2,-1}};
    auto full=std::make_shared<std::vector<NativeSourcePitchPoint>>();
    for(int i=0;i<=800;++i)full->push_back({i*.005,60.f,60.f,i%19!=0});
    for(int i=0;i<3;++i)
    {
        ClipData part;part.id="part-"+juce::String(i);part.sourceFile=audio;part.startSeconds=i;part.sourceOffsetSeconds=i;part.durationSeconds=part.sourceDurationSeconds=1.2;
        part.nativeSourcePitch=full;part.nativeSourcePitchComplete=true;part.sourceTimeMap={{0,0},{.4,.3},{1.2,1.2}};part.gain=.7f+.1f*i;
        parent.parts.push_back(part);
        NoteData note;note.id="note-"+juce::String(i);note.clipPartId=part.id;note.label="a";note.startSeconds=i;note.durationSeconds=1.2;
        note.midiNote=note.sourceMidiCenter=60.f+2*i;note.sourcePitchMeasured=true;note.utauAutoPitchTransition=false;
        note.pitchControlPoints={{0,note.midiNote,PitchCurveShape::linear},{.5,note.midiNote+.2f,PitchCurveShape::smooth},{1.2,note.midiNote,PitchCurveShape::linear}};
        for(int f=0;f<=240;++f)note.contour.push_back({f*.005,float(f%7),float(f%5),f%29!=0});
        parent.notes.push_back(note);
    }
    auto independent=parent.parts.front();independent.id="unrelated";independent.startSeconds=5;independent.notes={parent.notes.front()};independent.notes.front().id="unrelated-note";independent.notes.front().clipPartId.clear();independent.notes.front().startSeconds=0;
    track.clips={parent,independent};
    NativeVirtualGroup group;group.id="group";group.trackId=track.id;group.enabled=true;group.sharedPitch=true;group.orderedNoteIds={"note-0","note-1","note-2"};
    const std::vector<NativeVirtualGroup> groups{group};
    const auto compound=AudioEngine::diagnosticNativePreparation(track,groups);
    check("compound_canonical_context_keys_hashes_and_frames_exact",bool(compound["all_equal"]));
    check("compound_parent_expanded_once",int(compound["expanded_parents"])==1);
    ProjectData expanded;expanded.tracks={track};expandProjectClipParts(expanded);auto flat=expanded.tracks.front();
    const auto first=AudioEngine::diagnosticNativePreparation(flat,groups);
    check("expanded_canonical_context_keys_hashes_and_frames_exact",bool(first["all_equal"]));
    check("already_flat_track_never_reexpanded",int(first["expanded_parents"])==0);
    check("one_serialization_per_native_group",int(first["pitch_serializations"])==2&&int(first["pitch_reuses"])>=4);
    check("virtual_peer_suffix_reused_across_members",int(first["group_serializations"])==1&&int(first["group_reuses"])>=2);
    check("actual_request_cache_survives_per_part_vector_move",int(first["assembly_request_builds"])==4&&int(first["assembly_request_reuses"])==4);
    auto mld5=flat;mld5.pitchAlgorithm=PitchAlgorithm::mld5;const auto mld5Audit=AudioEngine::diagnosticNativePreparation(mld5,groups);
    check("MLD5_owner_mix_canonical_dependencies_and_controls_exact",bool(mld5Audit["all_equal"]));
    auto world=flat;world.pitchAlgorithm=PitchAlgorithm::world;const auto worldAudit=AudioEngine::diagnosticNativePreparation(world,groups);
    check("WORLD_canonical_dependencies_and_controls_exact",bool(worldAudit["all_equal"]));
    const auto repeated=AudioEngine::diagnosticNativePreparation(flat,groups);
    check("new_operation_same_snapshot_exact",bool(repeated["all_equal"])&&field(first,0,"key_sha")==field(repeated,0,"key_sha")&&field(first,0,"waveform_hash")==field(repeated,0,"waveform_hash"));
    auto peer=flat;peer.clips[2].notes[0].pitchControlPoints[1].targetMidi+=.75f;
    const auto peerChanged=AudioEngine::diagnosticNativePreparation(peer,groups);
    check("peer_pitch_new_snapshot_not_stale_without_revision",bool(peerChanged["all_equal"])&&field(first,0,"key_sha")!=field(peerChanged,0,"key_sha")&&field(first,0,"waveform_hash")!=field(peerChanged,0,"waveform_hash"));
    check("unrelated_owner_not_invalidated_by_peer",field(first,3,"key_sha")==field(peerChanged,3,"key_sha")&&field(first,3,"waveform_hash")==field(peerChanged,3,"waveform_hash"));
    auto source=flat;for(auto& p:source.clips[2].notes[0].contour){p.relativeCents+=31.f;p.withoutVibratoCents+=31.f;}
    const auto sourceChanged=AudioEngine::diagnosticNativePreparation(source,groups);
    check("late_analysis_source_F0_new_snapshot_not_stale",bool(sourceChanged["all_equal"])&&field(first,0,"key_sha")!=field(sourceChanged,0,"key_sha")&&field(first,0,"waveform_hash")!=field(sourceChanged,0,"waveform_hash")&&field(first,2,"source_frames_sha")!=field(sourceChanged,2,"source_frames_sha"));
    check("full_source_reference_and_UV_not_deleted_or_downsampled",flat.clips[0].nativeSourcePitch==full&&full->size()==801&&!(*full)[0].voiced&&(*full)[1].voiced&&flat.clips[0].notes[0].contour.size()==241);
    auto flag=flat;flag.nsfHnsepEnabled=!flag.nsfHnsepEnabled;const auto flagChanged=AudioEngine::diagnosticNativePreparation(flag,groups);
    check("new_HNSEP_flag_dependency_preserved",bool(flagChanged["all_equal"])&&field(first,0,"key_sha")!=field(flagChanged,0,"key_sha")&&field(first,0,"waveform_hash")!=field(flagChanged,0,"waveform_hash"));
    check("preparation_does_not_change_source_or_target_frames",field(first,0,"source_frames_sha")==field(flagChanged,0,"source_frames_sha")&&field(first,0,"target_frames_sha")==field(flagChanged,0,"target_frames_sha"));
    const char sentinel=0;check("owned_source_metadata_update",audio.appendData(&sentinel,1));const auto metadata=AudioEngine::diagnosticNativePreparation(flat,groups);
    check("next_operation_rechecks_peer_source_metadata",bool(metadata["all_equal"])&&field(first,0,"waveform_hash")!=field(metadata,0,"waveform_hash"));
    root.getChildFile("canonical-equivalence.json").replaceWithText(juce::JSON::toString(first,true,17));
    const bool written=root.getChildFile("verification.txt").replaceWithText(log);std::cout<<"native_preparation_cache_passed="<<ok<<"|checks="<<total<<"|fixture="<<root.getFullPathName()<<std::endl;if(!ok)std::cerr<<log<<std::endl;return ok&&written;
}
}
