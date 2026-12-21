#include "MaterialRegistrationAnalysis.h"
#include <juce_cryptography/juce_cryptography.h>
#include <map>
#include <set>

namespace hachi
{
bool MaterialRegistrationAnalysis::ensure(const juce::File& actual,const juce::String& sourceSHA,
    const backend::AnalysisConfig& requested,const juce::String& configSig,backend::AnalysisResult& result,
    juce::String& encoded,Report& report,juce::String& error,Cancel cancel,Progress progress,CacheResolver recover,CacheSink checkpoint)
{
    error.clear();const auto cancelled=[&]{return cancel&&cancel();};
    const auto fail=[&](const juce::String& why){error=why;return false;};
    if(cancelled())return fail("Material analysis cancelled");
    if(configSig.isEmpty())return fail("A verified current model/config signature is required for new material analysis");
    report.configSig=configSig;auto config=requested;config.preserveFullSourcePitch=true;
    backend::AnalysisResult candidate;bool restored=false;
    if(recover){restored=recover(actual,sourceSHA,configSig,candidate,error);if(!restored&&error.isNotEmpty())return false;}
    if(restored)++report.hits;
    else
    {
        const auto status=backend::AnalysisService::status(config);
        if(!status.gameModelReady||!status.fcpeModelReady)return fail("An uncached source requires complete GAME/FCPE models");
        if(progress)progress("Analysing uncached GAME+FCPE source: "+actual.getFileName());
        candidate=backend::AnalysisService::analyse(actual,config,error);++report.analysisCalls;
        if(error.isNotEmpty())return false;
    }
    if(cancelled())return fail("Material analysis cancelled");
    juce::String payload;if(!MaterialSourceAnalysisCache::encode(actual,sourceSHA,configSig,candidate,payload,error))return false;
    if(!restored&&checkpoint&&!checkpoint(actual,sourceSHA,configSig,candidate,error))return false;
    if(cancelled())return fail("Material analysis cancelled");
    result=std::move(candidate);encoded=std::move(payload);return true;
}
bool MaterialRegistrationAnalysis::prepare(OttoMaterialIO::Document& candidate,const juce::File& manifest,
    const backend::AnalysisConfig& requested,Report& report,juce::String& error,
    Cancel cancel,Progress progress,SourceResolver resolve,CacheResolver recover,CacheSink checkpoint)
{
    using Cache=MaterialSourceAnalysisCache;using String=juce::String;
    report={};error.clear();Report built;
    const auto fail=[&](const String& why){error=why;report=built;return false;};
    const auto cancelled=[&]{return cancel&&cancel();};
    const auto pathKey=[](const juce::File& file)
    {
        auto key=file.getFullPathName().replaceCharacter('\\','/');
#if JUCE_WINDOWS
        key=key.toLowerCase();
#endif
        return key;
    };
    if(cancelled())return fail("Material registration analysis cancelled; no candidate was changed");
    auto config=requested;config.preserveFullSourcePitch=true;
    const auto status=backend::AnalysisService::status(config);
    const bool modelsAvailable=status.gameModelReady&&status.fcpeModelReady;
    if(modelsAvailable)
    {
        built.configSig=Cache::signature(config,error);
        if(built.configSig.isEmpty()){report=built;return false;}
    }
    else built.warnings.add("Models unavailable: stored source SHA/epoch/config provenance only; no equivalence to current model files is claimed");
    if(cancelled())return fail("Material registration analysis cancelled; no candidate was changed");
    struct Source{juce::File logical,actual;String sha;std::set<String> declaredSHA;bool silenceOnly=true;};
    std::map<String,Source> sources;
    for(const auto& variant:candidate.audio)
    {
        const auto logical=manifest.getParentDirectory().getChildFile(variant.relativePath);
        if(!logical.isAChildOf(manifest.getParentDirectory()))return fail("Registered audio path leaves its manifest folder");
        const auto key=pathKey(logical);auto found=sources.find(key);
        if(found==sources.end())
        {
            const auto actual=resolve?resolve(logical):logical;
            if(actual==juce::File{}||!actual.existsAsFile())return fail("Missing physical source for material registration: "+logical.getFullPathName());
            found=sources.emplace(key,Source{logical,actual,{},{}}).first;
        }
        const auto declared=variant.sourceAnnotation.getProperty("audioSHA",{}).toString();
        if(declared.isNotEmpty())found->second.declaredSHA.insert(declared.toLowerCase());
        const auto phones=variant.sourceAnnotation.getProperty("phones",{});
        found->second.silenceOnly &= declared.isNotEmpty()&&phones.isArray()&&phones.size()>0
            &&std::all_of(phones.getArray()->begin(),phones.getArray()->end(),[](const auto& ph){return ph["symbol"].toString()=="SP"&&ph["eventKind"].toString()=="silence";})
            &&!variant.rows.empty()&&std::all_of(variant.rows.begin(),variant.rows.end(),[](const auto& r){return r.nativeUnpitched&&r.name=="SP";});
    }
    built.files=int(sources.size());
    // Full source observations are operation-local, not path/mtime trust. Each
    // actual path is hashed once here and again at the final source gate.
    std::map<String,std::pair<juce::File,String>> observed;std::map<String,int> shaUses;
    for(auto& [key,source]:sources)
    {
        juce::ignoreUnused(key);if(cancelled())return fail("Material registration analysis cancelled; no candidate was changed");
        const auto actualKey=pathKey(source.actual);auto at=observed.find(actualKey);
        if(at==observed.end())at=observed.emplace(actualKey,std::make_pair(source.actual,juce::SHA256(source.actual).toHexString())).first;
        source.sha=at->second.second;
        for(const auto& declared:source.declaredSHA)if(declared!=source.sha)return fail("Source bytes no longer match immutable raw annotations: "+source.actual.getFullPathName());
        ++shaUses[source.sha];
    }
    // Candidate remains immutable throughout acquisition. No growing-document
    // store/validation/clone and no repeated scan/decode of old cache envelopes.
    Cache::LookupSession candidateLookup(candidate);
    struct Previous
    {
        bool loaded=false;std::shared_ptr<const OttoMaterialIO::Document> document;
        std::unique_ptr<Cache::LookupSession> lookup;
    };
    std::map<String,Previous> previous;
    struct Known{backend::AnalysisResult analysis;Cache::LookupReceipt receipt;bool inCandidate=false;};
    std::map<String,Known> sameSHA;
    std::vector<Cache::StoreRequest> requests;int position=0;
    for(const auto& [key,source]:sources)
    {
        juce::ignoreUnused(key);if(cancelled())return fail("Material registration analysis cancelled; no candidate was changed");
        // Only explicit silence in EVERY variant can omit F0. Never classify
        // quiet singing, whispered CVs or a failed analysis as silence.
        if(source.silenceOnly)
        {
            built.silenceOnlyPaths.add(source.logical.getFullPathName());
            built.warnings.add("Declared silence only; retained without pitch: "+source.logical.getFileName());
            ++position;continue;
        }
        if(const auto known=sameSHA.find(source.sha);known!=sameSHA.end())
        {
            // Same result/payload, but retain EACH logical path in the batch so
            // a corrupt old path-owner is cleared instead of shadowing the one
            // valid shared SHA owner on later reads. Batch owns de-duplication.
            ++built.hits;requests.push_back({source.logical,known->second.receipt.encoded,source.sha,known->second.receipt.configSig});++position;continue;
        }
        backend::AnalysisResult analysis;Cache::LookupReceipt receipt;String lookupError;
        bool found=candidateLookup.lookup(manifest,source.logical,source.sha,built.configSig,analysis,lookupError,&receipt);
        if(lookupError.isNotEmpty())built.warnings.add("Explicit derived-cache repair: "+lookupError);
        if(found&&!analysis.status.gameModel.equalsIgnoreCase(config.gameModel)){found=false;built.warnings.add("Stored cache uses another requested GAME variant");}
        if(found)
        {
            ++built.hits;if(shaUses[source.sha]>1)sameSHA.emplace(source.sha,Known{std::move(analysis),std::move(receipt),true});
            ++position;continue;
        }
        const auto previousManifest=OttoMaterialIO::findManifest(source.actual);
        if(previousManifest!=juce::File{})
        {
            auto& old=previous[pathKey(previousManifest)];String why;
            if(!old.loaded)
            {
                old.loaded=true;old.document=OttoMaterialIO::sharedDocument(previousManifest,why);
                if(old.document)old.lookup=std::make_unique<Cache::LookupSession>(*old.document);
                else if(why.isNotEmpty())built.warnings.add("Previous source manifest cache unavailable: "+why);
            }
            if(old.lookup)
            {
                found=old.lookup->lookup(previousManifest,source.actual,source.sha,built.configSig,analysis,why,&receipt);
                if(found&&!analysis.status.gameModel.equalsIgnoreCase(config.gameModel))found=false;
                if(why.isNotEmpty())built.warnings.add("Previous source cache ignored: "+why);
            }
        }
        if(found)++built.hits; // carry the fully checked original opaque receipt; never reencode a cache hit
        else
        {
            if(!modelsAvailable)return fail("Detection models are unavailable and this source/requested GAME variant has no complete registered cache: "+source.actual.getFullPathName());
            if(progress)progress("GAME+FCPE material registration "+String(position+1)+"/"+String(built.files)+": "+source.actual.getFileName());
            String encoded;
            if(!ensure(source.actual,source.sha,config,built.configSig,analysis,encoded,built,error,cancel,progress,recover,checkpoint))
            {error=source.logical.getFileName()+": "+error;report=built;return false;}
            receipt.encoded=std::move(encoded);receipt.sourceSHA=source.sha;receipt.configSig=built.configSig;
        }
        if(receipt.encoded.isEmpty()||receipt.sourceSHA!=source.sha||receipt.configSig.isEmpty()
            ||(built.configSig.isNotEmpty()&&receipt.configSig!=built.configSig))return fail("Acoustic cache acquisition lost its exact source/config receipt");
        requests.push_back({source.logical,receipt.encoded,source.sha,receipt.configSig});
        if(shaUses[source.sha]>1)sameSHA.emplace(source.sha,Known{std::move(analysis),std::move(receipt),false});
        ++position;
    }
    for(const auto& [key,source]:observed)
    {
        juce::ignoreUnused(key);if(cancelled())return fail("Material registration analysis cancelled; no candidate was changed");
        if(!source.first.existsAsFile()||juce::SHA256(source.first).toHexString()!=source.second)
            return fail("Physical source changed during material registration; no candidate was changed: "+source.first.getFullPathName());
    }
    // Last cancellation/source gate before the transactional in-memory commit.
    // The caller MUST still recheck publication revision/source/manifest gates.
    if(cancelled())return fail("Material registration analysis cancelled; no candidate was changed");
    if(requests.empty())
    {if(!OttoMaterialIO::validate(candidate,error)){report=built;return false;}}
    else if(!Cache::storeBatch(candidate,manifest,requests,error)){report=built;return false;}
    report=std::move(built);return true;
}
}
