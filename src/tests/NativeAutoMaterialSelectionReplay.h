#pragma once
#include "../NativeAutoMaterialIndex.h"
#include "NativeAutomaticMaterialEdgeAudit.h"
#include <juce_cryptography/juce_cryptography.h>
#include <iostream>

namespace hachi
{
// Bounded diagnostic replay of a producer's EXISTING selectedPath. No Index
// preparation, candidate scoring, DP, NN, bank writes or source substitution.
// Every referenced row/alias is freshly resolved by the original Catalog.
inline bool replayNativeAutomaticMaterialSelection(const juce::File& checkpoint,const juce::File& receipt,
    const juce::File& outputJson,const juce::File& outputProject,juce::String& error)
{
    error.clear();const auto fail=[&](const juce::String& why){error=why;return false;};
    if(outputJson==checkpoint||outputJson==receipt||outputJson.exists()||(outputProject!=juce::File{}&&outputProject.exists()))
        return fail("Replay outputs must be new owned files, never an input overwrite");
    const auto checkpointSHA=juce::SHA256(checkpoint).toHexString(),receiptSHA=juce::SHA256(receipt).toHexString();
    const auto evidence=juce::JSON::parse(receipt.loadFileAsString());
    const auto values=evidence.getProperty("selectedPath",{});const auto* path=values.getArray();
    if(!path||path->isEmpty()||path->size()>4096)return fail("Missing or over-budget original selectedPath evidence");
    const juce::File bank(evidence.getProperty("datasetRoot",{}).toString());
    if(outputJson.isAChildOf(bank)||(outputProject!=juce::File{}&&outputProject.isAChildOf(bank)))return fail("Replay cannot write inside the read-only source library");
    ProjectModel model;if(!model.load(checkpoint,error))return false;const auto project=model.snapshot();
    const auto trackId=evidence.getProperty("scoreTrackId",{}).toString();
    const auto track=std::find_if(project.tracks.begin(),project.tracks.end(),[&](const auto& t){return t.id==trackId;});
    if(track==project.tracks.end())return fail("Original selected track identity is absent from the checkpoint");
    struct Target {const NoteData* note=nullptr;double start=0;};std::vector<Target> targets;
    for(const auto& parent:track->clips)for(const auto& n:parent.notes)if(n.pronunciationKind!=PronunciationKind::transition)targets.push_back({&n,parent.startSeconds+n.startSeconds});
    std::stable_sort(targets.begin(),targets.end(),[](const auto& a,const auto& b){return a.start==b.start?a.note->id<b.note->id:a.start<b.start;});
    if(targets.size()!=std::size_t(int(evidence.getProperty("scoreNotes",0))))return fail("Checkpoint score-note count differs from the selected-path receipt");
    MaterialPronunciationCatalog::ResolutionSession resolution;
    std::map<juce::String,std::shared_ptr<const OttoMaterialIO::Document>> documents;std::map<juce::String,juce::String> hashes;
    const auto resolve=[&](const juce::File& audio,const juce::String& audioId,const juce::String& rowId,const juce::String& alias,
        MaterialPronunciationCatalog::Entry& current,MaterialPronunciationCatalog::SharedRows& rows)->bool
    {
        const auto manifest=OttoMaterialIO::findManifest(audio);if(manifest==juce::File{})return fail("Selected source lost its authoritative OTTO manifest");
        const auto key=manifest.getFullPathName();auto document=documents.find(key);
        if(document==documents.end())
        {
            const auto loaded=OttoMaterialIO::sharedDocument(manifest,error);if(!loaded)return false;
            if(!resolution.expectManifest(manifest,loaded->fingerprint,error))return false;
            hashes.emplace(key,juce::SHA256(loaded->fingerprint).toHexString());document=documents.emplace(key,loaded).first;
        }
        const auto source=std::find_if(document->second->audio.begin(),document->second->audio.end(),[&](const auto& a){return a.id==audioId;});
        if(source==document->second->audio.end())return fail("Exact selected source annotation variant disappeared");
        MaterialPronunciationCatalog::Entry selected;selected.audio=audio;selected.root=manifest.getParentDirectory();selected.manifest=manifest;
        selected.audioId=audioId;selected.regionId=rowId;selected.alias=alias;
        return resolution.resolve(selected,current,error,&rows)
            &&resolution.expectAudioSHA(audio,source->sourceAnnotation.getProperty("audioSHA",{}).toString(),error);
    };
    std::vector<ProjectModel::MaterialSourceChoice> choices;std::vector<ProjectModel::MaterialBridgeChoice> bridges;std::set<juce::String> assigned;
    for(const auto& step:*path)
    {
        const int start=int(step.getProperty("start",-1)),count=int(step.getProperty("count",0));
        const auto sourceValues=step.getProperty("sources",{});const auto* sources=sourceValues.getArray();
        if(start<0||count<1||std::size_t(start+count)>targets.size()||!sources||sources->size()!=count)
            return fail("Malformed original selected-path note/source span");
        if(step.getProperty("candidate",{}).toString().upToFirstOccurrenceOf("|c_",false,false)!=targets[std::size_t(start)].note->id)
            return fail("Original selected candidate identity differs from checkpoint note order");
        for(int j=0;j<count;++j)
        {
            const auto& src=(*sources)[j];MaterialPronunciationCatalog::Entry current;MaterialPronunciationCatalog::SharedRows rows;
            if(!resolve(juce::File(src.getProperty("audio",{}).toString()),src.getProperty("audioId",{}).toString(),src.getProperty("rowId",{}).toString(),src.getProperty("alias",{}).toString(),current,rows))return false;
            const auto& id=targets[std::size_t(start+j)].note->id;if(!assigned.insert(id).second)return fail("Duplicate original selected score identity");
            choices.push_back({id,current.audio,rows,current.audioId,current.regionId,current.alias,true,{},current.manifest,hashes.at(current.manifest.getFullPathName())});
        }
        const auto bridgeId=step.getProperty("bridge",{}).toString();
        if(bridgeId.isNotEmpty())
        {
            if(start==0)return fail("An original phrase-start step cannot have an incoming bridge");
            const auto middle=bridgeId.fromFirstOccurrenceOf("->",false,false).upToLastOccurrenceOf("->",false,false);
            const auto fields=juce::StringArray::fromLines(middle);if(fields.size()!=4)return fail("Malformed exact original bridge source identity");
            MaterialPronunciationCatalog::Entry current;MaterialPronunciationCatalog::SharedRows rows;
            if(!resolve(juce::File(fields[0]),fields[1],fields[2],fields[3],current,rows))return false;
            bridges.push_back({targets[std::size_t(start-1)].note->id,targets[std::size_t(start)].note->id,current.audio,rows,current.audioId,current.regionId,current.alias,current.manifest,hashes.at(current.manifest.getFullPathName())});
        }
    }
    std::vector<juce::String> missing;const auto uncovered=evidence.getProperty("uncovered",{});
    if(const auto* rows=uncovered.getArray())for(const auto& n:*rows)if(!bool(n.getProperty("barrier",false)))missing.push_back(n.getProperty("note",{}).toString());
    if(!resolution.finish(error))return false;
    const auto before=model.contentFingerprint();const auto revision=model.revisionNumber();
    const bool commit=outputProject!=juce::File{};
    const auto report=model.applyAutomaticMaterialSources(choices,bridges,revision,error,commit,missing);
    auto result=juce::var(new juce::DynamicObject());const auto put=[&](const char* key,const juce::var& value){result.getDynamicObject()->setProperty(key,value);};
    put("checkpoint",checkpoint.getFullPathName());put("checkpointSHA256",checkpointSHA);put("selectedPathReceipt",receipt.getFullPathName());put("receiptSHA256",receiptSHA);
    put("noIndexOrDPReplan",true);put("choices",int(choices.size()));put("realBridges",int(bridges.size()));put("rejected",report.rejected);put("error",error);
    put("preflightDidNotChangeLive",commit?true:model.contentFingerprint()==before&&model.revisionNumber()==revision);
    juce::Array<juce::var> diagnostics;for(const auto& d:report.diagnostics)diagnostics.add(d);put("diagnostics",diagnostics);
    juce::Array<juce::var> manifests;for(const auto& [file,sha]:hashes){auto m=juce::var(new juce::DynamicObject());m.getDynamicObject()->setProperty("manifest",file);m.getDynamicObject()->setProperty("currentAuthoritativeSHA256",sha);manifests.add(m);}put("manifests",manifests);
    bool ok=!report.rejected;
    if(commit&&ok)
    {
        ok=model.save(outputProject,error);ProjectModel cold;if(ok)ok=cold.load(outputProject,error);
        if(ok)
        {
            const auto coldProject=cold.snapshot();ProjectData scoped;
            for(const auto& t:coldProject.tracks)if(t.id==trackId)scoped.tracks.push_back(t);
            for(const auto& g:coldProject.nativeVirtualGroups)if(g.trackId==trackId)scoped.nativeVirtualGroups.push_back(g);
            const auto audit=auditNativeAutomaticMaterialEdges(scoped);
            put("coldContinuousEdges",int(audit.continuous));put("coldBridgedEdges",int(audit.bridged));put("coldPureVowelExceptions",int(audit.pureVowelExceptions));
            put("coldMissingSources",int(audit.missing));put("coldUnbridgedEdges",int(audit.unbridged));ok=audit.unbridged==0&&audit.missing==missing.size();
        }
        put("pendingAnalysisOnlyNotAudioAcceptance",true);put("stagedProject",outputProject.getFullPathName());put("error",error);
    }
    put("success",ok);
    if(juce::SHA256(checkpoint).toHexString()!=checkpointSHA||juce::SHA256(receipt).toHexString()!=receiptSHA)return fail("Replay input bytes changed during the diagnostic");
    if(outputJson.getParentDirectory().createDirectory().failed()||!outputJson.replaceWithText(juce::JSON::toString(result,true)))return fail("Could not save the owned replay report");
    std::cout<<"selection_replay="<<ok<<"|choices="<<choices.size()<<"|bridges="<<bridges.size()<<"|no_DP=1"<<std::endl;
    return ok;
}
}
