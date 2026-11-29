#include "NativeSeamDiagnostics.h"
#include "AudioEngine.h"
#include "ClipParts.h"
#include "NativeVirtualRenderPlan.h"
#include "NativeTrimSource.h"
#include "OttoMaterialIO.h"
#include "NativeSourceEdgePlan.h"
#include "NativeSourceSustain.h"
#include "NativeNoteTiming.h"
#include "backend/AnalysisService.h"
#include "backend/FcpeAnalyzer.h"
#include <juce_cryptography/juce_cryptography.h>
#include <iostream>
#include <set>
#include <tuple>

namespace hachi
{
std::optional<int> runNativeSeamDiagnostic(const juce::StringArray& args)
{
    if(args.isEmpty())return {};
    if(args[0]=="--audit-native-sustain")
    {
        if(args.size()<3)return 4;const juce::File input(args[1].unquoted()),output(args[2].unquoted());
        if(!input.existsAsFile())return 4;const auto before=juce::SHA256(input).toHexString();
        ProjectModel model;juce::String error;if(!model.load(input,error)){std::cerr<<error<<std::endl;return 4;}
        const auto data=model.snapshot();std::map<juce::String,juce::String> sourceHashes;juce::Array<juce::var> rows;int eligible=0,supported=0;
        for(const auto& track:data.tracks)if(trackShowsAllNativeRegions(track))for(const auto& parent:track.clips)for(const auto& note:parent.notes)
        {
            if(note.pronunciationKind!=PronunciationKind::normal||note.nativeUnpitched)continue;
            const ClipData* owner=parent.parts.empty()?&parent:nullptr;double offset=0;
            for(const auto& part:parent.parts)if(part.id==note.clipPartId){owner=&part;offset=part.startSeconds;break;}
            if(!owner)continue;auto* record=new juce::DynamicObject;
            record->setProperty("note",note.id);record->setProperty("label",note.label);record->setProperty("scoreMidi",note.midiNote);
            record->setProperty("sourceMidiCentre",note.sourceMidiCenter);record->setProperty("sourcePitchMeasured",note.sourcePitchMeasured);
            record->setProperty("scoreFrom",parent.startSeconds+note.startSeconds);record->setProperty("scoreDuration",note.durationSeconds);record->setProperty("source",owner->sourceFile.getFullPathName());
            auto local=note;local.startSeconds-=offset;const auto row=nativeNoteSourceTiming(local,*owner,nativeClipClock(*owner));
            const auto timing=pronunciationTimingFor(row);record->setProperty("sourceFrom",timing.sourceStartSeconds);record->setProperty("sourceP",timing.alignmentSeconds);record->setProperty("sourceEnd",timing.sourceEndSeconds);
            bool trusted=owner->nativeSourcePitchComplete&&!owner->nativeSourcePitchPending&&!owner->materialSourceAnalysisPending&&owner->nativeSourcePitch&&nativeSustainSha256(owner->materialSourceFingerprint);
            if(trusted)
            {
                const auto key=owner->sourceFile.getFullPathName();auto found=sourceHashes.find(key);
                if(found==sourceHashes.end())found=sourceHashes.emplace(key,owner->sourceFile.existsAsFile()?juce::SHA256(owner->sourceFile).toHexString():juce::String{}).first;
                trusted=found->second.equalsIgnoreCase(owner->materialSourceFingerprint);
            }
            record->setProperty("verifiedCompleteReference",trusted);
            if(trusted)
            {
                ++eligible;const auto kernel=deriveNativeSustainEvidence(row,*owner->nativeSourcePitch,owner->materialSourceFingerprint,"diagnostic-guarded-material-full-file-reference");
                record->setProperty("hasPitchSupportedKernel",bool(kernel));
                if(kernel){++supported;record->setProperty("bodyFrom",kernel->bodyBegin);record->setProperty("bodyTo",kernel->bodyEnd);record->setProperty("supportedPoints",kernel->supportedPointCount);}
                else record->setProperty("reason","No supported source-domain pitch kernel; no stable region invented");
            }
            rows.add(juce::var(record));
        }
        auto* result=new juce::DynamicObject;result->setProperty("schema","hachi.source-sustain-audit.v1");result->setProperty("sourceProjectSHA256",before);result->setProperty("eligibleNotes",eligible);result->setProperty("pitchSupportedNotes",supported);result->setProperty("notes",rows);
        if(juce::SHA256(input).toHexString()!=before)return 4;
        const bool saved=output.replaceWithText(juce::JSON::toString(juce::var(result)));std::cout<<"sustain-audit="<<saved<<"|eligible="<<eligible<<"|supported="<<supported<<std::endl;return saved?0:4;
    }
    if(args[0]=="--profile-native-open")
    {
        if(args.size()<3)return 4;const juce::File input(args[1].unquoted()),out(args[2].unquoted());if(out.createDirectory().failed())return 4;
        const auto sha=juce::SHA256(input).toHexString();const auto begin=juce::Time::getMillisecondCounterHiRes();juce::String error,log;
        const auto mark=[&](const char* s){const auto line=juce::String(s)+"="+juce::String(juce::Time::getMillisecondCounterHiRes()-begin,3)+"ms";log+=line+"\n";std::cout<<line<<std::endl;out.getChildFile("open-stages.txt").replaceWithText(log);};
        {ProjectModel model;if(!model.load(input,error)){std::cerr<<error<<std::endl;return 4;}mark("Model.load complete");
         auto data=model.snapshot();mark("snapshot complete");
         {AudioEngine engine(false);engine.prepareToPlay(512,48000);mark("AudioEngine initialized");engine.syncProject(data);mark("syncProject complete");}
         mark("AudioEngine shutdown complete");}
        mark("Model shutdown complete");if(juce::SHA256(input).toHexString()!=sha)return 4;return 0;
    }
    if(args[0]=="--audit-native-vc-registration")
    {
        if(args.size()<3)return 4;const juce::File manifest(args[1].unquoted()),output(args[2].unquoted());
        const auto before=juce::SHA256(manifest).toHexString();OttoMaterialIO::Document doc;juce::String error;
        if(!OttoMaterialIO::loadDocument(manifest,doc,error)){std::cerr<<error<<std::endl;return 4;}
        int vc=0,typed=0;juce::Array<juce::var> failures;
        for(const auto& audio:doc.audio)
        {
            const auto viewValues=audio.sourceAnnotation.getProperty("viewRows",{});
            if(const auto* views=viewValues.getArray())for(const auto& v:*views)if(v.getProperty("kind",{}).toString()=="VC")
            {
                ++vc;const auto id=v.getProperty("rowId",{}).toString();const auto boundary=double(v.getProperty("consonantStart",-1.));
                const auto row=std::find_if(audio.rows.begin(),audio.rows.end(),[&](const auto& r){return r.materialRegionId==id;});
                if(row!=audio.rows.end()&&row->pronunciationKind==PronunciationKind::transition&&row->nativeTransition
                    &&std::abs(row->nativeTransition->boundarySourceSeconds-boundary)<1.e-8
                    &&validateNativeTransitionShape(*row->nativeTransition,row->regionStartSeconds,row->regionEndSeconds,error))++typed;
                else {auto* bad=new juce::DynamicObject;bad->setProperty("audioId",audio.id);bad->setProperty("row",id);bad->setProperty("expectedSourceBoundary",boundary);bad->setProperty("error",error);failures.add(juce::var(bad));}
            }
        }
        const bool unchanged=juce::SHA256(manifest).toHexString()==before;auto* result=new juce::DynamicObject;
        result->setProperty("schema","hachi.actual-vc-registration.v1");result->setProperty("sourceSHA256",before);result->setProperty("unchanged",unchanged);
        result->setProperty("declaredVC",vc);result->setProperty("typedTransitionsWithExactPhoneBoundary",typed);result->setProperty("failures",failures);
        output.getParentDirectory().createDirectory();const bool saved=output.replaceWithText(juce::JSON::toString(juce::var(result)));
        std::cout<<"vc-registration="<<(saved&&unchanged&&vc>0&&vc==typed)<<"|VC="<<vc<<"|typed="<<typed<<std::endl;
        return saved&&unchanged&&vc>0&&vc==typed?0:4;
    }
    if(args[0]=="--audit-native-output-pitch")
    {
        if(args.size()<3){std::cerr<<"Required: AUDIO OUTPUT_JSON\n";return 4;}
        const juce::File audio(args[1].unquoted()),output(args[2].unquoted());juce::String error;
        auto config=backend::AnalysisService::configFromEnvironment();config.preserveFullSourcePitch=true;
        const auto status=backend::AnalysisService::status(config);
        if(!audio.existsAsFile()||!status.fcpeModelReady||!status.onnxRuntimeReady){std::cerr<<"An existing audio file and FCPE runtime/model are required\n";return 4;}
        const auto hash=juce::SHA256(audio).toHexString();const auto began=juce::Time::getMillisecondCounterHiRes();
        // Output-F0 measurement is NOT a semantic note/syllable import. Reuse
        // the actual FCPE analyzer directly: GAME legitimately finds no voiced
        // syllable in a calibrated sine, but that must not suppress its F0.
        juce::String actualInference;
        const auto measured=backend::FcpeAnalyzer::analyse(audio,status.fcpeModelPath,
            {config.inference,config.deviceIndex,juce::jlimit(1,4,juce::SystemStats::getNumCpus()/2)},error,{},&actualInference);
        if(error.isNotEmpty()||measured.empty())
        {std::cerr<<"Actual FCPE output measurement unavailable: "<<error<<std::endl;return 4;}
        juce::Array<juce::var> frames;
        for(const auto& p:measured)
        {
            auto* point=new juce::DynamicObject;point->setProperty("time",p.timeSeconds);point->setProperty("voiced",p.voiced);
            point->setProperty("midi",p.voiced?p.midi:0.f);point->setProperty("confidence",p.confidence);frames.add(juce::var(point));
        }
        if(juce::SHA256(audio).toHexString()!=hash){std::cerr<<"Input audio changed while measuring\n";return 4;}
        auto* root=new juce::DynamicObject;root->setProperty("schema","hachi.actual-output-fcpe.v1");root->setProperty("file",audio.getFullPathName());root->setProperty("sha256",hash);
        root->setProperty("backend","FCPE");root->setProperty("inference",actualInference);root->setProperty("elapsedSeconds",(juce::Time::getMillisecondCounterHiRes()-began)/1000.);
        root->setProperty("warning",juce::String{});root->setProperty("frames",frames);output.getParentDirectory().createDirectory();
        const bool saved=output.replaceWithText(juce::JSON::toString(juce::var(root)));
        std::cout<<"actual-fcpe="<<saved<<"|frames="<<frames.size()<<"|backend="<<"FCPE"<<std::endl;return saved?0:4;
    }
    if(args[0]!="--render-native-seam")return {};
    if(args.size()<5){std::cerr<<"Required: PROJECT FROM_SECONDS TO_SECONDS OUTPUT_DIR [hnsep=off|on|project] [backend=project|mld5|nsf-owners]\n";return 4;}
    const juce::File input(args[1].unquoted()),out(args[4].unquoted());
    const auto from=args[2].getDoubleValue(),to=args[3].getDoubleValue();
    if(!input.existsAsFile()||!std::isfinite(from)||!std::isfinite(to)||from<0||to<=from||to-from>10||out.createDirectory().failed())
    {std::cerr<<"A bounded existing-project range of at most 10 seconds and writable output is required\n";return 4;}
    const auto hnsep=args.size()>5?args[5].unquoted():"project",backend=args.size()>6?args[6].unquoted():"project";
    if((hnsep!="off"&&hnsep!="on"&&hnsep!="project")||(backend!="project"&&backend!="mld5"&&backend!="nsf-owners"))return 4;
    const auto originalSHA=juce::SHA256(input).toHexString();juce::String error,log;
    const auto start=juce::Time::getMillisecondCounterHiRes();
    const auto stage=[&](const juce::String& s){const auto line=juce::String((juce::Time::getMillisecondCounterHiRes()-start)/1000.,3)+"s | "+s;log+=line+"\n";std::cout<<line<<std::endl;out.getChildFile("stages.txt").replaceWithText(log);};
    const auto fail=[&](const juce::String& s){stage("FAILED: "+s);return std::optional<int>(4);};
    ProjectModel model;if(!model.load(input,error))return fail(error);auto data=model.snapshot();stage("Native Model load complete");
    // Optional single-voice isolation: a mixed multi-source F0 is not a pitch
    // error of any one voice. Filter whole tracks only; never partial owners.
    if(const auto only=juce::SystemStats::getEnvironmentVariable("HACHI_SEAM_TRACK",{}).trim();only.isNotEmpty())
    {
        std::erase_if(data.tracks,[&](const auto& t){return t.name!=only&&t.id!=only;});
        std::erase_if(data.nativeVirtualGroups,[&](const auto& g){return std::none_of(data.tracks.begin(),data.tracks.end(),[&](const auto& t){return t.id==g.trackId;});});
        stage("Single track isolation: "+only);
    }
    using Key=std::tuple<juce::String,juce::String,juce::String>;
    std::map<juce::String,Key> noteOwners;std::set<Key> selected;
    std::map<juce::String,std::pair<double,double>> noteSupport;
    for(const auto& track:data.tracks)for(const auto& parent:track.clips)
    {
        const auto visit=[&](const ClipData& owner,bool compound)
        {
            const Key key{track.id,parent.id,owner.id};
            const auto origin=parent.startSeconds+(compound?owner.startSeconds:0.);
            const auto begin=origin+owner.audioStartSeconds,end=begin+owner.audioLength();
            if(begin<to&&end>from&&owner.sourceFile.existsAsFile()&&owner.sourceFile.hasFileExtension("wav;flac;mp3;ogg;aif;aiff"))selected.insert(key);
            for(const auto& n:parent.notes)if(!compound||n.clipPartId==owner.id)
            {noteOwners[n.id]=key;noteSupport[n.id]={parent.startSeconds+n.startSeconds,parent.startSeconds+n.startSeconds+n.durationSeconds};}
        };
        if(parent.parts.empty())visit(parent,false);else for(const auto& p:parent.parts)visit(p,true);
    }
    // Include whole original virtual/source-owner closure, never a partial DSP
    // owner crop. A group outside the requested WAV interval may share an owner.
    bool changed=true;
    while(changed)
    {
        changed=false;
        for(const auto& group:data.nativeVirtualGroups)if(group.enabled)
        {
            bool include=false;
            for(const auto& id:group.orderedNoteIds)if(const auto n=noteOwners.find(id);n!=noteOwners.end())include|=selected.count(n->second)!=0;
            if(include)for(const auto& id:group.orderedNoteIds)if(const auto n=noteOwners.find(id);n!=noteOwners.end())changed|=selected.insert(n->second).second;
        }
        for(const auto& edge:data.nativeConnections)
        {
            const auto a=noteOwners.find(edge.leftNoteId),b=noteOwners.find(edge.rightNoteId);
            if(a!=noteOwners.end()&&b!=noteOwners.end()&&(selected.count(a->second)||selected.count(b->second)))
            {changed|=selected.insert(a->second).second;changed|=selected.insert(b->second).second;}
        }
    }
    std::set<juce::String> retained;
    for(auto& track:data.tracks)
    {
        if(hnsep!="project")track.nsfHnsepEnabled=hnsep=="on";
        if(backend=="mld5")track.pitchAlgorithm=PitchAlgorithm::mld5;
        if(backend=="nsf-owners"){track.pitchAlgorithm=PitchAlgorithm::nsfHifigan;track.renderOrder=RenderOrder::processThenSplice;}
        for(auto& parent:track.clips)
        {
            std::erase_if(parent.notes,[&](const auto& n){const auto found=noteOwners.find(n.id);return found==noteOwners.end()||!selected.count(found->second);});
            for(const auto& n:parent.notes)retained.insert(n.id);
            if(!parent.parts.empty())std::erase_if(parent.parts,[&](const auto& part){return !selected.count(Key{track.id,parent.id,part.id});});
        }
        std::erase_if(track.clips,[](const auto& p){return p.notes.empty();});
    }
    std::erase_if(data.tracks,[](const auto& t){return t.clips.empty();});
    std::erase_if(data.nativeConnections,[&](const auto& e){return !retained.count(e.leftNoteId)||!retained.count(e.rightNoteId);});
    std::erase_if(data.nativeVirtualGroups,[&](const auto& g){return std::any_of(g.orderedNoteIds.begin(),g.orderedNoteIds.end(),[&](const auto& id){return !retained.count(id);});});
    if(data.tracks.empty())return fail("No complete physical owner in requested interval");
    stage("Scoped whole-owner closure: owners="+juce::String(int(selected.size()))+" notes="+juce::String(int(retained.size()))+" groups="+juce::String(int(data.nativeVirtualGroups.size())));
    ProjectModel scoped;scoped.resetDocument(data);if(!scoped.save(out.getChildFile("scoped-diagnostic.hjpx"),error))return fail(error);
    auto* root=new juce::DynamicObject;root->setProperty("schema","hachi.native-seam-render.v1");root->setProperty("sourceProjectSHA256",originalSHA);
    root->setProperty("rangeFrom",from);root->setProperty("rangeTo",to);root->setProperty("hnsep",hnsep);root->setProperty("backendOverride",backend);
    const auto contextOverride=juce::SystemStats::getEnvironmentVariable("HACHI_NSF_ASSEMBLY_CONTEXT_MS",{}).trim();
    root->setProperty("diagnosticSourceAnalysisContextMs",contextOverride.isEmpty()?juce::var{}:juce::var(contextOverride.getDoubleValue()));
    root->setProperty("sourceAnalysisContextPolicy",contextOverride.isEmpty()?"configured-model-half-window":"explicit-diagnostic-override");
    root->setProperty("physicalOwners",int(selected.size()));root->setProperty("retainedNotes",int(retained.size()));
    juce::Array<juce::var> routes;
    for(const auto& group:data.nativeVirtualGroups)if(group.enabled)for(const auto& track:data.tracks)if(track.id==group.trackId)
    {
        NativeVirtualConnectionPlan geometry;if(!resolveNativeVirtualGroup(track,group,geometry,error))return fail(error);
        auto* route=new juce::DynamicObject;route->setProperty("id",group.id);juce::Array<juce::var> members;
        for(const auto& m:geometry.members)
        {
            auto* v=new juce::DynamicObject;v->setProperty("note",m.noteId);v->setProperty("source",m.source.getFullPathName());v->setProperty("sourceFrom",m.sourceFromSeconds);v->setProperty("sourceTo",m.sourceToSeconds);
            v->setProperty("from",m.from);v->setProperty("to",m.to);v->setProperty("middle",m.middle);v->setProperty("transition",m.transition);members.add(juce::var(v));
        }
        route->setProperty("members",members);juce::Array<juce::var> seams;
        for(const auto& h:geometry.handovers){auto* v=new juce::DynamicObject;v->setProperty("left",h.leftNoteId);v->setProperty("right",h.rightNoteId);v->setProperty("from",h.from);v->setProperty("to",h.to);seams.add(juce::var(v));}
        route->setProperty("handovers",seams);routes.add(juce::var(route));
    }
    root->setProperty("routes",routes);
    if(juce::SystemStats::getEnvironmentVariable("HACHI_SEAM_EDGE_EVIDENCE",{})=="1")
    {
        ProjectData projected;std::vector<NativeVirtualRenderGroup> prepared;
        if(!prepareNativeVirtualRender(data,projected,prepared,error))return fail(error);
        auto authors=data;expandProjectClipParts(authors);auto expanded=projected;expandProjectClipParts(expanded);
        juce::Array<juce::var> evidence;
        for(const auto& group:prepared)for(std::size_t index=0;index<group.plan.members.size();++index)
        {
            const auto& member=group.plan.members[index];if(member.from>to||member.to<from)continue;
            auto* point=new juce::DynamicObject;point->setProperty("note",member.noteId);point->setProperty("from",member.from);point->setProperty("to",member.to);
            point->setProperty("virtualContributionAtFrom",nativeVirtualMemberContribution(group.plan,index,member.from));
            const auto ownerEvidence=[&](const ProjectData& snapshot)
            {
                for(const auto& track:snapshot.tracks)for(const auto& clip:track.clips)
                    if(std::any_of(clip.notes.begin(),clip.notes.end(),[&](const auto& n){return n.id==member.noteId;}))
                    {
                        auto* v=new juce::DynamicObject;v->setProperty("owner",clip.id);v->setProperty("start",clip.startSeconds);v->setProperty("duration",clip.durationSeconds);v->setProperty("audioStart",clip.audioStartSeconds);v->setProperty("localAtMemberFrom",member.from-clip.startSeconds);
                        v->setProperty("gain",clip.gain);v->setProperty("muted",clip.muted);v->setProperty("fadeIn",clip.fadeInSeconds);v->setProperty("fadeOut",clip.fadeOutSeconds);v->setProperty("crossfadeIn",clip.crossfadeInSeconds);v->setProperty("crossfadeOut",clip.crossfadeOutSeconds);
                        v->setProperty("glideConnectedFromPrevious",clip.glideConnectedFromPrevious);v->setProperty("glideConnectedToNext",clip.glideConnectedToNext);
                        const auto req=AudioEngine::diagnosticNativeRequest(clip,track);const auto position=(member.from-clip.startSeconds)/.005;
                        if(!req.noteGain.empty())
                        {
                            const auto pos=std::clamp(position,0.,double(req.noteGain.size()-1));const auto a=std::size_t(pos),b=std::min(a+1,req.noteGain.size()-1);
                            v->setProperty("nativeRequestNoteGainAtFrom",req.noteGain[a]+float(pos-a)*(req.noteGain[b]-req.noteGain[a]));
                        }
                        return juce::var(v);
                    }
                return juce::var{};
            };
            point->setProperty("author",ownerEvidence(authors));point->setProperty("projected",ownerEvidence(expanded));
            for(const auto& track:projected.tracks)if(track.id==group.trackId)
            {
                NativeSourceEdgePlan edges;if(!resolveNativeSourceEdgePlan(track,{},edges,error))return fail(error);
                for(const auto& edge:edges.members)if(edge.noteId==member.noteId)
                {
                    auto* v=new juce::DynamicObject;v->setProperty("supportFrom",edge.supportFromTargetSeconds);v->setProperty("supportTo",edge.supportToTargetSeconds);v->setProperty("entryActive",edge.entryWindowActive);v->setProperty("entryFrom",edge.entryFromTargetSeconds);v->setProperty("entryTo",edge.entryToTargetSeconds);
                    v->setProperty("exitActive",edge.exitWindowActive);v->setProperty("exitFrom",edge.exitFromTargetSeconds);v->setProperty("exitTo",edge.exitToTargetSeconds);point->setProperty("sourceEdge",juce::var(v));
                }
            }
            evidence.add(juce::var(point));
        }
        root->setProperty("edgeGainEvidence",evidence);
    }
    juce::Array<juce::var> targetFrames;
    for(const auto& track:data.tracks)
    {
        const auto lines=overlayNativeVirtualSingleLine(track,sharedPitchLines(track,data.nativeConnections),data.nativeVirtualGroups);
        for(double t=from;t<to;t+=.005)for(const auto& parent:track.clips)for(const auto& n:parent.notes)
        {
            const auto origin=parent.startSeconds+n.startSeconds;
            if(n.pronunciationKind==PronunciationKind::transition||n.nativeUnpitched||t<origin||t>=origin+n.durationSeconds)continue;
            const ClipData* owner=parent.parts.empty()?&parent:nullptr;
            for(const auto& p:parent.parts)if(p.id==n.clipPartId)owner=&p;
            auto own=ownPitchPoints(n);for(auto& p:own)p.timeSeconds+=origin;
            const auto* member=lines.memberFor(n.id);const auto target=member&&member->line?member->line->midiAt(t):evaluatePitchCurve(own,t);
            auto* frame=new juce::DynamicObject;frame->setProperty("time",t);frame->setProperty("track",track.id);frame->setProperty("note",n.id);frame->setProperty("label",n.label);
            frame->setProperty("scoreMidi",n.midiNote);frame->setProperty("finalTargetMidi",target);
            if(owner)
            {
                const auto offset=parent.parts.empty()?0.:owner->startSeconds;
                const auto source=owner->sourceOffsetSeconds+nativeSourceTimeAt(nativeClipClock(*owner),n.startSeconds-offset+t-origin);
                const auto pitch=nativeReferencePitchAt(*owner,source);frame->setProperty("sourceSeconds",source);frame->setProperty("sourceVoiced",bool(pitch&&pitch->voiced));
                frame->setProperty("sourceMidi",pitch&&pitch->voiced?pitch->midi:0.f);frame->setProperty("sourceCentre",n.sourceMidiCenter);
            }
            targetFrames.add(juce::var(frame));
        }
    }
    root->setProperty("finalTargetFrames",targetFrames);out.getChildFile("scope.json").replaceWithText(juce::JSON::toString(juce::var(root)));
    AudioEngine engine(false);engine.prepareToPlay(512,48000);engine.setPosition(from);stage("syncProject BEGIN");engine.syncProject(data);stage("syncProject END");
    const auto deadline=juce::Time::getMillisecondCounterHiRes()+600000.;int last=-1;
    while(juce::Time::getMillisecondCounterHiRes()<deadline)
    {
        const auto p=engine.renderProgress();if(!p||*p>=.999f)break;
        const auto percent=int(*p*100);if(percent!=last){last=percent;stage("Actual render progress="+juce::String(percent));}
        juce::Thread::sleep(20);
    }
    if(const auto p=engine.renderProgress();p&&*p<.999f)return fail("Bounded real render exceeded ten minutes");
    if(engine.activeRenderWarnings().isNotEmpty())return fail(engine.activeRenderWarnings());
    stage("Actual synthesis complete: "+engine.activeRenderBackends());
    if(!engine.exportWav(out.getChildFile("render.wav"),error,{},from,to))return fail(error);
    if(juce::SHA256(input).toHexString()!=originalSHA)return fail("Input project changed during read-only diagnostic");
    stage("SUCCESS exact range WAV exported; original input SHA unchanged");return 0;
}
}
