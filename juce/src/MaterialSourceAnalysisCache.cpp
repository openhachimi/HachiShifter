#include "MaterialSourceAnalysisCache.h"
#include "VoiceRecordingCache.h"
#include "NativeDatasetAnnotation.h"
#include "ProjectFileIO.h"
#include "MaterialPreparationTasks.h"
#include <juce_cryptography/juce_cryptography.h>
#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <set>

namespace hachi
{
juce::String MaterialSourceAnalysisCache::sourceSignature(const juce::File& file)
{return VoiceRecordingCache::sourceSignature(file);}
namespace
{
using S = juce::String;
using V = juce::var;
using Cache = MaterialSourceAnalysisCache;
constexpr const char* schema = "hachi.material-source-analysis.v1";
bool fail(S& error, const S& message) { error = "Material analysis cache: " + message; return false; }
bool sha(const S& s) { return s.length() == 64 && s.containsOnly("0123456789abcdef"); }
V object() { return V(new juce::DynamicObject()); }
void put(V& v, const char* name, const V& value) { v.getDynamicObject()->setProperty(name, value); }
bool samePath(S a, S b)
{
#if JUCE_WINDOWS
    return a.equalsIgnoreCase(b);
#else
    return a == b;
#endif
}
S pathKey(S path)
{
#if JUCE_WINDOWS
    return path.toLowerCase();
#else
    return path;
#endif
}
bool relativePath(const juce::File& manifest, const juce::File& audio, S& path, S& error)
{
    if (!audio.isAChildOf(manifest.getParentDirectory())) return fail(error, "audio outside manifest root");
    path = audio.getRelativePathFrom(manifest.getParentDirectory()).replaceCharacter('\\', '/');
    return true;
}
bool keys(const V& o, const std::set<S>& allowed, S& error)
{
    if (!o.isObject() || !o.getDynamicObject()) return fail(error, "expected object");
    for (const auto& p : o.getDynamicObject()->getProperties())
        if (!allowed.count(p.name.toString())) return fail(error, "unknown field: " + p.name.toString());
    return true;
}
V statusValue(const backend::AnalysisStatus& s)
{
    auto v = object();
    put(v,"requestedBackend",s.requestedBackend); put(v,"activeBackend",s.activeBackend);
    put(v,"gameModelDirectory",s.gameModelDirectory.getFullPathName()); put(v,"fcpeModelPath",s.fcpeModelPath.getFullPathName());
    put(v,"gameModelReady",s.gameModelReady); put(v,"fcpeModelReady",s.fcpeModelReady); put(v,"onnxRuntimeReady",s.onnxRuntimeReady);
    put(v,"gameModel",s.gameModel); put(v,"requestedInference",s.requestedInference); put(v,"activeInference",s.activeInference); put(v,"message",s.message);
    return v;
}
bool statusFromValue(const V& v, backend::AnalysisStatus& s, S& error)
{
    const std::set<S> text{"requestedBackend","activeBackend","gameModelDirectory","fcpeModelPath","gameModel","requestedInference","activeInference","message"};
    auto allowed = text; allowed.insert({"gameModelReady","fcpeModelReady","onnxRuntimeReady"});
    if (!keys(v,allowed,error)) return false;
    for (const auto& name : text) if (!v.getProperty(juce::Identifier(name),{}).isString()) return fail(error,"invalid status string: " + name);
    for (const auto* name : {"gameModelReady","fcpeModelReady","onnxRuntimeReady"})
        if (!v[name].isBool()) return fail(error,"invalid status flag");
    s.requestedBackend=v["requestedBackend"].toString(); s.activeBackend=v["activeBackend"].toString();
    const auto game=v["gameModelDirectory"].toString(),fcpe=v["fcpeModelPath"].toString();
    if ((game.isNotEmpty()&&!juce::File::isAbsolutePath(game)) || (fcpe.isNotEmpty()&&!juce::File::isAbsolutePath(fcpe)))
        return fail(error,"nonabsolute historical model path");
    s.gameModelDirectory=game.isEmpty()?juce::File{}:juce::File(game); s.fcpeModelPath=fcpe.isEmpty()?juce::File{}:juce::File(fcpe);
    s.gameModelReady=bool(v["gameModelReady"]); s.fcpeModelReady=bool(v["fcpeModelReady"]); s.onnxRuntimeReady=bool(v["onnxRuntimeReady"]);
    s.gameModel=v["gameModel"].toString(); s.requestedInference=v["requestedInference"].toString(); s.activeInference=v["activeInference"].toString(); s.message=v["message"].toString();
    return true;
}
bool envelope(const S& encoded, V& out, S& error)
{
    if (encoded.isEmpty() || encoded.getNumBytesAsUTF8()>OttoMaterialIO::maxAnalysisCacheBytes)
        return fail(error,"empty/oversized envelope");
    V v;
    // Generic bounded strict JSON/base64 parser only; NO dataset schema, source
    // truth mutation or eager decoding in OttoMaterialIO itself.
    if (!NativeDatasetAnnotation::decodeBase64(encoded,v,error)) return false;
    if (!keys(v,{"schema","epoch","sourceSHA","configSig","payloadSHA","payloadBytes","payload","status","warning","sourcePitchVoicedPoints"},error)) return false;
    if (v["schema"].toString()!=schema || v["epoch"].toString()!=Cache::algorithmEpoch)
        return fail(error,"unsupported schema/algorithm epoch");
    for (const auto* name : {"sourceSHA","configSig","payloadSHA"})
        if (!v[name].isString() || !sha(v[name].toString())) return fail(error,"invalid SHA: " + S(name));
    if (!(v["payloadBytes"].isInt()||v["payloadBytes"].isInt64()) || juce::int64(v["payloadBytes"])<=0
        || juce::int64(v["payloadBytes"])>juce::int64(Cache::maxPayloadBytes)
        || !(v["sourcePitchVoicedPoints"].isInt()||v["sourcePitchVoicedPoints"].isInt64())
        || juce::int64(v["sourcePitchVoicedPoints"])<0 || !v["payload"].isString() || !v["warning"].isString())
        return fail(error,"invalid payload bounds/types");
    backend::AnalysisStatus status;
    if (!statusFromValue(v["status"],status,error)) return false;
    out=std::move(v); return true;
}
// A cache can carry analysis facts, not project graphs/owners or a new source
// clock. Reject these BEFORE Model's legacy recovery/normalisation can hide one.
bool rawShape(const juce::MemoryBlock& bytes, S& error)
{
    // Structural preflight only. The SAME bytes immediately go through
    // ProjectModel::loadSerializedState -> validatedTree's complete re-encode
    // equality guard below. Do not perform that expensive roundtrip twice.
    const auto root=juce::ValueTree::readFromData(bytes.getData(),bytes.getSize());
    if (!root.hasType("HachiShifterProject") || root.getNumChildren()!=2 || root.getProperty("hamoodState").toString().isNotEmpty())
        return fail(error,"payload is not a two-track facts container");
    int trackIndex=0;
    for (const auto track : root)
    {
        if (!track.hasType("Track") || track.getNumChildren()!=1 || track.getProperty("referenceTrackId").toString().isNotEmpty())
            return fail(error,"extra graph/track relationship");
        const auto clip=track.getChild(0);
        if (!clip.hasType("Clip") || double(clip.getProperty("startSeconds"))!=0 || double(clip.getProperty("sourceOffsetSeconds"))!=0
            || double(clip.getProperty("audioStartSeconds"))!=0 || clip.getProperty("sourceFile").toString().isNotEmpty()
            || clip.getProperty("sourceFileRelative").toString().isNotEmpty() || bool(clip.getProperty("nativeAudioLinked"))
            || bool(clip.getProperty("glideConnectedToNext")) || bool(clip.getProperty("glideConnectedFromPrevious")))
            return fail(error,"payload source clock/owner was modified");
        std::set<S> ids;
        for (const auto note : clip)
        {
            if (!note.hasType("Note") || note.getProperty("clipPartId").toString().isNotEmpty()
                || note.getProperty("materialAudioId").toString().isNotEmpty() || note.getProperty("materialRegionId").toString().isNotEmpty())
                return fail(error,"extra graph, source clock or authored material binding");
            const auto id=note.getProperty("id").toString();
            if (id.isEmpty() || !ids.insert(id).second) return fail(error,"empty/duplicate analysis note ID");
            const std::set<S> leaves{"PitchPoint","PitchControlPoint","DiffSingerPitchOffsetPoint","DiffSingerPitchReferencePoint",
                "AmplitudeEnvelopePoint","NativeSegment","FlagCurveOverride","FlagCurvePoint","Sibilant"};
            for (const auto leaf : note)
                if (!leaves.count(leaf.getType().toString()) || leaf.getNumChildren()!=0)
                    return fail(error,"unexpected nested graph/clock in analysis note");
        }
        if (track.getProperty("id").toString()!=(trackIndex++==0?"analysis-detected":"analysis-source-pitch"))
            return fail(error,"unexpected analysis track order");
    }
    return true;
}
bool factsShape(const ProjectData& p, std::size_t expectedVoiced, S& error)
{
    if (p.tracks.size()!=2 || !p.nativeConnections.empty() || !p.nativeVirtualGroups.empty() || !p.logicalTransitions.empty()
        || !p.consonantMerges.empty() || !p.tempoChanges.empty() || p.hamoodState.isNotEmpty()) return fail(error,"extra graphs in facts container");
    std::size_t voiced=0,points=0;
    for (std::size_t i=0;i<2;++i)
    {
        const auto& t=p.tracks[i];
        if (t.clips.size()!=1 || t.referenceTrackId.isNotEmpty()) return fail(error,"extra clips/reference track");
        const auto& c=t.clips.front();
        if (!c.parts.empty() || !c.sourceTimeMap.empty() || !c.nativeTrimClock.empty() || c.nativeSourcePitch
            || c.nativeAudioLinked || c.sourceOffsetSeconds!=0 || c.startSeconds!=0 || c.sourceFile!=juce::File{}
            || !std::isfinite(c.durationSeconds) || c.durationSeconds<=0 || c.sourceDurationSeconds!=c.durationSeconds)
            return fail(error,"nonidentity clock/extra acoustic owner");
        double covered=0;
        for (const auto& n:c.notes)
        {
            if (!std::isfinite(n.startSeconds) || !std::isfinite(n.durationSeconds) || n.startSeconds<0 || n.durationSeconds<=0
                || n.startSeconds+n.durationSeconds>c.durationSeconds+1.e-7 || !std::isfinite(n.midiNote)
                || n.midiNote<0 || n.midiNote>127 || !std::isfinite(n.sourceMidiCenter) || n.sourceMidiCenter < -1 || n.sourceMidiCenter>127)
                return fail(error,"invalid analysis note domain/centre");
            double previous=-1; bool hasVoiced=false;
            for (const auto& point:n.contour)
            {
                if (!std::isfinite(point.timeSeconds)||point.timeSeconds<previous||point.timeSeconds<0||point.timeSeconds>n.durationSeconds+1.e-7
                    || !std::isfinite(point.relativeCents)||!std::isfinite(point.withoutVibratoCents)) return fail(error,"invalid source pitch point");
                previous=point.timeSeconds; hasVoiced|=point.voiced;
                if (i==1) {++points;if(point.voiced)++voiced;}
            }
            if (i==1)
            {
                if ((hasVoiced&&n.sourceMidiCenter<0) || n.contour.empty() || n.startSeconds>covered+0.010 || n.contour.front().timeSeconds>0.010
                    || n.contour.back().timeSeconds<n.durationSeconds-0.010 || !n.sourcePitchMeasured)
                    return fail(error,"raw full-source pitch is incomplete");
                covered=std::max(covered,n.startSeconds+n.durationSeconds);
            }
        }
        if (i==1 && (points<2 || covered<c.durationSeconds-0.010)) return fail(error,"missing full-source pitch domain");
    }
    if (voiced!=expectedVoiced) return fail(error,"voiced count differs from raw full-source pitch (UV is not invented)");
    return true;
}
bool unpack(const V& v, const juce::File& origin, backend::AnalysisResult& result, S& error)
{
    const auto encoded=v["payload"].toString();
    if (encoded.length()>int(((Cache::maxPayloadBytes+2)/3)*4)) return fail(error,"compressed payload size limit");
    juce::MemoryOutputStream compressed;
    if (!juce::Base64::convertFromBase64(compressed,encoded) || compressed.getDataSize()==0
        || compressed.getDataSize()>Cache::maxPayloadBytes || juce::Base64::toBase64(compressed.getData(),compressed.getDataSize())!=encoded)
        return fail(error,"invalid compressed payload base64");
    const auto expected=std::size_t(juce::int64(v["payloadBytes"]));
    juce::MemoryInputStream input(compressed.getData(),compressed.getDataSize(),false);
    juce::GZIPDecompressorInputStream gzip(&input,false,juce::GZIPDecompressorInputStream::gzipFormat);
    juce::MemoryOutputStream raw;char buffer[16384];
    while (!gzip.isExhausted())
    {
        const auto n=gzip.read(buffer,int(sizeof(buffer)));
        if (n<=0) break;
        if (std::size_t(n)>expected-raw.getDataSize()) return fail(error,"inflated payload exceeds declared bound");
        raw.write(buffer,std::size_t(n));
    }
    auto bytes=raw.getMemoryBlock();
    if (bytes.getSize()!=expected || juce::SHA256(bytes).toHexString()!=v["payloadSHA"].toString()) return fail(error,"payload length/SHA mismatch");
    if (!rawShape(bytes,error)) return false;
    ProjectModel model;
    if (!model.loadSerializedState(bytes,origin,error)) return false;
    auto data=model.snapshot();
    if (!factsShape(data,std::size_t(juce::int64(v["sourcePitchVoicedPoints"])),error)) return false;
    backend::AnalysisResult found;
    found.notes=std::move(data.tracks[0].clips[0].notes); found.sourcePitchNotes=std::move(data.tracks[1].clips[0].notes);
    found.sourcePitchVoicedPoints=std::size_t(juce::int64(v["sourcePitchVoicedPoints"])); found.warning=v["warning"].toString();
    if (!statusFromValue(v["status"],found.status,error)) return false;
    result=std::move(found);return true;
}
// Envelope parsing (including large Base64 JSON strings) belongs to this
// immutable operation index, not each new-file lookup/store iteration. Payload
// Models are inflated ONLY after a complete source/config match.
struct HeaderIndex
{
    struct Header { std::size_t audioIndex=0; S path,error,encoded; V value; };
    std::vector<Header> headers;
    std::map<S,std::vector<std::size_t>> byPath,bySHA;
    explicit HeaderIndex(const OttoMaterialIO::Document& document,unsigned workers=0)
    {
        for(std::size_t i=0;i<document.audio.size();++i)if(document.audio[i].analysisCache.isNotEmpty())
        {Header header;header.audioIndex=i;header.path=pathKey(document.audio[i].relativePath);header.encoded=document.audio[i].analysisCache;headers.push_back(std::move(header));}
        S workerError;material_preparation::run(headers.size(),workers,[&](std::size_t i){envelope(headers[i].encoded,headers[i].value,headers[i].error);},workerError);
        for(std::size_t i=0;i<headers.size();++i)
        {
            auto& header=headers[i];if(header.value.isVoid()&&header.error.isEmpty())header.error=workerError.isNotEmpty()?workerError:S("Invalid material analysis header");
            byPath[header.path].push_back(i);
            if(header.error.isEmpty())bySHA[header.value["sourceSHA"].toString()].push_back(i);
        }
    }
};
}

struct MaterialSourceAnalysisCache::LookupSession::Impl
{
    HeaderIndex index;
    explicit Impl(const OttoMaterialIO::Document& document,unsigned workers):index(document,workers){}
};
MaterialSourceAnalysisCache::LookupSession::LookupSession(const OttoMaterialIO::Document& document,unsigned workers)
    :impl(std::make_unique<Impl>(document,workers)){}
MaterialSourceAnalysisCache::LookupSession::~LookupSession()=default;
bool MaterialSourceAnalysisCache::LookupSession::lookup(const juce::File& manifest,const juce::File& audio,
    const S& expectedSHA,const S& configSig,backend::AnalysisResult& result,S& error,LookupReceipt* receipt) const
{
    error.clear();if(!sha(expectedSHA)||(configSig.isNotEmpty()&&!sha(configSig)))return fail(error,"current source/config SHA required");
    S path;if(!relativePath(manifest,audio,path,error))return false;
    const auto compatible=[&](const V& value)
    {return value["sourceSHA"].toString()==expectedSHA&&(configSig.isEmpty()||value["configSig"].toString()==configSig);};
    const auto& index=impl->index;
    const auto accept=[&](const HeaderIndex::Header& header)
    {
        if(!unpack(header.value,manifest,result,error))return false;
        if(receipt)*receipt={header.encoded,header.value["sourceSHA"].toString(),header.value["configSig"].toString(),header.value["payloadSHA"].toString()};
        return true;
    };
    if(const auto own=index.byPath.find(pathKey(path));own!=index.byPath.end())for(const auto at:own->second)
    {
        const auto& header=index.headers[at];
        if(header.error.isNotEmpty()){error=header.error;return false;}
        if(compatible(header.value))return accept(header);
    }
    if(const auto same=index.bySHA.find(expectedSHA);same!=index.bySHA.end())for(const auto at:same->second)
    {
        const auto& header=index.headers[at];
        if(compatible(header.value))return accept(header);
    }
    return false;
}

juce::String MaterialSourceAnalysisCache::signature(const backend::AnalysisConfig& config, S& error, const S& epoch)
{
    error.clear();
    if (!config.preserveFullSourcePitch || epoch.isEmpty()) {fail(error,"full-source-pitch opt-in/epoch required");return {};}
    const auto status=backend::AnalysisService::status(config);
    if (!status.gameModelReady || !status.fcpeModelReady) {fail(error,"complete GAME and FCPE model files required");return {};}
    auto v=object(); put(v,"epoch",epoch);put(v,"preserveFullSourcePitch",true);put(v,"gameModel",status.gameModel);
    put(v,"requestedInference",status.requestedInference);put(v,"activeInference",status.activeInference);put(v,"deviceIndex",config.deviceIndex);
    put(v,"runtimeAvailable",status.onnxRuntimeReady);
    auto models=object();
    // These are the exact files loaded by GAME Sessions, plus FCPE. No weights
    // are copied/downloaded. Location and mtime are NOT acoustic identity.
    for (const auto* name : {"encoder.onnx","segmenter.onnx","estimator.onnx","bd2dur.onnx","config.json"})
    {
        const auto file=status.gameModelDirectory.getChildFile(name);
        if (!file.existsAsFile() || file.getSize()<=0) {fail(error,"missing model file: "+S(name));return {};}
        put(models,name,juce::SHA256(file).toHexString());
    }
    if (!status.fcpeModelPath.existsAsFile() || status.fcpeModelPath.getSize()<=0) {fail(error,"missing FCPE model");return {};}
    put(models,"fcpe.onnx",juce::SHA256(status.fcpeModelPath).toHexString());put(v,"models",models);
    S json;if(!NativeDatasetAnnotation::serialize(v,json,error))return {};
    return juce::SHA256(json.toRawUTF8(),json.getNumBytesAsUTF8()).toHexString();
}

bool MaterialSourceAnalysisCache::encode(const juce::File& file,const S& expectedSHA,const S& configSig,
    const backend::AnalysisResult& analysis,S& encoded,S& error)
{
    error.clear();
    if (!sha(expectedSHA)||!sha(configSig)) return fail(error,"complete source/config SHA required");
    if (!file.existsAsFile()||juce::SHA256(file).toHexString()!=expectedSHA) return fail(error,"source changed before encoding");
    double duration=0;
    for (const auto& n:analysis.sourcePitchNotes) duration=std::max(duration,n.startSeconds+n.durationSeconds);
    ProjectData data;data.name="Registered source analysis facts";
    for (int i=0;i<2;++i)
    {
        TrackData track;track.id=i==0?"analysis-detected":"analysis-source-pitch";track.name=track.id;
        ClipData clip;clip.id=i==0?"analysis-detected-clip":"analysis-source-pitch-clip";
        // No media path binding or source map: these are full-file source facts,
        // not a project or a physical playback owner. origin is still passed to
        // the original Model codec for its ordinary relative-path semantics.
        clip.durationSeconds=clip.sourceDurationSeconds=duration;
        clip.notes=i==0?analysis.notes:analysis.sourcePitchNotes;track.clips.push_back(std::move(clip));data.tracks.push_back(std::move(track));
    }
    if (!factsShape(data,analysis.sourcePitchVoicedPoints,error)) return false;
    ProjectModel model;model.resetDocument(std::move(data));const auto bytes=model.serializeState(file,true);
    if (bytes.getSize()==0||bytes.getSize()>maxPayloadBytes||!rawShape(bytes,error)) return fail(error,"invalid/oversized Model payload");
    juce::MemoryOutputStream compressed;
    {juce::GZIPCompressorOutputStream gzip(&compressed,6,false,31);if(!gzip.write(bytes.getData(),bytes.getSize()))return fail(error,"gzip write failed");}
    auto v=object();put(v,"schema",schema);put(v,"epoch",algorithmEpoch);put(v,"sourceSHA",expectedSHA);put(v,"configSig",configSig);
    put(v,"payloadSHA",juce::SHA256(bytes).toHexString());put(v,"payloadBytes",juce::int64(bytes.getSize()));
    put(v,"payload",juce::Base64::toBase64(compressed.getData(),compressed.getDataSize()));put(v,"status",statusValue(analysis.status));put(v,"warning",analysis.warning);
    put(v,"sourcePitchVoicedPoints",juce::int64(analysis.sourcePitchVoicedPoints));
    S json;if(!NativeDatasetAnnotation::serialize(v,json,error))return false;
    const auto candidate=NativeDatasetAnnotation::base64(json);
    V header;backend::AnalysisResult check;
    if (!envelope(candidate,header,error)||!unpack(header,file,check,error)) return false;
    if (!file.existsAsFile()||juce::SHA256(file).toHexString()!=expectedSHA) return fail(error,"source changed during encoding");
    encoded=candidate;return true;
}

bool MaterialSourceAnalysisCache::lookup(const OttoMaterialIO::Document& document,const juce::File& manifest,
    const juce::File& audio,const S& expectedSHA,const S& configSig,backend::AnalysisResult& result,S& error)
{
    error.clear();if(!sha(expectedSHA)||(configSig.isNotEmpty()&&!sha(configSig)))return fail(error,"current source/config SHA required");
    S path;if(!relativePath(manifest,audio,path,error))return false;
    // Prefer this path's physical owner. Annotation variants/aliases/P/C are
    // deliberately absent from every identity test. Other paths with identical
    // bytes may share the one valid first-owner payload.
    for (int pass=0;pass<2;++pass) for(const auto& a:document.audio)
    {
        if(a.analysisCache.isEmpty() || samePath(a.relativePath,path)!=(pass==0))continue;
        V v;S invalid;
        if(!envelope(a.analysisCache,v,invalid)) {if(pass==0){error=invalid;return false;}continue;}
        if(v["sourceSHA"].toString()!=expectedSHA||(configSig.isNotEmpty()&&v["configSig"].toString()!=configSig))continue;
        return unpack(v,manifest,result,error);
    }
    return false;
}

bool MaterialSourceAnalysisCache::storeBatch(OttoMaterialIO::Document& document,const juce::File& manifest,
    const std::vector<StoreRequest>& requests,S& error)
{
    error.clear();
    if(!OttoMaterialIO::validate(document,error))return false; // ONCE for original
    if(requests.empty())return true;
    std::map<S,std::vector<std::size_t>> paths;
    for(std::size_t i=0;i<document.audio.size();++i)paths[pathKey(document.audio[i].relativePath)].push_back(i);
    struct Incoming {const StoreRequest* request=nullptr;S path,sourceSHA,configSig,payloadSHA;};
    std::vector<Incoming> incoming;incoming.reserve(requests.size());
    std::map<S,std::size_t> targetPaths,uniqueSHA;
    for(const auto& request:requests)
    {
        S relative;if(!relativePath(manifest,request.audio,relative,error))return false;
        Incoming item;item.request=&request;item.path=pathKey(relative);
        if(!paths.count(item.path))return fail(error,"registration requires an existing physical audio section: "+relative);
        if(!targetPaths.emplace(item.path,incoming.size()).second)return fail(error,"duplicate physical path in analysis cache batch: "+relative);
        if(!sha(request.expectedSHA)||!sha(request.configSig))return fail(error,"batch requires complete expected source/config SHA");
        V header;backend::AnalysisResult decoded;
        if(!envelope(request.encoded,header,error))return false;
        item.sourceSHA=header["sourceSHA"].toString();item.configSig=header["configSig"].toString();item.payloadSHA=header["payloadSHA"].toString();
        if(item.sourceSHA!=request.expectedSHA||item.configSig!=request.configSig)
            return fail(error,"incoming envelope does not match expected source/config SHA");
        if(!unpack(header,manifest,decoded,error))return false; // EVERY input, not just retained owners
        if(const auto previous=uniqueSHA.find(item.sourceSHA);previous!=uniqueSHA.end())
        {
            const auto& first=incoming[previous->second];
            if(first.configSig!=item.configSig||first.payloadSHA!=item.payloadSHA)
                return fail(error,"contradictory same-source SHA payloads in analysis cache batch");
        }
        else uniqueSHA.emplace(item.sourceSHA,incoming.size());
        incoming.push_back(std::move(item));
    }
    const HeaderIndex old(document); // each old opaque envelope inspected ONCE
    auto candidate=document; // exactly ONE whole-Document clone
    // Clear targeted physical paths together before choosing shared hash owners.
    for(const auto& [path,at]:targetPaths)
    {
        juce::ignoreUnused(at);
        for(const auto index:paths.at(path))candidate.audio[index].analysisCache.clear();
    }
    std::map<S,std::size_t> owners;
    for(const auto& [sourceSHA,at]:uniqueSHA)
    {
        std::optional<std::size_t> owner;
        if(const auto existing=old.bySHA.find(sourceSHA);existing!=old.bySHA.end())for(const auto index:existing->second)
        {
            const auto& header=old.headers[index];
            candidate.audio[header.audioIndex].analysisCache.clear();
            // A stale old owner may itself be explicitly refreshed to DIFFERENT
            // audio bytes in this batch; never assign two hashes to that path.
            const auto target=targetPaths.find(header.path);
            if(target!=targetPaths.end()&&incoming[target->second].sourceSHA!=sourceSHA)continue;
            if(!owner)owner=header.audioIndex;
        }
        if(!owner)owner=paths.at(incoming[at].path).front();
        owners.emplace(sourceSHA,*owner);
    }
    // All clearing precedes assignment, including cross-path/source refreshes.
    for(const auto& [sourceSHA,index]:owners)
        candidate.audio[index].analysisCache=incoming[uniqueSHA.at(sourceSHA)].request->encoded;
    if(!OttoMaterialIO::validate(candidate,error))return false; // ONCE for full final candidate/budgets
    document=std::move(candidate);return true;
}

bool MaterialSourceAnalysisCache::store(OttoMaterialIO::Document& document,const juce::File& manifest,
    const juce::File& audio,const S& encoded,S& error)
{
    // Preserve the original API's self-contained expected identity, then delegate
    // ALL owner/transaction logic to the one batch authority (batch of one).
    error.clear();V header;if(!envelope(encoded,header,error))return false;
    return storeBatch(document,manifest,{{audio,encoded,header["sourceSHA"].toString(),header["configSig"].toString()}},error);
}
}
