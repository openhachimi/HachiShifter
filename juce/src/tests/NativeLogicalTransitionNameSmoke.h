#pragma once
#include "../NativeLogicalTransitionSource.h"
#include "../ProjectMaterialRegistrationFacts.h"
#include "../OttoMaterialIO.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_cryptography/juce_cryptography.h>
#include <iostream>

namespace hachi
{
inline bool runNativeLogicalTransitionNameSmoke(const juce::File& output)
{
    using R=ProjectMaterialRegistration;using F=ProjectMaterialRegistrationFacts;using Otto=OttoMaterialIO;
    const auto root=output.getChildFile("logical-transition-name-"+juce::Uuid().toString());if(root.createDirectory().failed())return false;
    bool ok=true;juce::String log,error;const auto check=[&](const char* name,bool pass){ok&=pass;log+=juce::String(pass?"PASS ":"FAIL ")+name+" | "+error+"\n";error.clear();};
    const auto finish=[&]{std::cout<<"native_logical_transition_name="<<ok<<"|output="<<root.getFullPathName()<<std::endl;if(!ok)std::cerr<<log<<error<<std::endl;return root.getChildFile("verification.txt").replaceWithText(log)&&ok;};
    const auto source=root.getChildFile("source.wav");
    {juce::AudioBuffer<float> pcm(1,48000);pcm.clear();auto stream=source.createOutputStream();juce::WavAudioFormat format;std::unique_ptr<juce::AudioFormatWriter> writer(stream?format.createWriterFor(stream.release(),48000,1,16,{},0):nullptr);if(!writer||!writer->writeFromAudioSampleBuffer(pcm,0,pcm.getNumSamples()))return false;}
    const auto before=juce::SHA256(source).toHexString();
    ProjectData data;TrackData track;track.id="native";track.trackType=TrackType::hachi;track.pitchAlgorithm=PitchAlgorithm::nsfHifigan;track.compose=true;
    for(int i=0;i<2;++i)
    {
        ClipData clip;clip.id=i?"back-owner":"front-owner";clip.sourceFile=source;clip.startSeconds=i?.3:.2;clip.durationSeconds=clip.sourceDurationSeconds=.1;clip.sourceOffsetSeconds=i?.3:.2;clip.sourceTimeMap={{0,0},{.1,.1}};
        NoteData note;note.id=i?"back":"front";note.durationSeconds=.1;note.label=i?"re":"da";note.nativeUnpitched=true;clip.notes={note};track.clips.push_back(clip);
    }
    data.tracks={track};NativeLogicalTransition annotation;auto& e=annotation.evidence;e.logicalId="logical-source-cut";e.frontNoteId="front";e.backNoteId="back";
    e.sourceObjectIdentity=e.frontSourceObjectIdentity=e.backSourceObjectIdentity="same-source";e.precedingElementIdentity=e.frontElementIdentity="front-element";e.followingElementIdentity=e.backElementIdentity="back-element";
    e.joinsPitches=e.joinsAmplitudes=e.joinsPhases=e.transitionIdentified=true;annotation.sourceFromSeconds=.2;annotation.sourceToSeconds=.4;annotation.middleSourceSeconds=.3;annotation.confidence=.9f;data.logicalTransitions={annotation};
    const auto legacy=nativeLogicalTransitionTree(annotation);NativeLogicalTransition decoded;
    check("v1_legacy_no_alias_is_still_readable",legacy.getNumProperties()==5&&nativeLogicalTransitionFromTree(legacy,decoded,error)&&decoded.pronunciation.isEmpty());
    SampleRegionSetting unknown;juce::File resolved;
    check("unknown_source_cut_uses_honest_transition_not_guessed_da_re",nativeLogicalTransitionSourceRow(data,annotation,unknown,resolved,error)&&unknown.name=="transition"&&unknown.name!="a_r"&&resolved==source);
    annotation.pronunciation="a_r";data.logicalTransitions={annotation};const auto named=nativeLogicalTransitionTree(annotation);
    check("explicit_author_alias_additive_codec_roundtrip",named.getNumProperties()==6&&nativeLogicalTransitionFromTree(named,decoded,error)&&decoded.pronunciation=="a_r");
    auto malformed=named.createCopy();malformed.setProperty("pronunciation",false,nullptr);
    check("non_string_alias_rejected_not_coerced",!nativeLogicalTransitionFromTree(malformed,decoded,error));
    SampleRegionSetting explicitRow;
    check("explicit_source_row_keeps_named_transition",nativeLogicalTransitionSourceRow(data,annotation,explicitRow,resolved,error)&&explicitRow.name=="a_r"&&explicitRow.pronunciationKind==PronunciationKind::transition&&explicitRow.nativeTransition&&explicitRow.nativeTransition->boundarySourceSeconds==.3);
    auto unknownData=data;unknownData.logicalTransitions[0].pronunciation.clear();
    SampleRegionSetting front,back;front.regionStartSeconds=.2;front.regionEndSeconds=.3;back.regionStartSeconds=.3;back.regionEndSeconds=.4;
    std::map<juce::String,std::vector<SampleRegionSetting>> existing{{source.getFullPathName(),{front,back,explicitRow}}};juce::StringArray warnings;
    check("existing_exact_named_source_row_not_overwritten_by_placeholder",coalesceNativeLogicalTransitionSourceRows(unknownData,existing,warnings)==1&&existing.begin()->second.size()==1&&existing.begin()->second[0].name=="a_r");
    auto placeholder=explicitRow;placeholder.name="-";std::map<juce::String,std::vector<SampleRegionSetting>> oldFull{{source.getFullPathName(),{placeholder}}};warnings.clear();
    check("explicit_alias_repairs_unique_full_legacy_placeholder",coalesceNativeLogicalTransitionSourceRows(data,oldFull,warnings)==1&&oldFull.begin()->second.size()==1&&oldFull.begin()->second[0].name=="a_r");
    const auto facts=F::derive(data,F::Policy::ConfirmedCarriedPlacements);
    check("explicit_registration_facts_keep_real_alias",facts.ready&&facts.variants.size()==1&&facts.variants[0].rows.size()==1&&facts.variants[0].rows[0].annotation.name=="a_r"
        &&facts.variants[0].rows[0].publicationAlias&&*facts.variants[0].rows[0].publicationAlias=="a_r");
    if(!facts.ready)return finish();
    auto plan=R::prepare(data,1,root,"registered-a-r",facts.variants,ProjectModel::registrationMusicSourceFingerprint);
    check("one_registration_authority_accepts_named_logical_source",plan.ready);
    check("registration_publication_intent_reaches_actual_document",plan.ready&&plan.document.audio.size()==1&&plan.document.audio[0].rows.size()==1&&plan.document.audio[0].rows[0].name=="a_r");
    if(!plan.ready)return finish();
    auto lease=R::stage(plan,error);check("explicit_atomic_publication",lease&&lease->publish(error));
    if(!lease||!lease->published())return finish();
    Otto::Document saved;const auto manifest=plan.publishedFolder.getChildFile("otto.ini");
    check("cold_registered_source_row_keeps_a_r",Otto::loadDocument(manifest,saved,error)&&saved.audio.size()==1&&saved.audio[0].rows.size()==1&&saved.audio[0].rows[0].name=="a_r");
    if(saved.audio.size()!=1||saved.audio[0].rows.size()!=1)return finish();
    const auto& row=saved.audio[0].rows[0];const auto publishedAudio=plan.publishedFolder.getChildFile(saved.audio[0].relativePath);
    ProjectModel inserted;const auto tid=inserted.addTypedTrack(TrackType::hachi,"named-source");
    const auto cid=inserted.addMaterialPronunciations(publishedAudio,saved.audio[0].rows,{row.materialRegionId},0,tid,error);
    auto insertedData=inserted.snapshot();bool label=!cid.isEmpty()&&insertedData.tracks.size()==1&&insertedData.tracks[0].clips.size()==1&&!insertedData.tracks[0].clips[0].notes.empty();
    if(label)for(const auto& n:insertedData.tracks[0].clips[0].notes)label&=n.label=="a_r"&&n.materialBoundAlias=="a_r"&&n.pronunciationKind==PronunciationKind::transition;
    check("actual_material_insertion_uses_a_r_not_dash",label);
    ProjectModel cold;const auto file=root.getChildFile("named-source.hjpx");bool persisted=inserted.save(file,error)&&cold.load(file,error);
    if(persisted)for(const auto& t:cold.snapshot().tracks)for(const auto& c:t.clips)for(const auto& n:c.notes)persisted&=n.label=="a_r"&&n.materialBoundAlias=="a_r";
    check("actual_named_note_save_and_cold_read",persisted&&label);
    auto bound=unknownData;
    for(auto& c:bound.tracks[0].clips)for(auto& n:c.notes){n.materialAudioId=row.materialAudioId;n.materialRegionId=row.materialRegionId;n.materialBoundAlias="a_r";n.materialSourceStartSeconds=.2;n.materialSourceEndSeconds=.4;}
    SampleRegionSetting inherited;
    check("same_complete_bound_source_alias_can_be_inherited",nativeLogicalTransitionSourceRow(bound,bound.logicalTransitions[0],inherited,resolved,error)&&inherited.name=="a_r");
    bound.tracks[0].clips[1].notes[0].materialRegionId="different-source-region";
    check("different_bound_regions_never_guess_phonemes_from_lyrics",nativeLogicalTransitionSourceRow(bound,bound.logicalTransitions[0],inherited,resolved,error)&&inherited.name=="transition");
    ProjectModel sourceModel;sourceModel.resetDocument(data);ProjectModel sourceCold;const auto sourceProject=root.getChildFile("logical-alias.hjpx");
    check("project_logical_alias_survives_full_codec",sourceModel.save(sourceProject,error)&&sourceCold.load(sourceProject,error)&&sourceCold.snapshot().logicalTransitions.size()==1&&sourceCold.snapshot().logicalTransitions[0].pronunciation=="a_r");
    check("original_source_pcm_unchanged",juce::SHA256(source).toHexString()==before);
    lease->retainAfterAdoption();return finish();
}
}
