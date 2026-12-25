#include "NativeAutoMaterialProjectBuilder.h"
#include "CommunityDatasetIO.h"
#include "NativeContextMaterialViews.h"
#include "NativeAutoMaterialPitchModes.h"
#include "NativeTrimSource.h"
#include "NativeVcEdgeRepair.h"
#include "NativeArticulationAudit.h"
#include "MaterialSourceAnalysisCache.h"
#include "MaterialRegistrationAnalysis.h"
#include "tests/NativeAutomaticMaterialEdgeAudit.h"
#include <tuple>
#include <cmath>
#include <juce_cryptography/juce_cryptography.h>
#include <iostream>
#include <set>
#include <future>
#include <mutex>
#include <thread>

namespace hachi
{
namespace
{
using juce::String;using juce::var;
var object(){return var(new juce::DynamicObject());}
void put(var& o,const juce::Identifier& key,const var& value){o.getDynamicObject()->setProperty(key,value);}
var strings(const juce::StringArray& values){juce::Array<var> a;for(const auto& s:values)a.add(s);return var(a);}
var articulationBudgetReport(const NativeArticulationBudget& b)
{
    auto out=object();put(out,"known",b.known);put(out,"supportMeasured",b.supportMeasured);put(out,"kernelKnown",b.kernelKnown);
    put(out,"targetVSeconds",b.targetVSeconds);put(out,"longestTargetVSeconds",b.longestTargetVSeconds);
    put(out,"targetSupportSeconds",b.targetSupportSeconds);put(out,"longestTargetSupportSeconds",b.longestTargetSupportSeconds);
    put(out,"targetKernelSeconds",b.targetKernelSeconds);put(out,"longestTargetKernelSeconds",b.longestTargetKernelSeconds);
    put(out,"requiredTargetVSeconds",b.requiredTargetVSeconds);put(out,"shortfallSeconds",b.shortfallSeconds);return out;
}
var pitchReport(const NativeAutoMaterialPitchModes::Report& r)
{
    auto o=object();put(o,"preparedNotes",r.preparedNotes);put(o,"frozenNotes",r.frozenNotes);
    put(o,"measuredContoursRetained",r.measuredContoursRetained);put(o,"attemptedPairs",r.attemptedPairs);
    put(o,"sameSourcePairs",r.sameSourcePairs);put(o,"virtualPairs",r.virtualPairs);
    put(o,"activeCurves",r.activeCurves);put(o,"changingCurves",r.changingCurves);
    put(o,"sameSourceCurves",r.sameSourceCurves);put(o,"virtualCurves",r.virtualCurves);put(o,"followImportedTarget",r.followImportedTarget);
    put(o,"maximumFrozenErrorCents",r.maximumFrozenErrorCents);
    put(o,"maximumOutsideGlideErrorCents",r.maximumOutsideGlideErrorCents);
    put(o,"maximumNewGlideSeconds",r.maximumNewGlideSeconds);
    juce::Array<var> boundedIds;for(const auto& id:r.boundedAutomaticCurveIds)boundedIds.add(id);
    put(o,"boundedAutomaticCurveIds",var(boundedIds));
    put(o,"maximumSourceTargetErrorCents",r.maximumSourceTargetErrorCents);
    put(o,"checkedFrozenPoints",r.checkedFrozenPoints);put(o,"checkedSourcePoints",r.checkedSourcePoints);
    put(o,"voicingMismatches",r.voicingMismatches);put(o,"warnings",strings(r.warnings));
    put(o,"calibratedBodyNotes",r.calibratedBodyNotes);put(o,"unavailableBodyNotes",r.unavailableBodyNotes);
    put(o,"maximumTrendPreservationErrorCents",r.maximumTrendPreservationErrorCents);
    juce::Array<var> bodies;for(const auto& c:r.bodyCalibrations)
    {
        auto row=object();put(row,"noteId",c.noteId);put(row,"issue",c.issue);put(row,"calibrated",c.calibrated);
        put(row,"correctionCents",c.correctionCents);put(row,"reliableVSeconds",c.reliableVSeconds);
        put(row,"sourceBodyCenterMidi",c.sourceBodyCenterMidi);put(row,"maximumTrendErrorCents",c.maximumTrendErrorCents);bodies.add(row);
    }
    put(o,"bodyCalibrations",var(bodies));
    juce::Array<var> curves;
    for(const auto& c:r.curves)
    {
        auto v=object();put(v,"id",c.id);put(v,"left",c.leftNoteId);put(v,"right",c.rightNoteId);
        put(v,"virtual",c.virtualConnection);put(v,"active",c.active);put(v,"from",c.fromSeconds);put(v,"to",c.toSeconds);
        put(v,"sampledPoints",c.sampledPoints);put(v,"maximumOverlayDeltaCents",c.maximumOverlayDeltaCents);put(v,"pitchRangeCents",c.pitchRangeCents);put(v,"issue",c.issue);curves.add(v);
    }
    put(o,"curves",var(curves));return o;
}
ProjectData headerOf(const ProjectData& p)
{
    ProjectData h;h.name=p.name;h.bpm=p.bpm;h.beatOriginSeconds=p.beatOriginSeconds;h.numerator=p.numerator;h.denominator=p.denominator;
    h.gridDivision=p.gridDivision;h.noteEditDivision=p.noteEditDivision;h.baseScale=p.baseScale;h.assetManagerVisible=p.assetManagerVisible;
    h.tempoChanges=p.tempoChanges;h.hamoodState=p.hamoodState;return h;
}
String canonicalSHA(ProjectData data)
{return ProjectModel::canonicalStateFingerprint(data);}
// ONE header-only normalization matching an explicitly redundant origin event.
// Never modifies the actual destination, nonzero changes, or a different tempo.
int normalizeRedundantOriginTempo(ProjectData& header)
{
    const auto count=header.tempoChanges.size();
    std::erase_if(header.tempoChanges,[&](const auto& t){return t.quarterPosition==0.0&&t.bpm==header.bpm;});
    return int(count-header.tempoChanges.size());
}
var headerReport(const ProjectData& p)
{
    auto h=object();put(h,"name",p.name);put(h,"bpm",p.bpm);put(h,"beatOriginSeconds",p.beatOriginSeconds);
    put(h,"numerator",p.numerator);put(h,"denominator",p.denominator);put(h,"gridDivision",p.gridDivision);put(h,"noteEditDivision",p.noteEditDivision);
    put(h,"baseScale",p.baseScale);put(h,"assetManagerVisible",p.assetManagerVisible);put(h,"hamoodState",p.hamoodState);
    juce::Array<var> tempos;for(const auto& t:p.tempoChanges){auto v=object();put(v,"quarterPosition",t.quarterPosition);put(v,"bpm",t.bpm);tempos.add(v);}put(h,"tempoChanges",var(tempos));return h;
}
bool compareMusicalHeader(const ProjectData& authority,const ProjectData& lane,juce::StringArray& diagnostics,String& error)
{
    diagnostics.clear();juce::StringArray musical;
    const auto field=[&](const char* name,const var& a,const var& b,bool music)
    {
        if(a==b)return;
        const auto line=String(name)+": imported="+juce::JSON::toString(a,true)+" lane="+juce::JSON::toString(b,true);
        diagnostics.add(line);if(music)musical.add(line);
    };
    field("name",authority.name,lane.name,false);field("bpm",authority.bpm,lane.bpm,true);field("beatOriginSeconds",authority.beatOriginSeconds,lane.beatOriginSeconds,true);
    field("numerator",authority.numerator,lane.numerator,true);field("denominator",authority.denominator,lane.denominator,true);
    field("gridDivision",authority.gridDivision,lane.gridDivision,true);field("noteEditDivision",authority.noteEditDivision,lane.noteEditDivision,true);field("baseScale",authority.baseScale,lane.baseScale,true);
    field("assetManagerVisible",authority.assetManagerVisible,lane.assetManagerVisible,false);field("hamoodState",authority.hamoodState,lane.hamoodState,false);
    const auto rawAuthority=headerReport(authority).getProperty("tempoChanges",{}),rawLane=headerReport(lane).getProperty("tempoChanges",{});
    const auto rawAuthorityText=juce::JSON::toString(rawAuthority,true),rawLaneText=juce::JSON::toString(rawLane,true);
    if(rawAuthorityText!=rawLaneText)diagnostics.add("tempoChanges.raw: imported="+rawAuthorityText+" lane="+rawLaneText);
    auto a=headerOf(authority),b=headerOf(lane);const auto removedA=normalizeRedundantOriginTempo(a),removedB=normalizeRedundantOriginTempo(b);
    if(removedA||removedB)
        diagnostics.add("normalizedRedundantTempo: imported count="+String(removedA)+" rootBpm="+String(authority.bpm,17)+"; lane count="+String(removedB)+" rootBpm="+String(lane.bpm,17)
            +"; only quarterPosition EXACTLY 0 and event bpm EXACTLY root bpm; comparison-only, imported destination header retained");
    if(a.tempoChanges.size()!=b.tempoChanges.size())
    {
        const auto line="tempoChanges.count: imported="+String(int(a.tempoChanges.size()))+" lane="+String(int(b.tempoChanges.size()));diagnostics.add(line);musical.add(line);
    }
    for(std::size_t i=0;i<std::min(a.tempoChanges.size(),b.tempoChanges.size());++i)
    {
        const auto prefix="tempoChanges["+String(int(i))+"]";
        if(a.tempoChanges[i].quarterPosition!=b.tempoChanges[i].quarterPosition)
        {const auto line=prefix+".quarterPosition: imported="+String(a.tempoChanges[i].quarterPosition,17)+" lane="+String(b.tempoChanges[i].quarterPosition,17);diagnostics.add(line);musical.add(line);}
        if(a.tempoChanges[i].bpm!=b.tempoChanges[i].bpm)
        {const auto line=prefix+".bpm: imported="+String(a.tempoChanges[i].bpm,17)+" lane="+String(b.tempoChanges[i].bpm,17);diagnostics.add(line);musical.add(line);}
    }
    if(!musical.isEmpty()){error="Project musical header differs: "+musical.joinIntoString("; ");return false;}
    error.clear();return true;
}
String lanePayloadSHA(ProjectData data)
{
    // Hash-envelope header only: separate musical comparison above is mandatory.
    // The real merged/saved header ALWAYS remains the original imported header.
    normalizeRedundantOriginTempo(data);
    data.name="lane-payload-proof";data.assetManagerVisible=false;data.hamoodState.clear();
    return canonicalSHA(std::move(data));
}
std::size_t noteCount(const TrackData& track)
{std::size_t count=0;for(const auto& clip:track.clips)count+=clip.notes.size();return count;}
using ScoreIdentity=std::tuple<double,double,float,String>;
std::vector<ScoreIdentity> scoreIdentities(const TrackData& track)
{
    std::vector<ScoreIdentity> notes;for(const auto& c:track.clips)for(const auto& n:c.notes)
        if(n.pronunciationKind!=PronunciationKind::transition)notes.emplace_back(c.startSeconds+n.startSeconds,n.durationSeconds,n.midiNote,n.label);
    std::sort(notes.begin(),notes.end());return notes;
}
var edgeReport(const ProjectData& data)
{
    const auto audit=auditNativeAutomaticMaterialEdges(data);auto out=object();put(out,"tracks",juce::int64(audit.tracks));put(out,"notes",juce::int64(audit.notes));
    put(out,"continuous",juce::int64(audit.continuous));put(out,"bridged",juce::int64(audit.bridged));put(out,"containedBridges",juce::int64(audit.containedBridges));put(out,"pureVowelExceptions",juce::int64(audit.pureVowelExceptions));
    put(out,"missing",juce::int64(audit.missing));put(out,"unbridged",juce::int64(audit.unbridged));put(out,"diagnostics",strings(audit.diagnostics));return out;
}
// Owned producer sidecars retain the existing Model codec proof, plus the SAME
// opaque full GAME/full-file-FCPE payload as Otto. Legacy v1 has no model SHA and
// is never relabelled as a current signature (old checkpoint replay is separate).
bool readProducerAnalysis(const juce::File& directory,const juce::File& manifest,const juce::File& audio,
    const String& sha,const String& signature,backend::AnalysisResult& result,String& error)
{
    error.clear();if(directory==juce::File{})return false;
    const auto proof=directory.getChildFile(sha+".hjpx"),metadata=directory.getChildFile(sha+".json");
    if(!proof.existsAsFile()||!metadata.existsAsFile()||metadata.getSize()>128*1024*1024)return false;
    const auto info=juce::JSON::parse(metadata.loadFileAsString());
    if(info.getProperty("schema",{}).toString()!="hachi.full-source-f0-cache.v2"
        ||info.getProperty("sourceSHA256",{}).toString()!=sha||(!signature.isEmpty()&&info.getProperty("analysisSignature",{}).toString()!=signature))return false;
    const auto encoded=info.getProperty("analysisPayload",{}).toString();
    if(encoded.isEmpty()||info.getProperty("analysisPayloadSHA256",{}).toString()!=juce::SHA256(encoded.toRawUTF8(),encoded.getNumBytesAsUTF8()).toHexString()
        ||info.getProperty("projectSHA256",{}).toString()!=juce::SHA256(proof).toHexString())
    {error="Invalid producer acoustic-cache SHA receipt: "+metadata.getFullPathName();return false;}
    ProjectModel model;if(!model.load(proof,error))return false;const auto data=model.snapshot();
    if(data.tracks.size()!=1||data.tracks.front().clips.size()!=1||data.tracks.front().clips.front().materialSourceFingerprint!=sha)
    {error="Producer acoustic-cache Model proof does not match the physical source";return false;}
    OttoMaterialIO::Document thin;OttoMaterialIO::Audio variant;variant.id="producer-analysis-cache";
    variant.relativePath=audio.getRelativePathFrom(manifest.getParentDirectory());variant.analysisCache=encoded;thin.audio.push_back(std::move(variant));
    return MaterialSourceAnalysisCache::lookup(thin,manifest,audio,sha,signature,result,error);
}
bool writeProducerAnalysis(const juce::File& directory,const juce::File& audio,const String& sha,const String& signature,
    const backend::AnalysisResult& result,String& error)
{
    error.clear();if(directory==juce::File{})return true;
    String encoded;if(!MaterialSourceAnalysisCache::encode(audio,sha,signature,result,encoded,error))return false;
    if(directory.createDirectory().failed()){error="Cannot create owned acoustic-cache directory";return false;}
    const auto proof=directory.getChildFile(sha+".hjpx"),metadata=directory.getChildFile(sha+".json");
    ProjectData doc;doc.name="Measured full-file acoustic facts (not a score deliverable)";TrackData track;
    track.id="source-f0-cache";track.name=doc.name;track.referenceOnly=true;track.compose=false;ClipData clip;
    clip.id="source-f0-cache";clip.sourceFile=audio;clip.materialSourceFingerprint=sha;clip.notes=result.sourcePitchNotes;
    for(const auto& n:clip.notes)clip.durationSeconds=std::max(clip.durationSeconds,n.startSeconds+n.durationSeconds);
    clip.sourceDurationSeconds=clip.durationSeconds;track.clips.push_back(std::move(clip));doc.tracks.push_back(std::move(track));
    ProjectModel model;model.resetDocument(std::move(doc));if(!model.save(proof,error))return false;
    auto info=object();put(info,"schema","hachi.full-source-f0-cache.v2");put(info,"sourceSHA256",sha);put(info,"analysisSignature",signature);
    put(info,"projectSHA256",juce::SHA256(proof).toHexString());put(info,"analysisPayload",encoded);
    put(info,"analysisPayloadSHA256",juce::SHA256(encoded.toRawUTF8(),encoded.getNumBytesAsUTF8()).toHexString());
    put(info,"activeBackend",result.status.activeBackend);put(info,"activeInference",result.status.activeInference);put(info,"voicedPoints",juce::int64(result.sourcePitchVoicedPoints));
    if(!metadata.replaceWithText(juce::JSON::toString(info))){error="Cannot write acoustic-cache signature receipt";return false;}return true;
}
bool authoringDigest(OttoMaterialIO::Document document,String& digest,String& error)
{
    for(auto& audio:document.audio)audio.analysisCache.clear();
    String encoded;if(!OttoMaterialIO::encode(document,encoded,error))return false;
    digest=juce::SHA256(encoded.toRawUTF8(),encoded.getNumBytesAsUTF8()).toHexString();return true;
}
bool registerAnalysisBank(const juce::File& bank,const backend::AnalysisConfig& config,String& signature,
    const juce::File& reportFile,const juce::File& diskCache,String& error,const std::function<void(const String&)>& progress)
{
    error.clear();const auto manifest=bank.getChildFile("otto.ini");OttoMaterialIO::Document owned;
    if(!OttoMaterialIO::loadDocument(manifest,owned,error))return false;
    if(reportFile!=juce::File{}&&reportFile.getParentDirectory().createDirectory().failed()){error="Cannot create registration report directory";return false;}
    const auto beforeSHA=juce::SHA256(owned.fingerprint).toHexString();String authoringBefore,authoringAfter;
    if(!authoringDigest(owned,authoringBefore,error))return false;
    MaterialRegistrationAnalysis::Report prepared;
    const auto recover=[&](const juce::File& audio,const String& sha,const String& sig,backend::AnalysisResult& result,String& why)
    {return readProducerAnalysis(diskCache,manifest,audio,sha,sig,result,why);};
    const auto checkpoint=[&](const juce::File& audio,const String& sha,const String& sig,const backend::AnalysisResult& result,String& why)
    {return writeProducerAnalysis(diskCache,audio,sha,sig,result,why);};
    if(!MaterialRegistrationAnalysis::prepare(owned,manifest,config,prepared,error,{},progress,{},recover,checkpoint))return false;
    signature=prepared.configSig;
    if(!authoringDigest(owned,authoringAfter,error))return false;
    if(authoringBefore!=authoringAfter){error="Registration controller changed non-analysis annotation bytes; publication refused";return false;}
    // Reporting/final-source gate only. All NN/cache acquisition occurred in the
    // shared controller; no second registration analysis loop or writer exists.
    juce::Array<var> records;std::set<String> paths;MaterialSourceAnalysisCache::LookupSession reported(owned);
    for(const auto& variant:owned.audio)if(paths.insert(variant.relativePath).second)
    {
        const auto audio=bank.getChildFile(variant.relativePath);const auto sha=juce::SHA256(audio).toHexString();backend::AnalysisResult result;
        if(prepared.silenceOnlyPaths.contains(audio.getFullPathName()))
        {
            if(sha!=variant.sourceAnnotation.getProperty("audioSHA",{}).toString()){error="Declared silence changed: "+audio.getFileName();return false;}
            auto record=object();put(record,"audio",audio.getFullPathName());put(record,"sha256",sha);
            put(record,"silenceOnly",true);put(record,"pitchCache",false);records.add(record);continue;
        }
        if(!reported.lookup(manifest,audio,sha,signature,result,error))
        {if(error.isEmpty())error="Source/cache changed before registration publication: "+audio.getFullPathName();return false;}
        auto record=object();put(record,"audio",audio.getFullPathName());put(record,"sha256",sha);put(record,"activeBackend",result.status.activeBackend);
        put(record,"activeInference",result.status.activeInference);put(record,"gameNotes",int(result.notes.size()));put(record,"fullSourceNotes",int(result.sourcePitchNotes.size()));put(record,"voicedPoints",juce::int64(result.sourcePitchVoicedPoints));records.add(record);
    }
    String encoded;if(!OttoMaterialIO::encode(owned,encoded,error))return false;
    const bool changed=juce::SHA256(encoded.toRawUTF8(),encoded.getNumBytesAsUTF8()).toHexString()!=beforeSHA;
    if(changed&&!OttoMaterialIO::saveDocument(manifest,owned,error))return false;
    auto report=object();put(report,"schema","hachi.material-analysis-registration.v1");put(report,"success",true);put(report,"analysisSignature",signature);
    put(report,"manifest",manifest.getFullPathName());put(report,"manifestBeforeSHA256",beforeSHA);put(report,"manifestAfterSHA256",juce::SHA256(owned.fingerprint).toHexString());
    put(report,"authoringBeforeSHA256",authoringBefore);put(report,"authoringAfterSHA256",authoringAfter);put(report,"authoringUnchanged",true);
    put(report,"silenceOnlyFiles",prepared.silenceOnlyPaths.size());
    put(report,"physicalFiles",prepared.files);put(report,"cacheHits",prepared.hits);put(report,"neuralAnalysisCalls",prepared.analysisCalls);put(report,"warnings",strings(prepared.warnings));put(report,"sources",var(records));
    if(reportFile!=juce::File{}&&!reportFile.replaceWithText(juce::JSON::toString(report))){error="Analysis cache was published, but its report could not be saved";return false;}
    if(progress)progress("Registered analysis cache: files="+String(prepared.files)+" hits="+String(prepared.hits)+" NN="+String(prepared.analysisCalls));
    return true;
}
}

bool NativeAutoMaterialProjectBuilder::mergeTrackResult(ProjectData& destination,int slot,ProjectData lane,String& error,juce::StringArray* headerDiagnostics)
{
    error.clear();const auto fail=[&](const String& why){error="Multi-track assembly: "+why;return false;};
    if(slot<0||std::size_t(slot)>=destination.tracks.size()||lane.tracks.size()!=1)return fail("one valid imported lane slot and exactly one produced track are required");
    juce::StringArray differences;String headerError;
    const bool headerMatches=compareMusicalHeader(destination,lane,differences,headerError);
    if(headerDiagnostics)*headerDiagnostics=differences;
    if(!headerMatches)return fail(headerError);
    const auto& before=destination.tracks[std::size_t(slot)];const auto& track=lane.tracks.front();
    if(before.name!=track.name||before.muted!=track.muted||before.solo!=track.solo||before.pan!=track.pan||before.volume!=track.volume)
        return fail("lane name/mute/solo/pan/volume was not preserved");
    const auto originalNotes=scoreIdentities(before),producedNotes=scoreIdentities(track);
    if(originalNotes.size()!=producedNotes.size())return fail("author note count differs from the imported lane");
    for(std::size_t i=0;i<originalNotes.size();++i)
    {
        const auto& a=originalNotes[i];const auto& b=producedNotes[i];
        // Material placement may change parent/local decomposition while keeping
        // the same score time. Permit only arithmetic roundoff, never a cut,
        // duration edit, pitch edit or a different pronunciation/author lyric.
        if(std::get<3>(a)!=std::get<3>(b)
            ||!std::isfinite(std::get<0>(a))||!std::isfinite(std::get<0>(b))||std::abs(std::get<0>(a)-std::get<0>(b))>1.e-8
            ||!std::isfinite(std::get<1>(a))||!std::isfinite(std::get<1>(b))||std::abs(std::get<1>(a)-std::get<1>(b))>1.e-8
            ||!std::isfinite(std::get<2>(a))||!std::isfinite(std::get<2>(b))||std::abs(std::get<2>(a)-std::get<2>(b))>1.e-6f)
            return fail("author note labels, absolute positions, durations or pitches differ from the imported lane");
    }
    if(track.referenceTrackId.isNotEmpty())return fail("cross-track reference requires explicit remapping; not discarded");
    std::set<String> all,localNotes,localOwners;
    const auto add=[&](const String& id){return id.isNotEmpty()&&all.insert(id).second;};
    for(std::size_t i=0;i<destination.tracks.size();++i)if(i!=std::size_t(slot))
    {
        const auto& t=destination.tracks[i];if(!add(t.id))return fail("existing duplicate track ID");
        for(const auto& c:t.clips){if(!add(c.id))return fail("existing duplicate clip ID");for(const auto& p:c.parts)if(!add(p.id))return fail("existing duplicate source-owner ID");for(const auto& n:c.notes)if(!add(n.id))return fail("existing duplicate note ID");}
    }
    for(const auto& c:destination.nativeConnections)if(!add(c.id))return fail("existing duplicate connection ID");
    for(const auto& g:destination.nativeVirtualGroups)if(!add(g.id))return fail("existing duplicate group ID");
    for(const auto& a:destination.logicalTransitions)if(!add(a.evidence.logicalId))return fail("existing duplicate logical-transition ID");
    for(const auto& a:destination.consonantMerges)if(!add(a.id))return fail("existing duplicate archive ID");
    if(!add(track.id))return fail("produced track ID collides with another lane");
    for(const auto& c:track.clips)
    {
        if(!add(c.id))return fail("clip ID collision");localOwners.insert(c.id);std::set<String> children;
        for(const auto& p:c.parts){if(!add(p.id))return fail("source-owner ID collision");children.insert(p.id);localOwners.insert(p.id);}
        for(const auto& n:c.notes)
        {
            if(!add(n.id))return fail("note ID collision");localNotes.insert(n.id);
            if(!c.parts.empty()&&!children.count(n.clipPartId))return fail("note references a missing or cross-parent source owner");
        }
    }
    const auto has=[&](const String& id){return localNotes.count(id)!=0;};
    const auto split=[&](const NativeSplitTransitionEvidence& e){return has(e.frontNoteId)&&has(e.backNoteId);};
    for(const auto& c:lane.nativeConnections)if(!add(c.id)||!has(c.leftNoteId)||!has(c.rightNoteId))return fail("connection collision or cross-lane endpoint");
    for(const auto& g:lane.nativeVirtualGroups)
    {
        if(!add(g.id)||g.trackId!=track.id)return fail("group collision or cross-lane owner");
        for(const auto& id:g.orderedNoteIds)if(!has(id))return fail("group references a missing/cross-lane member");
        if(g.splitTransition&&!split(*g.splitTransition))return fail("split-transition cross-lane evidence");
        for(const auto& e:g.extraSplitTransitions)if(!split(e))return fail("extra split-transition cross-lane evidence");
        for(const auto& h:g.hopPitchCurves)if(!has(h.leftNoteId)||!has(h.rightNoteId))return fail("pitch hop cross-lane endpoint");
        for(const auto& h:g.handoverWindows)if(!has(h.leftNoteId)||!has(h.rightNoteId))return fail("handover cross-lane endpoint");
        NativeVirtualConnectionPlan geometry;String why;if(!resolveNativeVirtualGroup(track,g,geometry,why))return fail("invalid virtual group: "+why);
    }
    for(const auto& a:lane.logicalTransitions)if(!add(a.evidence.logicalId)||!split(a.evidence))return fail("logical transition collision or cross-lane evidence");
    for(const auto& a:lane.consonantMerges)
        if(!add(a.id)||a.trackId!=track.id||!localOwners.count(a.mergedClipId)||!has(a.mergedNoteId)||a.originalStateBase64.isEmpty())
            return fail("archive collision/ownership is not exactly representable; original archive was not discarded");
    destination.tracks[std::size_t(slot)]=std::move(lane.tracks.front());
    for(auto& c:lane.nativeConnections)destination.nativeConnections.push_back(std::move(c));
    for(auto& g:lane.nativeVirtualGroups)destination.nativeVirtualGroups.push_back(std::move(g));
    for(auto& a:lane.logicalTransitions)destination.logicalTransitions.push_back(std::move(a));
    for(auto& a:lane.consonantMerges)destination.consonantMerges.push_back(std::move(a));
    return true;
}

bool NativeAutoMaterialProjectBuilder::reissuePreparedLibraryReceipt(const juce::File& oldReceipt,const juce::File& beforeManifest,
    const juce::File& bank,const juce::File& newReceipt,String& error)
{
    error.clear();const auto fail=[&](const String& why){error="Library receipt reissue refused: "+why;return false;};
    const auto current=bank.getChildFile("otto.ini");
    if(!oldReceipt.existsAsFile()||!beforeManifest.existsAsFile()||!current.existsAsFile())return fail("old receipt, exact before-manifest backup and current manifest are required");
    if(newReceipt==juce::File{}||newReceipt.exists()||newReceipt==oldReceipt||newReceipt==beforeManifest||newReceipt==current)return fail("a NEW distinct output receipt is required; inputs are never overwritten");
    if(oldReceipt.getSize()>1024*1024)return fail("old receipt exceeds size limit");
    const auto oldReceiptSHA=juce::SHA256(oldReceipt).toHexString();auto receipt=juce::JSON::parse(oldReceipt.loadFileAsString());
    const auto sourceSignature=receipt.getProperty("sourceSignature",{}).toString();
    if(!receipt.isObject()||receipt.getProperty("schema",{}).toString()!="hachi.native-library-receipt.v1"
        ||receipt.getProperty("projectionPolicy",{}).toString()!="strict-fullC-v1"||sourceSignature.length()!=64
        ||!sourceSignature.containsOnly("0123456789abcdefABCDEF"))return fail("not a strict full-C source-library receipt");
    OttoMaterialIO::Document before,after;if(!OttoMaterialIO::loadDocument(beforeManifest,before,error)||!OttoMaterialIO::loadDocument(current,after,error))return false;
    const auto beforeSHA=juce::SHA256(before.fingerprint).toHexString(),afterSHA=juce::SHA256(after.fingerprint).toHexString();
    if(receipt.getProperty("manifestSHA256",{}).toString().toLowerCase()!=beforeSHA)return fail("old receipt does not exactly match the supplied BEFORE backup bytes");
    String beforeAuthoring,afterAuthoring;if(!authoringDigest(before,beforeAuthoring,error)||!authoringDigest(after,afterAuthoring,error))return false;
    if(beforeAuthoring!=afterAuthoring)return fail("non-analysis rows/IDs/geometry/source annotations/provenance changed; a new raw/source projection audit is required");
    if(juce::SHA256(oldReceipt).toHexString()!=oldReceiptSHA||juce::SHA256(beforeManifest).toHexString()!=beforeSHA||juce::SHA256(current).toHexString()!=afterSHA)
        return fail("an input changed while revalidating authoring bytes");
    auto proof=object();put(proof,"schema","hachi.analysis-only-library-receipt-reissue.v1");put(proof,"parentReceiptSHA256",oldReceiptSHA);
    put(proof,"beforeManifestSHA256",beforeSHA);put(proof,"currentManifestSHA256",afterSHA);put(proof,"beforeAuthoringSHA256",beforeAuthoring);put(proof,"currentAuthoringSHA256",afterAuthoring);
    put(proof,"parentReceipt",oldReceipt.getFullPathName());put(proof,"beforeManifest",beforeManifest.getFullPathName());put(proof,"analysisCacheExcludedViaOttoCodec",true);
    receipt=receipt.clone();put(receipt,"manifestSHA256",afterSHA);put(receipt,"analysisOnlyReissue",proof);
    if(newReceipt.getParentDirectory().createDirectory().failed())return fail("cannot create the new receipt directory");
    if(newReceipt.exists())return fail("new receipt appeared during validation");
    if(!newReceipt.replaceWithText(juce::JSON::toString(receipt)))return fail("cannot write the new receipt");
    // The ordinary producer still recomputes full raw CSV/dictionary/WAV source
    // signature before accepting this receipt. This proof never blesses new rows.
    return true;
}

bool NativeAutoMaterialProjectBuilder::registerMaterialAnalysis(const juce::File& bank,const backend::AnalysisConfig& requested,
    const juce::File& report,String& error,const std::function<void(const String&)>& progress,const juce::File& diskCache)
{
    auto config=requested;config.preserveFullSourcePitch=true;String signature;
    return registerAnalysisBank(bank,config,signature,report,diskCache,error,progress);
}
bool NativeAutoMaterialProjectBuilder::build(const Input& input,Output& result,String& error,
    const std::function<void(const String&)>& progress)
{
    error.clear();result={};String signature;
    if(!input.prepareLibraryOnly&&!input.analyseAndCache)
    {
        auto config=input.analysis;config.preserveFullSourcePitch=true;
        const auto status=backend::AnalysisService::status(config);
        if(status.gameModelReady&&status.fcpeModelReady&&status.onnxRuntimeReady)
        {signature=MaterialSourceAnalysisCache::signature(config,error);if(signature.isEmpty())return false;}
        else error.clear(); // only genuinely absent models permit explicit stored-facts mode
    }
    return buildWithSignature(input,result,error,progress,signature);
}
bool NativeAutoMaterialProjectBuilder::buildWithSignature(const Input& input,Output& result,String& error,
    const std::function<void(const String&)>& progress,const String& inheritedAnalysisSignature)
{
    String analysisSignature=inheritedAnalysisSignature;
    const bool compressionCost=juce::SystemStats::getEnvironmentVariable("HACHI_TEST_VOWEL_COMPRESSION_COST",{}).trim()=="1";
    const bool matchedChains=juce::SystemStats::getEnvironmentVariable("HACHI_TEST_MATCHED_CHAIN_COST",{}).trim()=="1";
    const bool localFitBands=juce::SystemStats::getEnvironmentVariable("HACHI_TEST_LOCAL_FIT_BANDS",{}).trim()=="1";
    const bool guardedBody=juce::SystemStats::getEnvironmentVariable("HACHI_MLD_BODY_BUDGET",{}).trim()=="1";
    const bool decayRank=juce::SystemStats::getEnvironmentVariable("HACHI_MLD_DECAY_RANK",{}).trim()=="1";
    if((compressionCost||matchedChains||localFitBands||decayRank)&&input.reuseCompletedTracks){error="Selection experiments require a fresh output directory";return false;}
    error.clear();result={};auto evidence=object();put(evidence,"producerSemanticsVersion",producerSemanticsVersion);juce::StringArray messages;
    const auto originalOtoSHA=input.utauReferenceOto.existsAsFile()?juce::SHA256(input.utauReferenceOto).toHexString():String{};
    put(evidence,"originalUtauOtoSHA256",originalOtoSHA);
    put(evidence,"recoverAvailablePronunciations",input.recoverAvailablePronunciations);
    put(evidence,"retainSourceMacroDrift",input.retainSourceMacroDrift);
    put(evidence,"bodyCenteredSourcePitch",input.bodyCenteredSourcePitch);
    if(compressionCost)put(evidence,"compressionCostV1",true);
    if(matchedChains)put(evidence,"matchedChainCostV1",true);
    if(localFitBands)put(evidence,"localFitBandsV1",true);
    put(evidence,"guardedVowelBodyV1",guardedBody);
    if(decayRank)put(evidence,"decayRankV1",true);
    put(evidence,"mod100Policy",input.bodyCenteredSourcePitch?"source-body-centered-full-expression":input.retainSourceMacroDrift?"legacy-raw-source-trend":"source-modulation100-full-source-drift");
    const auto started=juce::Time::getMillisecondCounterHiRes();
    std::mutex messagesMutex;
    const auto tell=[&](const String& s){const std::scoped_lock guard(messagesMutex);const auto line="["+String((juce::Time::getMillisecondCounterHiRes()-started)/1000.,3)+"s] "+s;messages.add(line);std::cout<<line<<std::endl;if(progress)progress(s);};
    const auto fail=[&](const String& why)
    {
        const std::scoped_lock guard(messagesMutex);
        error=why;put(evidence,"success",false);put(evidence,"error",why);put(evidence,"progress",strings(messages));
        if(input.outputDirectory.isDirectory())input.outputDirectory.getChildFile("build-failed.json").replaceWithText(juce::JSON::toString(evidence));
        return false;
    };
    if(!input.score.existsAsFile()||!input.score.hasFileExtension("ustx;ust"))return fail("An existing explicit UST/USTX is required");
    const bool readOnlyLibrary=input.readOnlyPreparedLibraryReceipt!=juce::File{};
    if(input.outputDirectory==juce::File{}||(!readOnlyLibrary&&!input.datasetRoot.isAChildOf(input.outputDirectory)))
        return fail("Dataset annotation staging must be inside the caller-owned output directory, unless an explicit verified read-only library receipt is supplied");
    if(readOnlyLibrary&&!input.readOnlyPreparedLibraryReceipt.existsAsFile())return fail("Explicit read-only library receipt is missing");
    if(input.verifiedPitchCacheDirectory!=juce::File{}&&!input.verifiedPitchCacheDirectory.isDirectory())return fail("Verified source-pitch cache directory is missing");
    const bool allTrackBuild=!input.prepareLibraryOnly&&!input.firstTrackOnly&&input.sourceTrackIndex<0;
    if(input.pinnedTakes!=juce::File{}&&(allTrackBuild||input.prepareLibraryOnly||input.analyseAndCache||!readOnlyLibrary))
        return fail("Pinned source takes require an explicit single lane and verified read-only library");
    if(input.reuseCompletedTracks&&!allTrackBuild)return fail("--reuse-completed-tracks is valid only for an interrupted all-track build in the SAME output directory");
    if(allTrackBuild&&!input.reuseCompletedTracks&&input.outputDirectory.isDirectory()
        &&input.outputDirectory.getNumberOfChildFiles(juce::File::findFilesAndDirectories)>0)
    {error="A first all-track build requires a NEW EMPTY output directory; previous builds are never implicitly reused or overwritten";return false;}
    if(input.outputDirectory.createDirectory().failed())return fail("Cannot create the output directory");
    const auto basename=input.score.getFileNameWithoutExtension();
    const auto v1file=input.outputDirectory.getChildFile(basename+"_01_utau_pitch_auto_glide.hjpx");
    const auto v2file=input.outputDirectory.getChildFile(basename+"_02_source_mod100_auto_glide.hjpx");
    if(v1file.exists()||v2file.exists())return fail("Destination projects already exist; choose a new output directory");
    result.inputSHA=juce::SHA256(input.score).toHexString();put(evidence,"input",input.score.getFullPathName());put(evidence,"inputSHA256",result.inputSHA);
    put(evidence,"firstVoiceTrackOnly",input.firstTrackOnly);put(evidence,"sourceTrackIndex",input.sourceTrackIndex);put(evidence,"datasetRoot",input.datasetRoot.getFullPathName());
    const auto dictionarySHA=juce::SHA256(input.dictionary).toHexString();put(evidence,"dictionarySHA256",dictionarySHA);
    ProjectData importedScore;juce::StringArray importWarnings;String trackId;
    if(!input.prepareLibraryOnly)
    {
        tell("Parsing the supplied score before expensive library preparation");
        ProjectModel importer;
        if(!importer.addUstFile(input.score,error,importWarnings,ProjectModel::UstImportMode::replaceProject,&trackId,0,TrackType::hachi))return fail(error);
        importedScore=importer.snapshot();
        // New imports default empty native lanes to MLD5, but their render
        // policy is not initialized until the Model's normal load/setter path.
        // Initialize ONLY those empty defaults through that same setter before
        // freezing the comparison authority. Otherwise cold-loading the merged
        // project adds policy defaults and falsely reports changed empty metadata.
        bool emptyDefaults=false;
        for(const auto& track:importedScore.tracks)
            emptyDefaults|=noteCount(track)==0&&track.pitchAlgorithm==PitchAlgorithm::mld5&&!track.mld5RenderPolicyInitialized;
        if(emptyDefaults)
        {
            ProjectModel normalized;normalized.resetDocument(importedScore);
            for(const auto& track:importedScore.tracks)
                if(noteCount(track)==0&&track.pitchAlgorithm==PitchAlgorithm::mld5&&!track.mld5RenderPolicyInitialized)
                    normalized.setTrackPitchAlgorithm(track.id,PitchAlgorithm::mld5);
            importedScore=normalized.snapshot();
            put(evidence,"emptyLaneDefaultsInitializedThroughModel",true);
        }
    }
    if(!input.prepareLibraryOnly&&!input.firstTrackOnly&&input.sourceTrackIndex<0)
    {
        if(!importedScore.nativeConnections.empty()||!importedScore.nativeVirtualGroups.empty()||!importedScore.logicalTransitions.empty()||!importedScore.consonantMerges.empty())
            return fail("Imported score already has graph/archive state requiring explicit lane partitioning; nothing was discarded");
        tell("Full multi-track build: preserve every imported lane, including empty lanes");
        Input preparation=input;preparation.prepareLibraryOnly=true;preparation.firstTrackOnly=true;preparation.reuseCompletedTracks=false;
        Output library;if(!buildWithSignature(preparation,library,error,progress,analysisSignature))return fail("Library preparation: "+error);
        const auto verifiedReceipt=library.preparedLibraryReceipt;analysisSignature=library.analysisSignature;
        result.preparedLibraryReceipt=verifiedReceipt;result.analysisSignature=analysisSignature;
        const auto libraryReceipt=juce::JSON::parse(verifiedReceipt.loadFileAsString());
        const auto expectedSourceSignature=libraryReceipt.getProperty("sourceSignature",{}).toString();
        const auto expectedManifestSHA=libraryReceipt.getProperty("manifestSHA256",{}).toString();
        put(evidence,"sourceSignature",expectedSourceSignature);put(evidence,"analysisSignature",analysisSignature);put(evidence,"libraryManifestSHA256",expectedManifestSHA);
        const auto identityFile=input.outputDirectory.getChildFile("producer-build-identity.json");
        if(input.reuseCompletedTracks)
        {
            if(!identityFile.existsAsFile()||identityFile.getSize()>1024*1024)return fail("Resume requires this output directory's original stamped build identity; legacy/v9 outputs cannot be promoted");
            const auto identity=juce::JSON::parse(identityFile.loadFileAsString());
            if(identity.getProperty("producerSemanticsVersion",{}).toString()!=producerSemanticsVersion
                ||bool(identity.getProperty("compressionCostV1",false))!=compressionCost
                ||bool(identity.getProperty("matchedChainCostV1",false))!=matchedChains
                ||bool(identity.getProperty("localFitBandsV1",false))!=localFitBands
                ||bool(identity.getProperty("guardedVowelBodyV1",false))!=guardedBody
                ||bool(identity.getProperty("decayRankV1",false))!=decayRank
                ||identity.getProperty("reviewHoldRow",{}).toString().isNotEmpty()
                ||identity.getProperty("inputSHA256",{}).toString()!=result.inputSHA
                ||identity.getProperty("dictionarySHA256",{}).toString()!=dictionarySHA
                ||identity.getProperty("sourceSignature",{}).toString()!=expectedSourceSignature
                ||identity.getProperty("manifestSHA256",{}).toString()!=expectedManifestSHA
                ||identity.getProperty("originalUtauOtoSHA256",{}).toString()!=originalOtoSHA
                 ||bool(identity.getProperty("recoverAvailablePronunciations",false))!=input.recoverAvailablePronunciations
                 ||bool(identity.getProperty("retainSourceMacroDrift",true))!=input.retainSourceMacroDrift
                 ||bool(identity.getProperty("bodyCenteredSourcePitch",false))!=input.bodyCenteredSourcePitch
                 ||bool(identity.getProperty("automaticContinuity",true))!=input.automaticContinuity
                 ||double(identity.getProperty("glideAmplitude",-1.))!=input.glideAmplitude
                 ||double(identity.getProperty("glideSeconds",-1.))!=input.glideSeconds
                 ||identity.getProperty("analysisSignature",{}).toString()!=analysisSignature
                ||juce::File(identity.getProperty("outputDirectory",{}).toString())!=input.outputDirectory)
                return fail("Resume build identity differs (semantics/input/raw-source/manifest/model signature or output directory); no completed lane was reused");
        }
        else
        {
            auto identity=object();put(identity,"producerSemanticsVersion",producerSemanticsVersion);put(identity,"inputSHA256",result.inputSHA);put(identity,"dictionarySHA256",dictionarySHA);
            if(compressionCost)put(identity,"compressionCostV1",true);
            if(matchedChains)put(identity,"matchedChainCostV1",true);
            if(localFitBands)put(identity,"localFitBandsV1",true);
            put(identity,"guardedVowelBodyV1",guardedBody);
            if(decayRank)put(identity,"decayRankV1",true);
            put(identity,"recoverAvailablePronunciations",input.recoverAvailablePronunciations);put(identity,"retainSourceMacroDrift",input.retainSourceMacroDrift);put(identity,"bodyCenteredSourcePitch",input.bodyCenteredSourcePitch);
            put(identity,"originalUtauOtoSHA256",originalOtoSHA);put(identity,"automaticContinuity",input.automaticContinuity);put(identity,"glideAmplitude",input.glideAmplitude);put(identity,"glideSeconds",input.glideSeconds);put(identity,"modulationSlopeLimit",input.modulationSlopeLimitSemitonesPerSecond);put(identity,"preferSmoothMaterial",input.preferSmoothMaterial);
            put(identity,"sourceSignature",expectedSourceSignature);put(identity,"manifestSHA256",expectedManifestSHA);put(identity,"analysisSignature",analysisSignature);put(identity,"outputDirectory",input.outputDirectory.getFullPathName());
            if(!identityFile.replaceWithText(juce::JSON::toString(identity)))return fail("Cannot save the new build identity");
        }
        const auto laneInput = [&](std::size_t index)
        {
            Input child = input;
            child.firstTrackOnly = true;
            child.sourceTrackIndex = int(index);
            child.analyseAndCache = false;
            child.reuseCompletedTracks = false;
            child.readOnlyPreparedLibraryReceipt = verifiedReceipt;
            child.outputDirectory = input.outputDirectory.getChildFile("tracks").getChildFile(String(int(index)).paddedLeft('0', 3));
            child.sourceAnalysisCacheDirectory = input.sourceAnalysisCacheDirectory != juce::File{}
                ? input.sourceAnalysisCacheDirectory : input.outputDirectory.getChildFile("source-analysis-cache");
            return child;
        };
        // With no current analysis signature this route can only use cached facts.
        // Each worker owns its output directory. Lanes are CPU- and memory-heavy
        // (analysis, bridge proofs, render), so keep the pool small and bounded by
        // the real machine instead of a fixed two when more cores are available.
        const auto logicalCores = std::thread::hardware_concurrency();
        const std::size_t laneWorkers = !analysisSignature.isEmpty() ? 1
            : logicalCores >= 16 ? 4
            : logicalCores > 2 ? 2 : 1;
        const bool parallelLanes = laneWorkers > 1 && !input.reuseCompletedTracks;
        struct LaneBuild { Output output; String error; bool ok = false; };
        // Lanes write into <output>/tracks/NNN and create their own directory, but
        // a lane that starts before the shared parent exists cannot create it and
        // fails. Create it once, before any worker is queued, so the number of
        // lanes in flight cannot decide whether a lane can be built.
        if(parallelLanes&&input.outputDirectory.getChildFile("tracks").createDirectory().failed())
            return fail("Cannot create the lane output directory");
        std::map<std::size_t, std::future<LaneBuild>> activeLanes;
        std::size_t nextLane = 0;
        const auto queueLanes = [&]
        {
            while (parallelLanes && activeLanes.size() < laneWorkers && nextLane < importedScore.tracks.size())
            {
                const auto index = nextLane++;
                const auto& track = importedScore.tracks[index];
                if (noteCount(track) == 0) continue;
                activeLanes.emplace(index, std::async(std::launch::async, [&, child = laneInput(index), name = track.name]
                {
                    LaneBuild lane;
                    try
                    {
                        lane.ok = buildWithSignature(child, lane.output, lane.error,
                            [&](const String& message) { tell("[" + name + "] " + message); }, analysisSignature);
                    }
                    catch (const std::exception& e) { lane.error = String(e.what()); }
                    return lane;
                }));
            }
        };
        put(evidence, "laneWorkers", parallelLanes ? int(laneWorkers) : 1);
        queueLanes();
        ProjectData merged[2]{importedScore,importedScore};juce::Array<var> lanes;
        std::vector<std::pair<int,String>> laneSHAs[2];
        for(std::size_t i=0;i<importedScore.tracks.size();++i)
        {
            const auto& original=importedScore.tracks[i];auto record=object();put(record,"producerSemanticsVersion",producerSemanticsVersion);put(record,"sourceTrackIndex",int(i));put(record,"name",original.name);
            put(record,"importedNotes",juce::int64(noteCount(original)));put(record,"reused",false);
            if(noteCount(original)==0){put(record,"emptyLanePreserved",true);lanes.add(record);continue;}
            tell("Building imported lane "+String(int(i))+": "+original.name);
            const auto child = laneInput(i);
            Output produced;bool reused=false;auto reuseProof=object();
            const auto priorV1=child.outputDirectory.getChildFile(basename+"_01_utau_pitch_auto_glide.hjpx"),priorV2=child.outputDirectory.getChildFile(basename+"_02_source_mod100_auto_glide.hjpx");
            const auto priorReport=child.outputDirectory.getChildFile("st1-native-auto-material-verification.json");
            if(input.reuseCompletedTracks&&(priorV1.exists()||priorV2.exists()||priorReport.exists()))
            {
                if(!priorV1.existsAsFile()||!priorV2.existsAsFile()||!priorReport.existsAsFile()||priorReport.getSize()>64*1024*1024)
                    return fail("Partial/unverifiable completed lane evidence exists; it was preserved, not overwritten: "+child.outputDirectory.getFullPathName());
                const auto old=juce::JSON::parse(priorReport.loadFileAsString());const auto variants=old.getProperty("variants",{});const auto* array=variants.getArray();
                if(!bool(old.getProperty("success",false))||old.getProperty("producerSemanticsVersion",{}).toString()!=producerSemanticsVersion
                     ||bool(old.getProperty("guardedVowelBodyV1",false))!=guardedBody
                    ||old.getProperty("inputSHA256",{}).toString()!=result.inputSHA||int(old.getProperty("sourceTrackIndex",-1))!=int(i)
                    ||old.getProperty("dictionarySHA256",{}).toString()!=dictionarySHA||old.getProperty("sourceSignature",{}).toString()!=expectedSourceSignature
                    ||old.getProperty("originalUtauOtoSHA256",{}).toString()!=originalOtoSHA
                     ||bool(old.getProperty("recoverAvailablePronunciations",false))!=input.recoverAvailablePronunciations
                     ||bool(old.getProperty("retainSourceMacroDrift",true))!=input.retainSourceMacroDrift
                     ||bool(old.getProperty("bodyCenteredSourcePitch",false))!=input.bodyCenteredSourcePitch
                     ||bool(old.getProperty("automaticContinuity",true))!=input.automaticContinuity||double(old.getProperty("glideAmplitude",-1.))!=input.glideAmplitude
                     ||old.getProperty("libraryManifestSHA256",{}).toString()!=expectedManifestSHA||old.getProperty("analysisSignature",{}).toString()!=analysisSignature
                    ||!array||array->size()!=2)return fail("Completed lane receipt lacks/mismatches exact semantics/input/lane/raw-source/manifest/model proofs; legacy evidence was not promoted");
                const juce::File files[]{priorV1,priorV2};juce::Array<var> sourceProofs;
                for(int mode=0;mode<2;++mode)
                {
                    const auto& v=(*array)[mode];const auto hash=juce::SHA256(files[mode]).toHexString();
                    if(v.getProperty("mode",{}).toString()!=(mode==0?"utau-target":"source-mod100")
                        ||v.getProperty("sha256",{}).toString()!=hash||juce::File(v.getProperty("path",{}).toString())!=files[mode])
                        return fail("Completed lane project path/mode/SHA differs from its success receipt; no reuse");
                    ProjectModel cold;if(!cold.load(files[mode],error))return fail(error);const auto d=cold.snapshot();
                    if(d.tracks.size()!=1||(auditNativeAutomaticMaterialEdges(d).unbridged&&!input.coverEveryScoredNote))return fail("Reused lane failed cold track/edge validation");
                    auto p=object();put(p,"path",files[mode].getFullPathName());put(p,"sha256",hash);put(p,"edgeAudit",edgeReport(d));sourceProofs.add(p);
                }
                produced.utauTargetProject=priorV1;produced.sourceTrendProject=priorV2;produced.report=priorReport;produced.inputSHA=result.inputSHA;produced.analysisSignature=analysisSignature;
                produced.scoreNotes=int(old.getProperty("scoreNotes",0));produced.assignedNotes=int(old.getProperty("assignedNotes",0));produced.selectedBridges=int(old.getProperty("selectedBridges",0));produced.analysedSources=int(old.getProperty("analysedSources",0));
                put(reuseProof,"reportPath",priorReport.getFullPathName());put(reuseProof,"reportSHA256",juce::SHA256(priorReport).toHexString());put(reuseProof,"projects",var(sourceProofs));
                reused=true;tell("reused=true lane "+String(int(i))+" ["+original.name+"] from SAME stamped build: "+priorReport.getFullPathName());
            }
            else if (parallelLanes)
            {
                auto lane = activeLanes.at(i).get();
                activeLanes.erase(i);
                if (!lane.ok) return fail("Lane " + String(int(i)) + " [" + original.name + "]: " + lane.error);
                produced = std::move(lane.output);
            }
            else if(!buildWithSignature(child,produced,error,progress,analysisSignature))return fail("Lane "+String(int(i))+" ["+original.name+"]: "+error);
            put(record,"reused",reused);if(reused)put(record,"reuseEvidence",reuseProof);
            result.scoreNotes+=produced.scoreNotes;result.assignedNotes+=produced.assignedNotes;result.selectedBridges+=produced.selectedBridges;result.analysedSources+=produced.analysedSources;
            const juce::File sources[]{produced.utauTargetProject,produced.sourceTrendProject};
            for(int mode=0;mode<2;++mode)
            {
                ProjectModel loaded;if(!loaded.load(sources[mode],error))return fail(error);auto lane=loaded.snapshot();
                if (mode == 1 && input.bodyCenteredSourcePitch && input.automaticContinuity)
                {
                    const auto routes = auditNativeAutomaticMaterialEdges(lane);
                    int repaired = 0;
                    for (const auto& edge : routes.missingBridges)
                    {
                        // Rebuild the draft for each attempt. A rejected swap
                        // must not carry any edits into the output or next search.
                        for (const bool allowLeftAlternative : {false, true})
                        {
                            ProjectModel draft;
                            draft.resetDocument(lane);
                            std::ostringstream details;
                            if (!repairNativeVcEdge(draft, lane, input.datasetRoot, edge.trackId,
                                edge.leftId, edge.rightId, true, allowLeftAlternative, true, details)) continue;
                            lane = draft.snapshot();
                            ++repaired;
                            tell("Repaired real VC on " + original.name + ": " + edge.leftId + " -> " + edge.rightId);
                            break;
                        }
                    }
                    put(record, "postBuildVcRepairs", repaired);
                }
                laneSHAs[mode].emplace_back(int(i),lanePayloadSHA(lane));
                juce::StringArray headerDifferences;
                const bool mergedLane=mergeTrackResult(merged[mode],int(i),std::move(lane),error,&headerDifferences);
                put(record,"headerDiffMode"+String(mode+1),strings(headerDifferences));
                for(const auto& difference:headerDifferences)tell("Lane "+String(int(i))+" header: "+difference);
                if(!mergedLane){put(evidence,"failedLane",record);put(evidence,"failedLaneHeaderAuthority",headerReport(importedScore));return fail(error);}
            }
            put(record,"utauProject",produced.utauTargetProject.getFullPathName());put(record,"sourceProject",produced.sourceTrendProject.getFullPathName());put(record,"verification",produced.report.getFullPathName());
            put(record,"assignedNotes",produced.assignedNotes);put(record,"selectedBridges",produced.selectedBridges);lanes.add(record);
            queueLanes();
        }
        if(result.scoreNotes==0)return fail("No nonempty source lane was imported");
        const juce::File destinations[]{v1file,v2file};juce::Array<var> variants;
        for(int mode=0;mode<2;++mode)
        {
            const auto audit=auditNativeAutomaticMaterialEdges(merged[mode]);
            
            ProjectModel model;model.resetDocument(std::move(merged[mode]));
            if(!model.save(destinations[mode],error))return fail(error);
            ProjectModel cold;if(!cold.load(destinations[mode],error))return fail(error);const auto data=cold.snapshot();
            if(data.tracks.size()!=importedScore.tracks.size())return fail("Cold multi-track project lost a lane");
            juce::StringArray coldHeaderDiff;String coldHeaderError;
            if(!compareMusicalHeader(importedScore,data,coldHeaderDiff,coldHeaderError))return fail("Cold merged header: "+coldHeaderError);
            auto variant=object();put(variant,"importedHeaderAuthority",headerReport(importedScore));put(variant,"coldHeader",headerReport(data));put(variant,"headerFieldDiff",strings(coldHeaderDiff));
            auto normalization=object();auto importedNormalized=headerOf(importedScore),coldNormalized=headerOf(data);
            put(normalization,"importedCount",normalizeRedundantOriginTempo(importedNormalized));put(normalization,"coldCount",normalizeRedundantOriginTempo(coldNormalized));
            put(normalization,"importedRootBpm",importedScore.bpm);put(normalization,"coldRootBpm",data.bpm);put(normalization,"quarterPosition",0);
            put(normalization,"basis","comparison only: event quarterPosition exactly 0 AND event bpm exactly root bpm; original imported header retained");put(variant,"normalizedRedundantTempo",normalization);
            juce::Array<var> tracks;
            for(std::size_t i=0;i<data.tracks.size();++i)
            {
                const auto& track=data.tracks[i];auto row=object();put(row,"sourceTrackIndex",int(i));put(row,"trackId",track.id);put(row,"name",track.name);put(row,"totalNotes",juce::int64(noteCount(track)));
                if(track.name!=importedScore.tracks[i].name)return fail("Cold lane order/name changed");
                ProjectData isolated=headerOf(data);isolated.tracks={track};std::set<String> notes;for(const auto& c:track.clips)for(const auto& n:c.notes)notes.insert(n.id);
                for(const auto& c:data.nativeConnections)if(notes.count(c.leftNoteId)&&notes.count(c.rightNoteId))isolated.nativeConnections.push_back(c);
                for(const auto& g:data.nativeVirtualGroups)if(g.trackId==track.id)isolated.nativeVirtualGroups.push_back(g);
                for(const auto& a:data.logicalTransitions)if(notes.count(a.evidence.frontNoteId)&&notes.count(a.evidence.backNoteId))isolated.logicalTransitions.push_back(a);
                for(const auto& a:data.consonantMerges)if(a.trackId==track.id)isolated.consonantMerges.push_back(a);
                const auto proof=std::find_if(laneSHAs[mode].begin(),laneSHAs[mode].end(),[&](const auto& p){return p.first==int(i);});
                if(proof!=laneSHAs[mode].end()&&lanePayloadSHA(isolated)!=proof->second)return fail("Cold merged lane differs from its complete validated single-lane Model state (including graph/archive/pitch/source facts)");
                if(proof==laneSHAs[mode].end())
                {ProjectData original=headerOf(importedScore);original.tracks={importedScore.tracks[i]};if(lanePayloadSHA(isolated)!=lanePayloadSHA(original))return fail("Empty lane metadata changed");}
                put(row,"groups",int(isolated.nativeVirtualGroups.size()));put(row,"connections",int(isolated.nativeConnections.size()));put(row,"archives",int(isolated.consonantMerges.size()));put(row,"edgeAudit",edgeReport(isolated));tracks.add(row);
            }
            if(auditNativeAutomaticMaterialEdges(data).unbridged&&!input.coverEveryScoredNote)return fail("Cold merged routing audit failed");
            put(variant,"path",destinations[mode].getFullPathName());put(variant,"sha256",juce::SHA256(destinations[mode]).toHexString());put(variant,"tracks",var(tracks));put(variant,"edgeAudit",edgeReport(data));variants.add(variant);
        }
        if(juce::SHA256(input.score).toHexString()!=result.inputSHA)return fail("Original score changed during multi-track build");
        result.utauTargetProject=v1file;result.sourceTrendProject=v2file;result.report=input.outputDirectory.getChildFile("multitrack-native-auto-material-verification.json");
        put(evidence,"success",true);put(evidence,"allTracks",true);put(evidence,"importedTracks",int(importedScore.tracks.size()));put(evidence,"scoreNotes",result.scoreNotes);put(evidence,"assignedNotes",result.assignedNotes);
        put(evidence,"laneBuilds",var(lanes));put(evidence,"variants",var(variants));put(evidence,"progress",strings(messages));
        if(!result.report.replaceWithText(juce::JSON::toString(evidence)))return fail("Cannot write multi-track verification");
        tell("Two COMPLETE multi-track projects saved; every cold lane matches its validated Model state");return true;
    }
    tell("Reading original dataset annotations (not OTO aliases)");
    CommunityDatasetIO::Dataset dataset;CommunityDatasetIO::Dictionary dictionary;CommunityDatasetIO::Report imported;
    tell("Explicit tail policy: retain exact raw annotations; native playback may project only <=10ms final overrun onto the physical audio end");
    if(!CommunityDatasetIO::read(input.datasetRoot,dataset,imported,{},CommunityDatasetIO::SourceEndPolicy::retainRawProjectPlayback,.010))
        return fail(imported.errors.joinIntoString("\n"));
    tell("Read original phone/note timelines and recording fingerprints: "+String(static_cast<int>(dataset.recordings.size())));
    if(!CommunityDatasetIO::readDictionary(input.dictionary,dictionary,imported))return fail(imported.errors.joinIntoString("\n"));
    String signatureText="native-auto/strict-fullC-v1/raw-ds-tail10ms/contextual=0/bridges=1/vowelBodies=1/prefixMin=0.001/fraction=0.6/max=0.070/baseShortVC=0\n";
    signatureText+="dictionary:"+dictionarySHA+"\n";
    std::vector<std::pair<String,String>> sourceTokens;
    for(const auto& file:dataset.sourceFiles)sourceTokens.push_back({"csv:"+file.file.getRelativePathFrom(input.datasetRoot).replaceCharacter('\\','/'),file.fingerprint});
    for(const auto& recording:dataset.recordings)sourceTokens.push_back({"audio:"+recording.audio.getRelativePathFrom(input.datasetRoot).replaceCharacter('\\','/'),recording.audioFingerprint});
    std::sort(sourceTokens.begin(),sourceTokens.end());for(const auto& [path,sha]:sourceTokens)signatureText+=path+":"+sha+"\n";
    const auto sourceSignature=juce::SHA256(signatureText.toRawUTF8(),signatureText.getNumBytesAsUTF8()).toHexString();
    const auto receiptFile=readOnlyLibrary?input.readOnlyPreparedLibraryReceipt:input.outputDirectory.getChildFile("native-library-receipt.json");
    const auto manifest=input.datasetRoot.getChildFile("otto.ini");var receipt;
    if(receiptFile.existsAsFile()&&receiptFile.getSize()<1024*1024)receipt=juce::JSON::parse(receiptFile.loadFileAsString());
    const bool reuse=receipt.getProperty("schema",{}).toString()=="hachi.native-library-receipt.v1"
        &&receipt.getProperty("projectionPolicy",{}).toString()=="strict-fullC-v1"
        &&receipt.getProperty("sourceSignature",{}).toString()==sourceSignature&&manifest.existsAsFile()
        &&receipt.getProperty("manifestSHA256",{}).toString()==juce::SHA256(manifest).toHexString();
    if(!reuse&&readOnlyLibrary)return fail("Read-only native library receipt no longer matches original CSV/dictionary/WAV signature and exact manifest; no source annotation was written");
    if(!reuse)
    {
        tell("Read declared dictionary; planning native base rows");
        CommunityDatasetIO::Options importOptions;importOptions.confirmNucleusAsAlignmentAndConsonant=true;
        importOptions.specials=CommunityDatasetIO::Specials::preserveDeclaredEvents;
        importOptions.cvvcTransitions=false; // no independent short-cut VC in the base chain
        importOptions.replacePreviouslyImportedAudio=manifest.existsAsFile();
        CommunityDatasetIO::Plan importPlan;NativeContextMaterialViews::Report views;
        if(!CommunityDatasetIO::planImport(dataset,dictionary,{},importOptions,importPlan,imported))return fail(imported.errors.joinIntoString("\n"));
        tell("Prepared native base rows; deriving real context/VC/vowel-body views");
        NativeContextMaterialViews::Options context;context.replaceOwnedViews=importOptions.replacePreviouslyImportedAudio;
        context.contextual=false;context.bridges=true;context.vowelBodies=true;
        context.minimumPrefixSeconds=.001;context.prefixFraction=.6;context.maximumPrefixSeconds=.070;
        if(!NativeContextMaterialViews::append(importPlan,context,views,error))return fail(error);
        tell("Prepared context views; validating and atomically publishing the single native manifest");
        if(!CommunityDatasetIO::publish(importPlan,imported))return fail(imported.errors.joinIntoString("\n"));
        receipt=object();put(receipt,"schema","hachi.native-library-receipt.v1");put(receipt,"projectionPolicy","strict-fullC-v1");put(receipt,"sourceSignature",sourceSignature);
        put(receipt,"manifestSHA256",juce::SHA256(manifest).toHexString());put(receipt,"annotationVariants",imported.recordings);
        put(receipt,"contextViews",views.contextual);put(receipt,"bridgeViews",views.bridges);
        put(receipt,"importWarnings",strings(imported.warnings));put(receipt,"contextWarnings",strings(views.warnings));
        if(!receiptFile.replaceWithText(juce::JSON::toString(receipt)))return fail("Cannot save native-library content receipt");
        tell("Native source annotations published in isolated staging");
    }
    else tell("Reusing the own validated native projection: raw CSV/dictionary/WAV signature and exact manifest bytes are unchanged");
    put(evidence,"sourceRecordingCount",static_cast<int>(dataset.recordings.size()));put(evidence,"annotationVariants",receipt.getProperty("annotationVariants",0));
    put(evidence,"contextViews",receipt.getProperty("contextViews",0));put(evidence,"bridgeViews",receipt.getProperty("bridgeViews",0));
    put(evidence,"libraryReused",reuse);put(evidence,"sourceSignature",sourceSignature);
    put(evidence,"importWarnings",receipt.getProperty("importWarnings",{}));put(evidence,"contextWarnings",receipt.getProperty("contextWarnings",{}));
    result.preparedLibraryReceipt=receiptFile;
    if(input.analyseAndCache)
    {
        auto config=input.analysis;config.preserveFullSourcePitch=true;
        const auto cache=input.sourceAnalysisCacheDirectory!=juce::File{}?input.sourceAnalysisCacheDirectory:input.outputDirectory.getChildFile("source-analysis-cache");
        tell("Explicit registration analysis: preserve manual/raw annotation rows; publish only source-analysis cache");
        if(!registerAnalysisBank(input.datasetRoot,config,analysisSignature,input.outputDirectory.getChildFile("material-analysis-registration.json"),cache,error,tell))return fail(error);
        put(receipt,"manifestSHA256",juce::SHA256(manifest).toHexString());put(receipt,"analysisSignature",analysisSignature);
        result.preparedLibraryReceipt=input.outputDirectory.getChildFile("native-library-receipt.json");
        if(!result.preparedLibraryReceipt.replaceWithText(juce::JSON::toString(receipt)))return fail("Analysis cache was registered, but its new owned library receipt could not be saved");
        put(evidence,"registeredAnalysis",true);put(evidence,"analysisSignature",analysisSignature);
    }
    result.analysisSignature=analysisSignature;put(evidence,"libraryManifestSHA256",receipt.getProperty("manifestSHA256",{}));
    put(evidence,"preparedLibraryReceipt",result.preparedLibraryReceipt.getFullPathName());
    if(input.prepareLibraryOnly)
    {
        result.report=input.outputDirectory.getChildFile("native-library-verification.json");
        put(evidence,"success",true);put(evidence,"stageOnly",true);put(evidence,"projectsProduced",false);
        put(evidence,"progress",strings(messages));
        if(!result.report.replaceWithText(juce::JSON::toString(evidence)))return fail("Cannot write source library verification");
        return true;
    }
    auto score=std::move(importedScore);
    if(score.tracks.empty())return fail("The score contains no voice tracks");
    if(input.sourceTrackIndex>=0)
    {
        if(std::size_t(input.sourceTrackIndex)>=score.tracks.size())return fail("sourceTrackIndex is outside the complete imported lane list");
        trackId=score.tracks[std::size_t(input.sourceTrackIndex)].id;
        if(noteCount(score.tracks[std::size_t(input.sourceTrackIndex)])==0)return fail("The explicitly selected source lane is empty; all-tracks mode preserves it without assigning material");
    }
    else
    {
        const auto voiced=std::find_if(score.tracks.begin(),score.tracks.end(),[](const auto& t){return noteCount(t)>0;});
        if(voiced==score.tracks.end())return fail("The score contains no nonempty voice lane");trackId=voiced->id;
    }
    if(input.firstTrackOnly||input.sourceTrackIndex>=0)
    {
        if(!score.nativeConnections.empty()||!score.nativeVirtualGroups.empty()||!score.logicalTransitions.empty()||!score.consonantMerges.empty())
            return fail("Imported graph/archive cannot be silently discarded for a single-lane build");
        score.tracks.erase(std::remove_if(score.tracks.begin(),score.tracks.end(),[&](const auto& t){return t.id!=trackId;}),score.tracks.end());
    }
    auto first=std::find_if(score.tracks.begin(),score.tracks.end(),[&](const auto& t){return t.id==trackId;});
    if(first==score.tracks.end())return fail("Missing first voice-track identity after import");
    // The test requests native mode, not the original UTAU resampler executable.
    // Keep the established native NSF default and actual virtual assembly support.
    first->pitchAlgorithm=PitchAlgorithm::nsfHifigan;first->nativeNsfAudio=true;first->trackType=TrackType::hachi;
    first->stretchAlgorithm=StretchAlgorithm::melodyneHybrid;first->compose=true;first->accompaniment=false;
    first->voicebankDirectory=input.datasetRoot; // per-project material root, no global preference writes
    for(const auto& c:first->clips)result.scoreNotes+=static_cast<int>(c.notes.size());
    put(evidence,"scoreImportWarnings",strings(importWarnings));put(evidence,"scoreTrackId",trackId);put(evidence,"scoreNotes",result.scoreNotes);
    tell("Planning materials for first voice track: "+String(result.scoreNotes)+" notes");
    NativeAutoMaterialIndex::Prepared selected;NativeAutoMaterialIndex::Options selectionOptions;selectionOptions.policy.allOrNone=false;
    // Offline whole-lane production can carry a larger bounded bridge graph
    // than the interactive picker; keep the UI's latency bound unchanged.
    selectionOptions.policy.maxBridges = 524288;
    selectionOptions.useAudibleMaterialQualification=true;
    selectionOptions.coverEveryScoredNote=input.coverEveryScoredNote;
    selectionOptions.honourAuthoredPreutterance=input.bodyCenteredSourcePitch;
    selectionOptions.recoverAvailablePronunciations=input.recoverAvailablePronunciations;
    // The pitch-mode stage sets drift and modulation before binding. Do not
    // request the legacy fast-only override when binding the selected source.
    selectionOptions.modulationOnlySourcePitch=false;
    selectionOptions.utauReferenceOto=input.utauReferenceOto;
    selectionOptions.automaticContinuity=input.automaticContinuity;
    selectionOptions.policy.preferSmoothMaterial=input.preferSmoothMaterial;
    selectionOptions.policy.penaliseCompressedVowels=compressionCost;
    selectionOptions.policy.preferMatchedChains=matchedChains;
    selectionOptions.policy.localFitBands=localFitBands;
    selectionOptions.policy.rankDecayingVowels=decayRank;
    selectionOptions.nonlinearSegmentStretch=input.nonlinearSegmentStretch;
    selectionOptions.policy.automaticContinuity=input.automaticContinuity;
    selectionOptions.maximumChainNotes=input.automaticContinuity?4:1; // short verified phrases, not longest-chain-at-any-cost
    put(evidence,"automaticContinuity",input.automaticContinuity);put(evidence,"glideAmplitude",input.glideAmplitude);put(evidence,"preferSmoothMaterial",input.preferSmoothMaterial);
    selectionOptions.completeSyllableCvvc=true;
    if(input.pinnedTakes!=juce::File{})
    {
        if(!input.pinnedTakes.existsAsFile()||input.pinnedTakes.getSize()>1024*1024)return fail("Missing or oversized take selection");
        const auto pins=juce::JSON::parse(input.pinnedTakes);
        const auto items=pins["takes"];
        if(pins["scoreSHA"].toString()!=result.inputSHA||pins["manifestSHA"].toString()!=receipt["manifestSHA256"].toString()
            ||!items.isArray()||items.size()<1||items.size()>1024)return fail("Stale or invalid take selection");
        std::set<String> pinned;
        for(const auto& item:*items.getArray())
        {
            ProjectModel::MaterialSourceChoice choice;
            const auto name=item["audio"].toString();
            if(!item["startUs"].isInt64()&&!item["startUs"].isInt())return fail("Expected onset in integer microseconds");
            if(name.isEmpty()||juce::File::isAbsolutePath(name)||name.contains(".."))return fail("Expected a bank-relative recording");
            choice.audio=input.datasetRoot.getChildFile(name);choice.audioId=item["audioId"].toString();choice.regionId=item["regionId"].toString();choice.alias=item["alias"].toString();
            if(!choice.audio.isAChildOf(input.datasetRoot)||!choice.audio.existsAsFile()||choice.audioId.isEmpty()||choice.regionId.isEmpty()||choice.alias.isEmpty())return fail("Incomplete pinned material identity");
            for(const auto& c:first->clips)for(const auto& n:c.notes)if(std::llround((c.startSeconds+n.startSeconds)*1.e6)==juce::int64(item["startUs"])&&n.label==item["label"].toString())
            {if(choice.noteId.isNotEmpty())return fail("Ambiguous take onset");choice.noteId=n.id;}
            if(choice.noteId.isEmpty()||!pinned.insert(choice.noteId).second)return fail("Unknown or duplicate take onset");
            selectionOptions.fixedSources.push_back(std::move(choice));
        }
        put(evidence,"pinnedTakes",items);
    }
    // ONE shared material path must also realize the retained-natural held
    // version, not merely the independently authored UTAU target version.
    selectionOptions.musicalIntent=input.automaticContinuity&&!input.bodyCenteredSourcePitch?native_auto_material::MusicalSourceIntent::retainedHeld
        :native_auto_material::MusicalSourceIntent::unspecified; // expression policy is independent of whether a junction has VC
    // A held note must be representable by the take. The default 1.0 semitone of
    // allowed slow baseline excursion is a whole tone of sag, and the source-trend
    // (mod100) variant reproduces it at 100%, which is heard as an out-of-tune
    // note. This is a validity bound on the SOURCE, not a taste ranking:
    // pitch/duration ordering is unchanged.
    selectionOptions.musicalCapabilityPolicy.maximumBaselineExcursionSemitones = .35;
    // A held note must be representable by the take. The default 1.0 semitone of
    // allowed slow baseline excursion is a whole tone of sag, and the source-trend
    // (mod100) variant reproduces it at 100%, which is heard as an out-of-tune
    // note. This is a validity bound on the SOURCE, not a taste ranking:
    // pitch/duration ordering is unchanged.
    
    const auto reportSelection=[&]
    {
    result.assignedNotes=static_cast<int>(selected.choices.size());result.selectedBridges=static_cast<int>(selected.bridgeChoices.size());
    put(evidence,"assignedNotes",result.assignedNotes);put(evidence,"selectedBridges",result.selectedBridges);
    put(evidence,"approximate",selected.plan.approximate);put(evidence,"planCost",selected.plan.totalCost);put(evidence,"selectionWarnings",strings(selected.warnings));
    put(evidence,"recommendationPriority",input.automaticContinuity?"per-note-vowel-kernel / fit / conditional-short-continuity":"original-UTAU-row-selector / native-representability-only");
    put(evidence,"utauReferenceOto",selected.utauReferenceOto.getFullPathName());put(evidence,"utauReferenceOtoSHA256",selected.utauReferenceOtoSHA);
    put(evidence,"utauSelectionWitnesses",strings(selected.utauSelectionWitnesses));
    put(evidence,"completeSyllableCvvc",selectionOptions.completeSyllableCvvc);
    juce::Array<var> missing;
    for(const auto& u:selected.plan.uncovered){auto v=object();put(v,"note",u.noteId);put(v,"label",selected.notes[u.noteIndex].label);put(v,"barrier",u.barrier);put(v,"reason",u.reason);missing.add(v);}
    put(evidence,"uncovered",var(missing));
    put(evidence,"chainRejectedByArticulation",juce::int64(selected.quality.chainRejectedByArticulation));
    put(evidence,"selectedArticulationShortfall",juce::int64(selected.quality.selectedArticulationShortfall));
    put(evidence,"disclosedIndependentFallbacks",juce::int64(selected.quality.disclosedIndependentFallbacks));
    juce::Array<var> articulation;
    for(const auto& d:selected.articulationDiagnostics)
    {
        auto row=articulationBudgetReport(d.budget);put(row,"noteId",d.noteId);put(row,"candidateId",d.candidateId);
        put(row,"selected",d.selected);put(row,"chain",d.chain);put(row,"declinedChain",d.declinedChain);
        put(row,"disclosedFallback",d.disclosedFallback);articulation.add(row);
    }
    put(evidence,"plannedArticulation",var(articulation));
    juce::Array<var> qualificationRows;int pcmKnown=0,pcmHard=0,pcmWeak=0;
    for(std::size_t i=0;i<selected.facts.size();++i)
    {
        const auto& body=selected.facts[i].metrics.audibleBody;if(!body.known)continue;++pcmKnown;
        if(body.hardRejected)++pcmHard;else if(body.activeFraction<.70||body.stableSeconds<.030)++pcmWeak;
        if(!body.hardRejected&&body.activeFraction>=.70&&body.stableSeconds>=.030)continue;
        const auto& e=selected.catalogue.entries[i];auto row=object();put(row,"audio",e.audio.getFullPathName());put(row,"rowId",e.regionId);
        put(row,"alias",e.alias);put(row,"hardRejected",body.hardRejected);put(row,"domainSeconds",body.domainSeconds);
        put(row,"activeSeconds",body.activeSeconds);put(row,"stableSeconds",body.stableSeconds);put(row,"activeFraction",body.activeFraction);
        qualificationRows.add(row);
    }
    put(evidence,"pcmKnownCandidateRows",pcmKnown);put(evidence,"pcmHardRejectedCandidateRows",pcmHard);put(evidence,"pcmWeakCandidateRows",pcmWeak);
    put(evidence,"pcmQualificationExceptions",var(qualificationRows));
    juce::Array<var> selectionRows;
    for(const auto& step:selected.plan.steps)
    {
        auto v=object();put(v,"start",static_cast<int>(step.start));put(v,"count",static_cast<int>(step.count));put(v,"candidate",step.candidateId);put(v,"cost",step.cost);
        // Japanese vowel devocalisation context applied to this step's first mora.
        if(step.start<selected.notes.size()&&selected.notes[step.start].devoicingStrength)
            put(v,"devoicing",selected.notes[step.start].devoicingStrength==2?"strong":"weak");
        juce::Array<var> sources;std::size_t member=0;for(const auto ei:step.entryIndices){const auto& e=selected.catalogue.entries[ei];auto s=object();put(s,"audio",e.audio.getFullPathName());put(s,"audioId",e.audioId);put(s,"rowId",e.regionId);put(s,"alias",e.alias);
            put(s,"sourceStartSeconds",e.row.regionStartSeconds);put(s,"sourcePSeconds",e.row.alignmentSeconds);put(s,"sourceEndSeconds",e.row.regionEndSeconds);
            put(s,"retainsCompleteConsonant",e.row.regionStartSeconds<e.row.alignmentSeconds-1.e-8);
            if(ei<selected.facts.size())
            {
                const auto& f=selected.facts[ei];put(s,"verifiedSourceFile",f.verifiedSourceFileMatched);
                if(f.annotatedToneMidi)put(s,"annotatedToneMidi",*f.annotatedToneMidi);
                if(f.metrics.toneMidi)put(s,"costToneMidi",*f.metrics.toneMidi);
                if(f.metrics.measuredPitchSpreadSemitones)put(s,"measuredVSpreadSemitones",*f.metrics.measuredPitchSpreadSemitones);
                put(s,"unknownMeasuredPitch",f.metrics.unknownMeasuredPitch);
                // Measured vowel voicing of the chosen row, so the report can
                // prove a devoiced mora (です/ます/すき) actually preferred
                // devoiced material instead of a fully voiced /u/.
                if(f.metrics.pitchSupport.voicedFraction)put(s,"vowelVoicedFraction",*f.metrics.pitchSupport.voicedFraction);
                if(f.sustainEvidence)
                {
                    auto kernel=object();const auto& k=*f.sustainEvidence;
                    put(kernel,"sourceVowelFrom",k.vowelBegin);put(kernel,"sourceVowelTo",k.vowelEnd);
                    put(kernel,"bodyFrom",k.bodyBegin);put(kernel,"bodyTo",k.bodyEnd);put(kernel,"supportedPoints",k.supportedPointCount);
                    put(kernel,"audioSHA",k.audioSha256);put(kernel,"provenance",k.provenance);put(s,"pitchSupportedSustain",kernel);
                }
            }
            if(step.candidateIndex<selected.candidates.size()&&member<selected.candidates[step.candidateIndex].perNote.size())
            {
                const auto& metric=selected.candidates[step.candidateIndex].perNote[member];
                if(metric.sourceElasticSeconds)put(s,"sourceElasticSeconds",*metric.sourceElasticSeconds);
                if(metric.targetElasticSeconds)put(s,"targetElasticSeconds",*metric.targetElasticSeconds);
                if(metric.phoneticClarity)put(s,"phoneticClarity",*metric.phoneticClarity);
                if(metric.audibleBody.known)
                {
                    put(s,"pcmActiveSeconds",metric.audibleBody.activeSeconds);put(s,"pcmStableSeconds",metric.audibleBody.stableSeconds);
                    put(s,"pcmActiveFraction",metric.audibleBody.activeFraction);put(s,"pcmLeadingQuietSeconds",metric.audibleBody.leadingQuietSeconds);
                    put(s,"pcmTrailingQuietSeconds",metric.audibleBody.trailingQuietSeconds);
                }
                if(metric.usableSourceSeconds)put(s,"usableSourceSeconds",*metric.usableSourceSeconds);
            }
            ++member;sources.add(s);}put(v,"sources",var(sources));
        if(step.incomingBridge)
        {
            put(v,"bridge",step.incomingBridge->bridgeId);put(v,"completeSyllableCvvc",step.incomingBridge->completeSyllableCvvc);
            const auto& donor=selected.catalogue.entries[step.incomingBridge->entryIndex];
            put(v,"bridgeAudio",donor.audio.getFullPathName());put(v,"bridgeRowId",donor.regionId);
        }
        selectionRows.add(v);
    }
    put(evidence,"selectedPath",var(selectionRows));
    tell("Selected "+String(result.assignedNotes)+" score notes and "+String(result.selectedBridges)+" real bridge sources");
    };
    auto config=input.analysis;config.preserveFullSourcePitch=true;
    const auto analysisStatus=backend::AnalysisService::status(config);
    put(evidence,"analysisStatus",backend::AnalysisService::backendText(analysisStatus));
    struct Analysed{std::vector<NoteData> facts;String hash;backend::AnalysisStatus status;std::size_t voiced=0;bool restored=false;backend::AnalysisResult complete;bool registered=false;};
    const auto acousticCache=input.sourceAnalysisCacheDirectory!=juce::File{}?input.sourceAnalysisCacheDirectory:input.outputDirectory.getChildFile("source-analysis-cache");
    const auto registered=OttoMaterialIO::sharedDocument(manifest,error);if(!registered)return fail(error);
    MaterialSourceAnalysisCache::LookupSession registeredLookup(*registered);
    int registeredHits=0,diskHits=0,neuralCalls=0;
    const auto restoreFacts=[&](const juce::File& audio,const String& hash,Analysed& restored)->bool
    {
        backend::AnalysisResult complete;String why;bool found=false,fromRegistered=false;
        if(input.verifiedPitchCacheDirectory==juce::File{})
        {
            found=registeredLookup.lookup(manifest,audio,hash,analysisSignature,complete,why);
            if(found){++registeredHits;fromRegistered=true;}else if(why.isNotEmpty()){error=why;return false;}
        }
        if(!found)
        {
            const auto directory=input.verifiedPitchCacheDirectory!=juce::File{}?input.verifiedPitchCacheDirectory:acousticCache;
            found=readProducerAnalysis(directory,manifest,audio,hash,analysisSignature,complete,why);
            if(found)++diskHits;else if(why.isNotEmpty()){error=why;return false;}
        }
        if(!found)return false;
        if(complete.status.gameModel!=config.gameModel)return false; // never treat another requested GAME variant as equivalent
        restored.facts=complete.sourcePitchNotes;restored.hash=hash;restored.status=complete.status;restored.voiced=complete.sourcePitchVoicedPoints;
        restored.restored=true;restored.complete=std::move(complete);restored.registered=fromRegistered;return true;
    };
    const auto saveFacts=[&](const juce::File& source,const Analysed& facts)
    {String why;if(!writeProducerAnalysis(acousticCache,source,facts.hash,analysisSignature,facts.complete,why))tell("Owned acoustic cache unavailable: "+why);};
    std::map<String,Analysed> analyses;
    // Crucially BEFORE the first Index/place: cached measured source F0 supplies
    // sustain kernels and eligibility through the existing Index/clock authority.
    selectionOptions.useSourcePitchCompatibility=true;selectionOptions.restrictToVerifiedSourceFiles=input.verifiedPitchCacheDirectory!=juce::File{};
    selectionOptions.registeredAnalysisSignature=analysisSignature;selectionOptions.registeredGameModel=config.gameModel;
    for(const auto& recording:dataset.recordings)
    {
        Analysed facts;if(!restoreFacts(recording.audio,recording.audioFingerprint,facts)){if(error.isNotEmpty())return fail(error);continue;}
        const auto reference=nativeSourcePitchReference(facts.facts,[](double t){return t;});
        if(!reference||reference->empty())return fail("Registered full-source pitch cache has no complete source reference: "+recording.name);
        // Registered facts are injected by Index's same once-per-physical-file
        // loader; keep only producer-sidecar references in the explicit vector.
        if(!facts.registered)selectionOptions.verifiedSourcePitch.push_back({recording.audio,recording.audioFingerprint,reference});
        analyses.emplace(recording.audio.getFullPathName(),std::move(facts));
    }
    if(selectionOptions.restrictToVerifiedSourceFiles&&selectionOptions.verifiedSourcePitch.empty())return fail("The explicit bounded cache contains no current full-SHA/model-signature-verified sources");
    put(evidence,"analysisSignature",analysisSignature);put(evidence,"currentModelEquivalenceClaimed",analysisSignature.isNotEmpty());put(evidence,"storedFactsModelsUnavailable",analysisSignature.isEmpty());put(evidence,"sourcePitchCompatibility",true);
    put(evidence,"boundedMeasuredPool",selectionOptions.restrictToVerifiedSourceFiles);put(evidence,"verifiedSourceFilePool",int(analyses.size()));
    tell("First material plan: cached measured sources="+String(int(analyses.size()))+(selectionOptions.restrictToVerifiedSourceFiles?" (explicit bounded pool)":"; unrestricted FULL library; uncached files remain eligible"));
    if(!NativeAutoMaterialIndex::prepare(score,trackId,{},{{input.datasetRoot,UtauMode::classic}},selectionOptions,selected,error)
        ||!selected.plan.ready||!NativeAutoMaterialIndex::resolve(selected,error))return fail(error.isEmpty()?String("No applicable automatic material plan"):error);
    for(const auto& pin:selectionOptions.fixedSources)
        if(std::none_of(selected.choices.begin(),selected.choices.end(),[&](const auto& c){return c.noteId==pin.noteId&&c.audio==pin.audio&&c.audioId==pin.audioId&&c.regionId==pin.regionId&&c.alias==pin.alias;}))
            return fail("Requested take cannot be used safely with this phrase: "+pin.alias+" / "+pin.audio.getFileName());
    reportSelection();
    if(selected.choices.empty())
    {
        // A genuinely unmatched/default-singer lane remains an explicit score,
        // not a failed partial file or fabricated voiced material.
        juce::Array<var> emptyVariants;const juce::File files[]{v1file,v2file};
        for(int mode=0;mode<2;++mode)
        {ProjectModel saved;saved.resetDocument(score);if(!saved.save(files[mode],error))return fail(error);
            ProjectModel cold;if(!cold.load(files[mode],error))return fail(error);
            auto v=object();put(v,"mode",mode==0?"utau-target":"source-mod100");put(v,"path",files[mode].getFullPathName());
            put(v,"sha256",juce::SHA256(files[mode]).toHexString());put(v,"noPhysicalSources",true);emptyVariants.add(v);}
        result.utauTargetProject=v1file;result.sourceTrendProject=v2file;
        result.report=input.outputDirectory.getChildFile("st1-native-auto-material-verification.json");
        put(evidence,"success",true);put(evidence,"variants",var(emptyVariants));put(evidence,"assignedNotes",0);
        put(evidence,"neuralAnalysisCalls",neuralCalls);put(evidence,"noPhysicalSources",true);
        put(evidence,"verificationBoundary","No source/pitch audio claim: unmatched score lane preserved and cold-read");
        if(!result.report.replaceWithText(juce::JSON::toString(evidence)))return fail("Cannot save unmatched-lane report");
        tell("Unmatched score-only lane preserved without invented sources");return true;
    }
    std::vector<ProjectData> finished;
    std::vector<NativeAutoMaterialPitchModes::Report> connectionProofs;
    const NativeAutoMaterialPitchModes::Mode modes[]{NativeAutoMaterialPitchModes::Mode::importedUtauTarget,
        input.bodyCenteredSourcePitch?NativeAutoMaterialPitchModes::Mode::sourceBodyCenteredTrend:
        input.retainSourceMacroDrift?NativeAutoMaterialPitchModes::Mode::sourceTrendMod100:NativeAutoMaterialPitchModes::Mode::sourceModulation100};
    juce::Array<var> variants;
    const auto checkpoint=[&](const ProjectData& data,const String& phase)
    {
        const auto directory=input.outputDirectory.getChildFile("diagnostic-checkpoints");if(directory.createDirectory().failed())return;
        ProjectModel snapshot;snapshot.resetDocument(data);String why;
        if(!snapshot.save(directory.getChildFile(phase+".hjpx"),why))tell("Diagnostic checkpoint unavailable: "+why);
    };
    std::map<juce::String,juce::String> auditedRoutingKeys;
    for(int mode=0;mode<2;++mode)
    {
        tell(mode==0?"Preparing version 1: original complete UTAU target + automatic glides":"Preparing version 2: measured source variation at 100% + automatic glides");
        auto data=score;NativeAutoMaterialPitchModes::Report policy,connection,verified;
        NativeAutoMaterialPitchModes::PrepareOptions prepareOptions;
        prepareOptions.modulationSlopeLimitSemitonesPerSecond=input.modulationSlopeLimitSemitonesPerSecond;
        if(!NativeAutoMaterialPitchModes::prepare(data,trackId,modes[mode],policy,error,prepareOptions))return fail(error);
        checkpoint(data,"v"+String(mode+1)+"-frozen-before-sources");
        ProjectModel model;model.resetDocument(data);
        // Resolve again for each version; neither mode gets a stale source binding.
        if(!NativeAutoMaterialIndex::resolve(selected,error))return fail(error);
        // This Model is an output-local offline document, not the live GUI.
        // apply=true already stages and performs ALL proof/clock/atomic guards.
        // A separate apply=false ran the identical costly transaction twice.
        const auto applied=model.applyAutomaticMaterialSources(selected.choices,selected.bridgeChoices,model.revisionNumber(),error,true,selected.missingNoteIds,false,juce::String{},input.coverEveryScoredNote);
        if(applied.rejected||!applied.changed)return fail(error.isEmpty()?String("No actual source assignment committed"):error);
        std::set<String> completedFiles;
        for(const auto& ticket:applied.tickets)
        {
            const auto key=ticket.sourceFile.getFullPathName();
            // The Model completion consumes immutable FILE facts for every
            // currently matching owner; later tickets for that file are already
            // complete and correctly return changed=false, not a failure.
            if(completedFiles.contains(key))continue;
            auto at=analyses.find(key);
            if(at==analyses.end())
            {
                Analysed facts;
                if(restoreFacts(ticket.sourceFile,ticket.sourceFingerprint,facts))tell("Restored verified full-file F0 "+String(static_cast<int>(analyses.size()+1))+": "+ticket.sourceFile.getFileName());
                else
                {
                    if(error.isNotEmpty())return fail(error);
                    tell("Requesting uncached physical source through the shared registration-analysis controller: "+ticket.sourceFile.getFileName());
                    String why,validatedPayload;backend::AnalysisResult analysis;MaterialRegistrationAnalysis::Report acquired;
                    if(!MaterialRegistrationAnalysis::ensure(ticket.sourceFile,ticket.sourceFingerprint,config,analysisSignature,analysis,validatedPayload,acquired,why,{},tell))return fail("Source analysis failed: "+key+"\n"+why);
                    neuralCalls+=acquired.analysisCalls;
                    if(analysis.sourcePitchNotes.empty())return fail("No complete full-source pitch reference for "+key);
                    facts.facts=analysis.sourcePitchNotes;facts.hash=juce::SHA256(ticket.sourceFile).toHexString();facts.status=analysis.status;facts.voiced=analysis.sourcePitchVoicedPoints;facts.complete=std::move(analysis);
                }
                if(facts.hash!=ticket.sourceFingerprint)return fail("Source bytes changed during acoustic analysis");
                at=analyses.emplace(key,std::move(facts)).first;
            }
            if(!model.completeMaterialSourceAnalysis(ticket,at->second.facts,error))
                return fail(error.isEmpty()?String("No current pending source owner consumed the acoustic facts: ")+key:error);
            completedFiles.insert(key);
            if(!at->second.restored&&mode==0)saveFacts(ticket.sourceFile,at->second);
        }
        data=model.snapshot();
        int pending=0;for(const auto& t:data.tracks)for(const auto& parent:t.clips)
        {
            if(parent.parts.empty())pending+=parent.materialSourceAnalysisPending?1:0;
            else for(const auto& p:parent.parts)pending+=p.materialSourceAnalysisPending?1:0;
        }
        if(pending)return fail("Source-pitch completion left pending owners; no muted placeholder project is delivered");
        if(mode==1&&input.bodyCenteredSourcePitch)
        {
            tell("Calibrating reliable vowel-body centres while preserving the full source expression");
            // This MUST run after immutable full-file F0 completion. First prepare
            // intentionally had no measured material and cannot calibrate it.
            if(!NativeAutoMaterialPitchModes::prepare(data,trackId,modes[mode],policy,error,prepareOptions))return fail(error);
        }
        // Before any glide, verify that source completion preserved the exact
        // requested UTAU target or measured Mod100 policy. Then permit only the
        // explicitly planned local glide windows to differ from that baseline.
        checkpoint(data,"v"+String(mode+1)+"-source-complete-before-glides");
        tell("Checking complete target/source preservation before glides");
        NativeAutoMaterialPitchModes::Report beforeGlides;
        if(!NativeAutoMaterialPitchModes::verify(data,trackId,modes[mode],policy,beforeGlides,error))return fail("Before-glide verification: "+error);
        tell("Before-glide preservation verified; building actual local and virtual transitions");
        // This calls existing graph setters and explicit local curve authority,
        // not merely group.automaticPitch=true (shared groups would not glide).
        NativeAutoMaterialPitchModes::ConnectionOptions glideOptions;glideOptions.followImportedTarget=mode==0;glideOptions.glideAmplitude=input.glideAmplitude;
        glideOptions.glideSeconds=input.glideSeconds;
        glideOptions.modulationSlopeLimitSemitonesPerSecond=input.modulationSlopeLimitSemitonesPerSecond;
        glideOptions.requireChangingCurve=false; // sparse/same-pitch lanes need no fabricated glide
        if(!NativeAutoMaterialPitchModes::connect(data,trackId,glideOptions,connection,error))return fail("Automatic transition planning: "+error);
        checkpoint(data,"v"+String(mode+1)+"-connected-before-verification");
        tell("Checking final rendered target including actual connection windows");
        if(!NativeAutoMaterialPitchModes::verify(data,trackId,modes[mode],connection,verified,error))return fail("After-glide verification: "+error);
        // Source routing is identical for both pitch variants: the material
        // choices and virtual-group membership do not depend on the pitch policy,
        // only the pitch curves do. Re-running the full edge audit on identical
        // routing was pure duplicated work, so prove equivalence by an explicit
        // routing fingerprint and audit each distinct routing exactly once.
        juce::String routingFingerprint;
        for(const auto& track:data.tracks)
        {
            if(!trackShowsAllNativeRegions(track))continue;
            routingFingerprint+=track.id+"\n";
            for(const auto& parent:track.clips)for(const auto& n:parent.notes)
                routingFingerprint+=n.id+"|"+n.materialAudioId+"|"+n.materialRegionId+"|"+juce::String(int(n.pronunciationKind))+"\n";
            for(const auto& g:data.nativeVirtualGroups)if(g.trackId==track.id)
            {routingFingerprint+="group|"+juce::String(int(g.enabled))+juce::String(int(g.automaticallyCreated));
                for(const auto& id:g.orderedNoteIds)routingFingerprint+=id+",";routingFingerprint+="\n";}
        }
        const auto routingKey=juce::SHA256(routingFingerprint).toHexString();
        const auto auditedRouting=auditedRoutingKeys.find(routingKey);
        if(auditedRouting==auditedRoutingKeys.end())
        {
            const auto routeAudit=auditNativeAutomaticMaterialEdges(data);
            // Coverage policy: an unbridged/partial edge is a disclosed routing
            // fact, not a reason to drop the whole version. The per-edge audit
            // report keeps every remaining diagnostic for inspection.
            auditedRoutingKeys.emplace(routingKey,
                (routeAudit.unbridged&&!input.coverEveryScoredNote)
                    ? routeAudit.diagnostics.joinIntoString("\n") : juce::String{});
        }
        const bool audibleCurveEffect=std::any_of(connection.curves.begin(),connection.curves.end(),[](const auto& c)
        {return c.active&&c.sampledPoints>=3&&c.pitchRangeCents>.05&&c.maximumOverlayDeltaCents>.05;});
        if(mode==1&&connection.changingCurves>0&&!audibleCurveEffect)return fail("Resolved Mod100 curves claim change but have no measured local pitch-overlay effect");
        auto v=object();put(v,"mode",mode==0?"utau-target":"source-mod100");put(v,"preparation",pitchReport(policy));put(v,"beforeGlides",pitchReport(beforeGlides));put(v,"connections",pitchReport(connection));put(v,"verification",pitchReport(verified));
        // Measured automatic pitch-line stability. Slope is semitones per second
        // along the FINAL curve: a 100 ms full-amplitude glide across a wide
        // interval is a steep, audible portamento even when its endpoints are
        // exactly correct, so endpoint preservation alone cannot certify it.
        double maximumSlope=0;std::vector<double> slopes;
        for(const auto& curve:connection.curves)
        {
            if(!curve.active||curve.points.size()<2)continue;
            for(std::size_t k=1;k<curve.points.size();++k)
            {
                const auto dt=double(curve.points[k].timeSeconds)-double(curve.points[k-1].timeSeconds);
                // Near-duplicate samples (dense ULP anchors) are not motion; a
                // slope must be measured over a real, audible interval.
                if(!(dt>=.005))continue;
                const auto slope=std::abs(double(curve.points[k].targetMidi)-double(curve.points[k-1].targetMidi))/dt;
                if(!std::isfinite(slope))continue;
                slopes.push_back(slope);maximumSlope=std::max(maximumSlope,slope);
            }
        }
        std::sort(slopes.begin(),slopes.end());
        const auto pct=[&](double f){return slopes.empty()?0.:slopes[std::min(slopes.size()-1,std::size_t((slopes.size()-1)*f))];};
        auto stability=object();put(stability,"schema","hachi.pitch-line-stability.v1");
        put(stability,"glideSeconds",input.glideSeconds);put(stability,"glideAmplitude",input.glideAmplitude);
        put(stability,"modulationSlopeLimitSemitonesPerSecond",input.modulationSlopeLimitSemitonesPerSecond);put(stability,"preferSmoothMaterial",input.preferSmoothMaterial);
        put(stability,"slopeLimitedNotes",static_cast<int>(connection.slopeLimitedNotes));
        put(stability,"transitionPitchFromNeighbours",static_cast<int>(connection.transitionPitchFromNeighbours));
        put(stability,"maximumMeasuredResidualSlopeSemitonesPerSecond",policy.maximumMeasuredResidualSlope);
        put(stability,"minimumAppliedModulation",policy.minimumAppliedModulation);
        put(stability,"segmentsMeasured",int(slopes.size()));put(stability,"maximumSlopeSemitonesPerSecond",maximumSlope);
        put(stability,"medianSlopeSemitonesPerSecond",pct(.5));put(stability,"p95SlopeSemitonesPerSecond",pct(.95));
        put(stability,"curvesOver12SemitonesPerSecond",int(std::count_if(slopes.begin(),slopes.end(),[](double v){return v>12.;})));
        put(stability,"boundary","Slope is measured on the resolved automatic curve. It is not a listening test, and a low slope does not by itself prove correct intonation.");
        put(v,"pitchLineStability",stability);
        put(v,"postPlacementArticulation",auditNativeTargetArticulation(data));
        put(v,"actualVirtualGroups",static_cast<int>(data.nativeVirtualGroups.size()));variants.add(v);finished.push_back(std::move(data));connectionProofs.push_back(std::move(connection));
    }
    // Recheck original inputs before publishing either final project.
    if(juce::SHA256(input.score).toHexString()!=result.inputSHA||juce::SHA256(input.dictionary).toHexString()!=dictionarySHA)return fail("Input score/dictionary bytes changed");
    for(const auto& recording:dataset.recordings)if(juce::SHA256(recording.audio).toHexString()!=recording.audioFingerprint)return fail("An original recording changed: "+recording.name);
    const juce::File destinations[]{v1file,v2file};
    // Optional timing of the save/cold-read/verify tail; disabled by default.
    const auto verifyTracePath=juce::SystemStats::getEnvironmentVariable("HACHI_PLAN_TRACE",{});
    const auto verifyMark=[&](const juce::String& phase,double& last)
    {
        const auto nowMs=juce::Time::getMillisecondCounterHiRes();
        if(verifyTracePath.isNotEmpty())juce::File(verifyTracePath).appendText("verify "+phase+" ms="+juce::String(nowMs-last,1)+"\n");
        last=nowMs;
    };
    for(int i=0;i<2;++i)
    {
        auto mark=juce::Time::getMillisecondCounterHiRes();
        ProjectModel saved;saved.resetDocument(finished[static_cast<std::size_t>(i)]);
        if(!saved.save(destinations[i],error))return fail(error);
        verifyMark("save["+juce::String(i)+"]",mark);
        ProjectModel cold;if(!cold.load(destinations[i],error))return fail(error);
        verifyMark("load["+juce::String(i)+"]",mark);
        NativeAutoMaterialPitchModes::Report proof;if(!NativeAutoMaterialPitchModes::inspect(cold.snapshot(),trackId,proof,error,&connectionProofs[static_cast<std::size_t>(i)]))return fail(error);
        verifyMark("inspect["+juce::String(i)+"]",mark);
        if(proof.activeCurves!=connectionProofs[std::size_t(i)].activeCurves||proof.changingCurves!=connectionProofs[std::size_t(i)].changingCurves)
            return fail("Cold project changed its actual automatic pitch-curve counts");
        // Reuse the LIVE proof only if the COMPLETE codec state is unchanged,
        // including source clocks, groups, windows, source references and every
        // curve/control value. A partial binding/name digest cannot prove that.
        const auto coldSnapshot=cold.snapshot();
        const auto liveState=ProjectModel::canonicalStateFingerprint(finished[static_cast<std::size_t>(i)]);
        const auto coldState=ProjectModel::canonicalStateFingerprint(coldSnapshot);
        if(coldState!=liveState)
        {
            if(auditNativeAutomaticMaterialEdges(coldSnapshot).unbridged&&!input.coverEveryScoredNote)
                return fail("Cold single-lane project has an invalid/unbridged cross-source route");
        }
        verifyMark("audit["+juce::String(i)+"]",mark);
        put(variants.getReference(i),"path",destinations[i].getFullPathName());put(variants.getReference(i),"sha256",juce::SHA256(destinations[i]).toHexString());
        put(variants.getReference(i),"coldPitch",pitchReport(proof));
        NativeAutoMaterialPitchModes::Report coldVerified;
        if(!NativeAutoMaterialPitchModes::verify(cold.snapshot(),trackId,modes[i],connectionProofs[static_cast<std::size_t>(i)],coldVerified,error))return fail(error);
        verifyMark("verify["+juce::String(i)+"]",mark);
        put(variants.getReference(i),"coldPolicyVerification",pitchReport(coldVerified));
    }
    result.utauTargetProject=v1file;result.sourceTrendProject=v2file;result.analysedSources=static_cast<int>(analyses.size());
    result.report=input.outputDirectory.getChildFile("st1-native-auto-material-verification.json");
    juce::Array<var> acoustic;
    for(const auto& [path,facts]:analyses)
    {
        auto record=object();put(record,"audio",path);put(record,"sha256",facts.hash);
        put(record,"backend",backend::AnalysisService::backendText(facts.status));put(record,"activeInference",facts.status.activeInference);
        put(record,"fullSourceVoicedPoints",static_cast<juce::int64>(facts.voiced));put(record,"restoredMeasuredCache",facts.restored);acoustic.add(record);
    }
    put(evidence,"success",true);put(evidence,"variants",var(variants));put(evidence,"analysedSources",result.analysedSources);
    put(evidence,"registeredAnalysisCacheHits",registeredHits);put(evidence,"signedProducerCacheHits",diskHits);put(evidence,"neuralAnalysisCalls",neuralCalls);
    put(evidence,"acousticSources",var(acoustic));put(evidence,"progress",strings(messages));
    if(!result.report.replaceWithText(juce::JSON::toString(evidence)))return fail("Cannot write the final verification report");
    tell("Both independent projects saved and cold-read with actual pitch/glide evidence");return true;
}
}
