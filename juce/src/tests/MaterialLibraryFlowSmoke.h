#pragma once
#include "../MaterialRegistrationAnalysis.h"
#include "../NativeAutoMaterialIndex.h"
#include <juce_cryptography/juce_cryptography.h>
#include <iostream>

namespace hachi {
inline bool checkOptionalMaterialBank(const juce::File& out,const juce::File& bank)
{
    if(!bank.isDirectory()||out.isAChildOf(bank))return false;
    ProjectData score;TrackData track;track.id="voice";track.trackType=TrackType::hachi;track.compose=true;
    ClipData clip;clip.id="score";clip.durationSeconds=1.;
    for(int i=0;i<2;++i){NoteData note;note.id="n"+juce::String(i);note.label="a";note.midiNote=60+i*12;
        note.startSeconds=.5*i;note.durationSeconds=.5;clip.notes.push_back(note);}
    track.clips={clip};score.tracks={track};ProjectModel model;model.resetDocument(score);
    const auto revision=model.revisionNumber();juce::String error;
    NativeAutoMaterialIndex::Prepared prepared;
    if(!NativeAutoMaterialIndex::prepare(score,track.id,{},{{bank,UtauMode::classic}},{},prepared,error)
        ||!NativeAutoMaterialIndex::resolve(prepared,error)||prepared.choices.size()!=2||model.revisionNumber()!=revision){
        std::cerr<<"bank_preview_failed="<<error<<std::endl;return false;}
    const auto report=model.applyAutomaticMaterialSources(prepared.choices,prepared.bridgeChoices,revision,error);
    if(report.rejected||!report.changed||report.tickets.empty())return false;
    auto config=backend::AnalysisService::configFromEnvironment();config.preserveFullSourcePitch=true;
    for(const auto& ticket:report.tickets){
        auto facts=backend::AnalysisService::analyse(ticket.sourceFile,config,error,{});
        if(error.isNotEmpty()||!model.completeMaterialSourceAnalysis(ticket,facts.notes,error))return false;
    }
    return model.pendingMaterialSourceAnalyses().empty()&&model.save(out.getChildFile("selected-voicebank.hjpx"),error);
}

// Real-model acceptance only. Never register the caller's directory or modify its manifest.
inline bool runMaterialLibraryFlowSmoke(const juce::File& out,const juce::File& original)
{
    if(!original.existsAsFile()||out.exists())return false;
    const auto root=out.getChildFile("library"),manifest=root.getChildFile("otto.ini");
    const auto audio=root.getChildFile("nested").getChildFile(original.getFileName());
    if(audio.getParentDirectory().createDirectory().failed()||!original.copyFileTo(audio))return false;
    const auto source=juce::SHA256(original).toHexString();
    if(juce::SHA256(audio).toHexString()!=source)return false;
    juce::String error;SampleRegionSetting row;row.name="manual-pitch-test";row.materialAudioId="sample";
    row.materialRegionId="manual";row.regionStartSeconds=.01;row.alignmentSeconds=.02;row.regionEndSeconds=.1;
    OttoMaterialIO::Document doc;
    if(!OttoMaterialIO::replaceAudio(doc,manifest,audio,{row},error,"sample")||!OttoMaterialIO::saveDocument(manifest,doc,error))return false;
    auto config=backend::AnalysisService::configFromEnvironment();config.preserveFullSourcePitch=true;
    MaterialRegistrationAnalysis::Report first,second;
    if(!MaterialRegistrationAnalysis::prepare(doc,manifest,config,first,error)||first.analysisCalls!=1
        ||!OttoMaterialIO::saveDocument(manifest,doc,error)){std::cerr<<error<<std::endl;return false;}
    const auto saved=juce::SHA256(manifest).toHexString();OttoMaterialIO::Document cold;
    if(!OttoMaterialIO::loadDocument(manifest,cold,error)||!MaterialRegistrationAnalysis::prepare(cold,manifest,config,second,error)
        ||second.hits!=1||second.analysisCalls!=0||first.configSig!=second.configSig)return false;
    backend::AnalysisResult facts;
    if(!MaterialSourceAnalysisCache::lookup(cold,manifest,audio,source,second.configSig,facts,error)||facts.sourcePitchNotes.empty())return false;
    std::vector<SampleRegionSetting> rows;
    if(!OttoMaterialIO::loadAudio(manifest,audio,rows,error,nullptr,"sample")||rows.size()!=1||rows[0].name!=row.name)return false;
    ProjectModel project;const auto lane=project.addTypedTrack(TrackType::hachi,"Material");
    const auto id=project.addMaterialPronunciations(audio,rows,{"manual"},1.,lane,error);
    if(id.isEmpty())return false;
    const auto imported=project.snapshot().tracks.front().clips.front();
    if(imported.notes.empty()||!project.setClipAudioAnalysis(id,facts.notes,imported))return false;
    project.setNativeTrimSourceAnalysis(audio,facts.sourcePitchNotes,source);
    const auto path=out.getChildFile("material-roundtrip.hjpx");ProjectModel reopened;
    if(!project.save(path,error)||!reopened.load(path,error))return false;
    const auto data=reopened.readSnapshot();if(data->tracks.size()!=1||data->tracks.front().clips.size()!=1)return false;
    const auto& clip=data->tracks.front().clips.front();
    std::cout<<"registered_cache_hits="<<second.hits<<" neural_calls="<<second.analysisCalls<<std::endl;
    return clip.notes.size()==1&&clip.notes.front().id==imported.notes.front().id&&clip.notes.front().materialAudioId=="sample"
        &&clip.notes.front().materialRegionId=="manual"&&clip.notes.front().label==imported.notes.front().label
        &&std::abs(clip.notes.front().durationSeconds-imported.notes.front().durationSeconds)<1.e-8
        &&juce::SHA256(manifest).toHexString()==saved&&juce::SHA256(original).toHexString()==source;
}
}
