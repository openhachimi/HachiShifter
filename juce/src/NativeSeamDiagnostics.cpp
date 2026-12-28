#include "NativeSeamDiagnostics.h"
#include "backend/AudioFileReader.h"
#include "AudioEngine.h"
#include "ClipParts.h"
#include "NativeVirtualRenderPlan.h"
#include "NativeTrimSource.h"
#include "OttoMaterialIO.h"
#include "NativeSourceEdgePlan.h"
#include "NativeSourceSustain.h"
#include "NativeNoteTiming.h"
#include "Mld5OriginalAnalysis.h"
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
    if(args.size()<5){std::cerr<<"Required: PROJECT FROM_SECONDS TO_SECONDS OUTPUT_DIR [hnsep=off|on|project] [backend=project|mld3|mld3-smooth|mld5|nsf-owners|nsf-splice]\n";return 4;}
    const juce::File input(args[1].unquoted()),out(args[4].unquoted());
    const auto from=args[2].getDoubleValue(),to=args[3].getDoubleValue();
    if(!input.existsAsFile()||!std::isfinite(from)||!std::isfinite(to)||from<0||to<=from||to-from>10||out.createDirectory().failed())
    {std::cerr<<"A bounded existing-project range of at most 10 seconds and writable output is required\n";return 4;}
    const auto hnsep=args.size()>5?args[5].unquoted():"project",backend=args.size()>6?args[6].unquoted():"project";
    if((hnsep!="off"&&hnsep!="on"&&hnsep!="project")||(backend!="project"&&backend!="mld3"&&backend!="mld3-smooth"&&backend!="mld5"&&backend!="nsf-owners"&&backend!="nsf-splice"))return 4;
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
    // Diagnostic only: compare the two existing MLD5 grid policies without
    // touching the input project or replacing its renderer.
    const auto grid=juce::SystemStats::getEnvironmentVariable("HACHI_SEAM_MLD5_GRID",{}).trim();
    if(grid.isNotEmpty()&&grid!="native"&&grid!="legacy")return fail("HACHI_SEAM_MLD5_GRID must be native or legacy");
    std::set<juce::String> retained;
    for(auto& track:data.tracks)
    {
        if(hnsep!="project")track.nsfHnsepEnabled=hnsep=="on";
        if((backend=="mld5"||backend=="mld3"||backend=="mld3-smooth")&&trackShowsAllNativeRegions(track))
        {
            track.pitchAlgorithm=backend=="mld3-smooth"?PitchAlgorithm::mld3Smooth
                :backend=="mld3"?PitchAlgorithm::mld3:PitchAlgorithm::mld5;
            if(backend!="mld5"||juce::SystemStats::getEnvironmentVariable("HACHI_SEAM_MLD5_PROCESS_FIRST",{})=="1")
                track.renderOrder=RenderOrder::processThenSplice;
        }
        if(grid.isNotEmpty()&&track.pitchAlgorithm==PitchAlgorithm::mld5)track.mld5UseNativeGrid=(grid=="native");
        if(track.pitchAlgorithm==PitchAlgorithm::mld5&&juce::SystemStats::getEnvironmentVariable("HACHI_SEAM_TEST_CONTINUOUS",{})=="1")
            track.mergeContiguousSource=true;
        if((backend=="nsf-owners"||backend=="nsf-splice") && trackShowsAllNativeRegions(track))
        {
            track.pitchAlgorithm=PitchAlgorithm::nsfHifigan;
            track.renderOrder=backend=="nsf-splice"?RenderOrder::stretchSpliceThenPitch:RenderOrder::processThenSplice;
            if(backend=="nsf-splice")track.stretchAlgorithm=StretchAlgorithm::variableMelHop;
        }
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
    // Diagnostic ablation: keep the imported clip fade, remove only the
    // selected note envelope in the scoped copy. Do not change pitch or time.
    if(const auto id=juce::SystemStats::getEnvironmentVariable("HACHI_SEAM_TEST_NEUTRAL_NOTE_ENV",{}).trim();id.isNotEmpty())
    {
        int matched=0;
        for(auto& track:data.tracks)for(auto& clip:track.clips)for(auto& note:clip.notes)
            if(note.id==id){note.amplitudeEnvelope={{0.,0.f},{note.durationSeconds,0.f}};++matched;}
        if(matched!=1)return fail("Envelope ablation requires one exact note ID");
        stage("Neutralised only note envelope: "+id);
    }
    stage("Scoped whole-owner closure: owners="+juce::String(int(selected.size()))+" notes="+juce::String(int(retained.size()))+" groups="+juce::String(int(data.nativeVirtualGroups.size())));
    ProjectModel scoped;scoped.resetDocument(data);if(!scoped.save(out.getChildFile("scoped-diagnostic.hjpx"),error))return fail(error);
    const juce::var receipt(new juce::DynamicObject);auto* root=receipt.getDynamicObject();root->setProperty("schema","hachi.native-seam-render.v1");root->setProperty("sourceProjectSHA256",originalSHA);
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
        juce::Array<juce::var> ownersInWindow;
        for(const auto& track:expanded.tracks)for(const auto& clip:track.clips)
        {
            if(clip.startSeconds>=to||clip.startSeconds+clip.durationSeconds<=from)continue;
            juce::var owned(new juce::DynamicObject());auto* owner=owned.getDynamicObject();
            owner->setProperty("source",clip.sourceFile.getFullPathName());owner->setProperty("start",clip.startSeconds);
            owner->setProperty("duration",clip.durationSeconds);owner->setProperty("sourceOffset",clip.sourceOffsetSeconds);
            owner->setProperty("sourceDuration",clip.sourceDurationSeconds);owner->setProperty("clipGain",clip.gain);
            owner->setProperty("trackGain",track.volume);owner->setProperty("smoothOverlaps",track.smoothOverlaps);
            owner->setProperty("normalizeVolume",track.normalizeVolume);owner->setProperty("fadeIn",clip.fadeInSeconds);
            owner->setProperty("fadeOut",clip.fadeOutSeconds);owner->setProperty("crossfadeIn",clip.crossfadeInSeconds);
            owner->setProperty("crossfadeOut",clip.crossfadeOutSeconds);
            juce::Array<juce::var> notes;
            for(const auto& note:clip.notes)
            {
                juce::var entry(new juce::DynamicObject());auto* row=entry.getDynamicObject();
                row->setProperty("id",note.id);row->setProperty("gain",note.gain);
                juce::Array<juce::var> envelope;
                for(const auto& point:note.amplitudeEnvelope)
                {
                    juce::Array<juce::var> pair;pair.add(point.timeSeconds);pair.add(point.gainDb);envelope.add(pair);
                }
                row->setProperty("gainEnvelope",envelope);notes.add(entry);
            }
            if(juce::SystemStats::getEnvironmentVariable("HACHI_SEAM_OWNER_CONTROLS",{})=="1")
            {
                const auto req=AudioEngine::diagnosticNativeRequest(clip,track);
                owner->setProperty("frameMs",req.framePeriodMs);
                juce::Array<juce::var> source,target,map;
                for(auto x:req.sourceMidi)source.add(x);for(auto x:req.targetMidi)target.add(x);
                for(const auto& p:req.timeMap){juce::Array<juce::var> pair;pair.add(p.targetSeconds);pair.add(p.sourceSeconds);map.add(pair);}
                owner->setProperty("sourceMidi",source);owner->setProperty("targetMidi",target);owner->setProperty("timeMap",map);
                if(const auto& a=clip.mld5OriginalAnalysis)
                {
                    juce::var original(new juce::DynamicObject());auto* o=original.getDynamicObject();
                    o->setProperty("element",int(a->elementObject));o->setProperty("itemStart",juce::int64(a->sourceItemStartSample));
                    o->setProperty("itemSamples",juce::int64(a->sourceItemSampleCount));o->setProperty("rate",a->sourceSampleRate);
                    o->setProperty("resolution",a->periods.resolution);
                    o->setProperty("rawStart",a->periods.rawStart?juce::var(*a->periods.rawStart):juce::var{});
                    o->setProperty("periodCount",int(a->periods.values.size()));
                    if(a->periods.values.size()<=4096)
                    {
                        juce::Array<juce::var> periods;
                        for(float v:a->periods.values)periods.add(v);
                        o->setProperty("periods",periods);
                    }
                    owner->setProperty("originalAnalysis",original);
                }
            }
            owner->setProperty("notes",notes);ownersInWindow.add(owned);
        }
        root->setProperty("ownersInWindow",ownersInWindow);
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
                        if(juce::SystemStats::getEnvironmentVariable("HACHI_SEAM_OWNER_TAP_AT",{}).isNotEmpty())
                        {
                            v->setProperty("sourceFile",clip.sourceFile.getFullPathName());v->setProperty("sourceOffset",req.sourceOffsetSeconds);
                            v->setProperty("sourceDuration",req.sourceDurationSeconds);v->setProperty("frameMs",req.framePeriodMs);
                            juce::Array<juce::var> clock,sourceMidi;
                            for(const auto& p:req.timeMap){juce::Array<juce::var> kv;kv.add(p.targetSeconds);kv.add(p.sourceSeconds);clock.add(juce::var(kv));}
                            for(const auto pitch:req.sourceMidi)sourceMidi.add(pitch);
                            v->setProperty("clock",clock);v->setProperty("sourceMidi",sourceMidi);
                            juce::Array<juce::var> fileMidi;
                            for(std::size_t i=0;i<req.sourceMidi.size();++i)
                            {
                                const auto local=i*req.framePeriodMs*.001;
                                const auto source=clip.sourceOffsetSeconds+nativeSourceTimeAt(nativeClipClock(clip),local);
                                const auto f=nativeReferencePitchAt(clip,source);
                                fileMidi.add(!f?juce::var{}:juce::var(f->voiced?f->midi:0.f));
                            }
                            v->setProperty("fileMidiAtSameClock",fileMidi);
                            for(const auto& note:clip.notes)if(note.id==member.noteId)
                            {v->setProperty("label",note.label);v->setProperty("consonantSeconds",note.consonantSeconds);v->setProperty("noteStartLocal",note.startSeconds);}
                        }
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
    if(juce::SystemStats::getEnvironmentVariable("HACHI_SEAM_OWNER_CONTROLS",{})=="1")
        out.getChildFile("source-sessions.json").replaceWithText(juce::JSON::toString(engine.diagnosticMld5SourceSessions(),true));
    if(const auto* rows=root->getProperty("edgeGainEvidence").getArray())
    {
        juce::Array<juce::var> gains;
        for(const auto& row:*rows)
        {
            const auto projected=row.getProperty("projected",{});
            const auto id=projected.getProperty("owner",{}).toString();
            if(id.isEmpty())continue;
            const auto origin=double(projected.getProperty("start",0.));
            auto* entry=new juce::DynamicObject;juce::var owned(entry);
            for(const auto* edge:{"from","to"})
            {
                const auto time=double(row.getProperty(edge,0.));juce::Array<juce::var> values;
                for(const auto ms:{.02,.5,1.,2.,2.5,3.,5.})
                {
                    const auto value=engine.diagnosticNativeSourceEdgeGain(id,time-origin+(edge[0]=='f'?ms:-ms)*.001);
                    values.add(value?juce::var(*value):juce::var{});
                }
                entry->setProperty(edge,time);entry->setProperty(juce::String(edge)+"InsideGain",values);
                juce::Array<juce::var> unweighted;
                for(int i=0;i<4;++i)
                {
                    const auto a=time-origin+(edge[0]=='f'?i:-i-1)*.0025;
                    const auto rms=engine.diagnosticRenderedOwnerRms(id,a,a+.0025);
                    unweighted.add(rms?juce::var(*rms):juce::var{});
                }
                entry->setProperty(juce::String(edge)+"UnweightedRms2p5ms",unweighted);
            }
            entry->setProperty("note",row.getProperty("note",{}));entry->setProperty("owner",id);gains.add(owned);
        }
        out.getChildFile("mixer-edge-gains.json").replaceWithText(juce::JSON::toString(juce::var(gains)));
        std::map<juce::String,juce::String> owners;
        for(const auto& row:gains)owners[row.getProperty("note",{}).toString()]=row.getProperty("owner",{}).toString();
        if(juce::SystemStats::getEnvironmentVariable("HACHI_SEAM_VC_TAPS",{})=="1")
        {
            // Bounded dry/wet diagnostic for whole VC owners, not just their
            // mixed overlap. Keep the exact per-owner clock in scope.json.
            juce::Array<juce::var> vcTaps;
            const auto trace=engine.diagnosticMld5SourceSessions();
            std::map<juce::String,juce::var> requests;
            if(const auto* rows=trace.getArray())for(const auto& row:*rows)
                if(row.getProperty("assignment",{}).toString()=="virtual-processed-owner-mix")
                    requests[row.getProperty("clip",{}).toString()]=row;
            for(const auto& route:routes)if(const auto* members=route.getProperty("members",{}).getArray())for(const auto& member:*members)
            {
                if(vcTaps.size()>=16||!bool(member.getProperty("transition",false)))continue;
                const auto a=double(member.getProperty("from",0.)),b=double(member.getProperty("to",0.));
                if(a<from||b>to||b-a<.025||b-a>.1)continue;
                const auto note=member.getProperty("note",{}).toString();
                const auto owner=owners.find(note);if(owner==owners.end())continue;
                const auto start=std::ceil(a*48000.)/48000.;const auto count=int(std::floor((b-start)*48000.));
                const auto wet=engine.diagnosticWeightedOwnerWindow(owner->second,start,count,false);
                if(wet.empty())continue;
                const auto mask=engine.diagnosticPeriodicOwnerWindow(owner->second,start,count);
                juce::var value(new juce::DynamicObject());auto* row=value.getDynamicObject();
                row->setProperty("note",note);row->setProperty("start",start);row->setProperty("end",b);
                juce::Array<juce::var> samples,periodic;
                for(auto x:wet)samples.add(x);for(auto x:mask)periodic.add(int(x));
                row->setProperty("wet",samples);row->setProperty("periodic",periodic);
                if(const auto r=requests.find(owner->second);r!=requests.end())
                {
                    row->setProperty("request",r->second);
                    if(note==juce::SystemStats::getEnvironmentVariable("HACHI_SEAM_VC_FACTOR_NOTE",{}))
                    {
                        // Direct DSP factor test, separate from the full engine
                        // witness above. Require the same source crop and controls.
                        const auto& rr=r->second;
                        juce::AudioFormatManager formats;formats.registerBasicFormats();
                        auto reader = backend::openProjectReader(formats, juce::File(rr.getProperty("file",{}).toString()));
                        if(!reader)return fail("Cannot read VC factor source");
                        const auto offset=juce::int64(std::llround(double(rr.getProperty("sourceStart",0.))*reader->sampleRate));
                        const auto seconds=double(rr.getProperty("sourceEnd",0.))-double(rr.getProperty("sourceStart",0.));
                        const int n=int(std::llround(seconds*reader->sampleRate));
                        if(offset<0||n<1||n>reader->sampleRate||offset+n>reader->lengthInSamples||reader->numChannels>2)return fail("VC factor source outside bounded crop");
                        juce::AudioBuffer<float> pcm(int(reader->numChannels),n);
                        if(!reader->read(&pcm,0,n,offset,true,true))return fail("Cannot decode VC factor crop");
                        backend::Mld5RenderRequest probe;probe.input=&pcm;probe.sampleRate=reader->sampleRate;
                        const juce::var projectedRow=[&]() -> juce::var {
                            for(const auto& v:*rows)if(v.getProperty("note",{}).toString()==note)return v.getProperty("projected",{});
                            return {};
                        }();
                        probe.framePeriodMs=double(projectedRow.getProperty("frameMs",5.));
                        const auto clock=projectedRow.getProperty("clock",{});
                        if(const auto* points=clock.getArray())for(const auto& k:*points)
                            if(const auto* pair=k.getArray();pair&&pair->size()==2)probe.timeMap.push_back({double((*pair)[0]),double((*pair)[1])});
                        if(probe.timeMap.size()<2)return fail("VC factor test requires clock evidence");
                        const auto source=rr.getProperty("sourceMidi",{}),target=rr.getProperty("targetMidi",{});
                        if(const auto* values=source.getArray())for(const auto& x:*values)probe.sourceMidi.push_back(float(x));
                        if(const auto* values=target.getArray())for(const auto& x:*values)probe.targetMidi.push_back(float(x));
                        const auto duration=double(rr.getProperty("targetEnd",0.))-double(rr.getProperty("targetStart",0.));
                        probe.targetSamples=int(std::llround(duration*probe.sampleRate));
                        probe.mld5UseNativeGrid=bool(rr.getProperty("mld5UseNativeGrid",false));
                        juce::var variants(new juce::DynamicObject());auto* v=variants.getDynamicObject();
                        v->setProperty("rate",probe.sampleRate);v->setProperty("start",rr.getProperty("targetStart",0.));
                        for(const auto* mode:{"as-requested","unity-pitch","affine","remeasured-period"})
                        {
                            auto test=probe;
                            if(juce::String(mode)=="unity-pitch")test.targetMidi=test.sourceMidi;
                            if(juce::String(mode)=="affine")
                            {
                                test.timeMap={probe.timeMap.front(),probe.timeMap.back()};
                                // Reproject measured source F0 to the affine clock; leave intended target unchanged.
                                const auto fact=projectedRow.getProperty("fileMidiAtSameClock",{});
                                const auto* values=fact.getArray();
                                if(!values||values->size()!=int(test.sourceMidi.size()))return fail("VC factor source facts unavailable");
                                for(std::size_t j=0;j<test.sourceMidi.size();++j)
                                {
                                    const auto t=j*test.framePeriodMs*.001;
                                    const auto a=test.timeMap.front(),b=test.timeMap.back();
                                    const auto s=a.sourceSeconds+(t-a.targetSeconds)*(b.sourceSeconds-a.sourceSeconds)/(b.targetSeconds-a.targetSeconds);
                                    const auto next=std::upper_bound(probe.timeMap.begin(),probe.timeMap.end(),s,[](double x,const auto& k){return x<k.sourceSeconds;});
                                    const auto k=std::clamp(std::distance(probe.timeMap.begin(),next),std::ptrdiff_t(1),std::ptrdiff_t(probe.timeMap.size()-1));
                                    const auto x=probe.timeMap[std::size_t(k-1)],y=probe.timeMap[std::size_t(k)];
                                    const auto old=x.targetSeconds+(s-x.sourceSeconds)*(y.targetSeconds-x.targetSeconds)/(y.sourceSeconds-x.sourceSeconds);
                                    const auto index=std::clamp(old*1000./test.framePeriodMs,0.,double(values->size()-1));
                                    const int i=int(index),ii=std::min(i+1,values->size()-1);
                                    const auto lo=float((*values)[i]),hi=float((*values)[ii]);
                                    test.sourceMidi[j]=test.sourceMidi[j]>0.f&&lo>0.f&&hi>0.f?lo+float(index-i)*(hi-lo):0.f;
                                }
                            }
                            if(juce::String(mode)=="remeasured-period")
                            {
                                juce::Array<juce::var> estimates;
                                for(std::size_t j=0;j<test.sourceMidi.size();++j)
                                {
                                    const auto original=test.sourceMidi[j];
                                    if(original<=0.f||j>=test.targetMidi.size()||test.targetMidi[j]<=0.f){estimates.add(juce::var{});continue;}
                                    const auto t=j*test.framePeriodMs*.001;
                                    const auto next=std::upper_bound(test.timeMap.begin(),test.timeMap.end(),t,[](double x,const auto& k){return x<k.targetSeconds;});
                                    const auto k=std::clamp(next-test.timeMap.begin(),std::ptrdiff_t(1),std::ptrdiff_t(test.timeMap.size()-1));
                                    const auto a=test.timeMap[std::size_t(k-1)],b=test.timeMap[std::size_t(k)];
                                    const auto at=a.sourceSeconds+(t-a.targetSeconds)*(b.sourceSeconds-a.sourceSeconds)/(b.targetSeconds-a.targetSeconds);
                                    const int center=int(std::llround(at*test.sampleRate));
                                    const double expected=test.sampleRate/(440.*std::exp2((original-69.)/12.));
                                    const int low=std::max(2,int(expected*.88)),high=int(std::ceil(expected*1.14)),half=int(expected*1.5);
                                    if(center-half-high/2<0||center+half+(high+1)/2>=n){estimates.add(juce::var{});continue;}
                                    const auto score=[&](int lag)
                                    {
                                        double sx=0,sy=0,xx=0,yy=0,xy=0;
                                        for(int i=center-half;i<center+half;++i)
                                        {
                                            const int j0=i-lag/2;
                                            const double x=pcm.getSample(0,j0),y=pcm.getSample(0,j0+lag);
                                            sx+=x;sy+=y;xx+=x*x;yy+=y*y;xy+=x*y;
                                        }
                                        xx-=sx*sx/(2*half);yy-=sy*sy/(2*half);xy-=sx*sy/(2*half);
                                        return std::min(xx,yy)>1.e-4?xy/std::sqrt(xx*yy):0.;
                                    };
                                    double best=0.;int lag=0;
                                    for(int i=low;i<=high;++i)if(const auto v=score(i);v>best){best=v;lag=i;}
                                    if(best<.94||lag<=low||lag>=high){estimates.add(juce::var{});continue;}
                                    const auto l=score(lag-1),r=score(lag+1),den=l+r-2*best;
                                    const auto period=lag+(den<-1.e-9?std::clamp(.5*(l-r)/den,-.5,.5):0.);
                                    test.sourceMidi[j]=original+float(12.*std::log2(expected/period));
                                    estimates.add(test.sourceMidi[j]);
                                }
                                v->setProperty("remeasuredSourceMidi",estimates);
                            }
                            juce::String dspError;
                            const auto sound=backend::Mld5Renderer{}.render(test,&dspError);
                            if(sound.getNumSamples()!=test.targetSamples)return fail("VC factor DSP: "+dspError);
                            juce::Array<juce::var> mono;
                            for(int i=0;i<sound.getNumSamples();++i)mono.add(sound.getSample(0,i));
                            v->setProperty(mode,mono);
                        }
                        row->setProperty("factor",variants);
                    }
                }
                vcTaps.add(value);
            }
            out.getChildFile("vc-owner-taps.json").replaceWithText(juce::JSON::toString(juce::var(vcTaps),true));
        }
        juce::Array<juce::var> overlap, ownerTaps, installedPhasePairs;
        const auto phaseTrial=juce::SystemStats::getEnvironmentVariable("HACHI_SEAM_ENGINE_PHASE_TRIAL",{}).trim();
        const auto tapAtText=juce::SystemStats::getEnvironmentVariable("HACHI_SEAM_OWNER_TAP_AT",{}).trim();
        const auto tapAt=tapAtText.isNotEmpty()?tapAtText.getDoubleValue():-1.;
        // Capture an entire processed owner before and after handover gain.
        // Use the existing bounded mixer probes; no alternate decoder or crop.
        const auto tapOwner=juce::SystemStats::getEnvironmentVariable("HACHI_SEAM_TAP_OWNER_ID",{}).trim();
        if(tapOwner.isNotEmpty())
        {
            if(tapAt<from||tapAt>=to)return fail("Owner tap must start inside the diagnostic range");
            const int frames=int(std::min(48000.,std::floor((to-tapAt)*48000.)));
            juce::Array<juce::var> channels;
            for(bool weighted:{false,true})
            {
                juce::Array<juce::var> samples;
                for(int i=0;i<frames;i+=4800)
                {
                    const int n=std::min(4800,frames-i);
                    const auto block=engine.diagnosticWeightedOwnerWindow(tapOwner,tapAt+i/48000.,n,weighted);
                    if(int(block.size())!=n)return fail("Requested owner is absent or not rendered");
                    for(float sample:block)samples.add(sample);
                }
                channels.add(juce::var(samples));
            }
            if(!out.getChildFile("owner-pair.json").replaceWithText(juce::JSON::toString(juce::var(channels),true)))
                return fail("Could not write owner taps");
        }
        for(const auto& route:routes)if(const auto* edges=route.getProperty("handovers",{}).getArray())for(const auto& edge:*edges)
        {
            const auto a=double(edge.getProperty("from",0.)),b=double(edge.getProperty("to",0.));
            if(b-a<.004||a<from||b>to)continue;
            const auto left=owners.find(edge.getProperty("left",{}).toString()),right=owners.find(edge.getProperty("right",{}).toString());
            if(left==owners.end()||right==owners.end()||left->second==right->second)continue;
            if(backend=="mld5"&&tapAt>=a&&tapAt<b
                &&juce::SystemStats::getEnvironmentVariable("HACHI_SEAM_TEST_HANDOVER_SUPPORT",{})=="1")
                for(const auto& next:*edges)
                {
                    if(std::abs(double(next.getProperty("from",0.))-b)>1.e-8
                        ||next.getProperty("left",{}).toString()!=edge.getProperty("right",{}).toString())continue;
                    const auto incoming=owners.find(next.getProperty("right",{}).toString());
                    if(incoming==owners.end())continue;
                    const auto length=engine.diagnosticInstallMld5HandoverSupport(left->second,right->second,incoming->second,b);
                    if(length>0)out.getChildFile("support-trial.txt").replaceWithText(juce::String(b,15)+"\n"+juce::String(length)+"\n");
                }
            if(tapAt>=a&&tapAt<b&&ownerTaps.size()<4)
            {
                constexpr int rate=48000;
                const auto start=std::floor((a-.004)*rate)/rate;
                const auto postroll=juce::jlimit(.004,.075,juce::SystemStats::getEnvironmentVariable("HACHI_SEAM_OWNER_TAP_POSTROLL_SECONDS",{}).getDoubleValue());
                 const auto count=std::min(4800,int(std::ceil((std::min(to,b+postroll)-start)*rate)));
                auto* tap=new juce::DynamicObject;juce::var hold(tap);
                tap->setProperty("start",start);tap->setProperty("edge",edge);tap->setProperty("sampleRate",rate);
                const auto capture=[&](const char* key,const juce::String& id,bool weighted)
                {
                    juce::Array<juce::var> samples;
                    for(const auto value:engine.diagnosticWeightedOwnerWindow(id,start,count,weighted))samples.add(juce::var(value));
                    tap->setProperty(key,samples);
                };
                capture("leftRaw",left->second,false);capture("rightRaw",right->second,false);
                capture("leftWeighted",left->second,true);capture("rightWeighted",right->second,true);
                const auto capturePeriodic=[&](const char* key,const juce::String& id)
                {
                    juce::Array<juce::var> mask;
                    for(const auto value:engine.diagnosticPeriodicOwnerWindow(id,start,count))mask.add(int(value));
                    tap->setProperty(key,mask);
                };
                capturePeriodic("leftPeriodic",left->second);capturePeriodic("rightPeriodic",right->second);
                ownerTaps.add(hold);
            }
            if(backend=="mld5"&&(phaseTrial=="all"||(phaseTrial=="1"&&tapAt>=a&&tapAt<b)))
            {
                if(engine.diagnosticInstallMld5PhasePair(left->second,right->second,a,b))
                {
                    installedPhasePairs.add(edge);
                    stage("Diagnostic engine phase pair installed");
                }
                else if(phaseTrial=="1")stage("Diagnostic engine phase pair declined");
            }
            constexpr int samples=192;
            for(const auto fraction:{.25,.5,.75})
            {
                const auto time=a+(b-a)*fraction;
                const auto l=engine.diagnosticWeightedOwnerWindow(left->second,time-.002,samples);
                const auto r=engine.diagnosticWeightedOwnerWindow(right->second,time-.002,samples);
                if(l.size()!=samples||r.size()!=samples)continue;
                double ll=0,rr=0,lr=0;
                for(int i=0;i<samples;++i){ll+=double(l[i])*l[i];rr+=double(r[i])*r[i];lr+=double(l[i])*r[i];}
                if(std::min(ll,rr)<1.e-10)continue;
                auto* row=new juce::DynamicObject;juce::var hold(row);
                row->setProperty("time",time);row->setProperty("edge",edge);row->setProperty("leftRms",std::sqrt(ll/samples));row->setProperty("rightRms",std::sqrt(rr/samples));
                row->setProperty("correlation",lr/std::sqrt(ll*rr));
                row->setProperty("combinedRelativeToIncoherentDb",10.*std::log10(std::max(1.e-12,(ll+rr+2.*lr)/(ll+rr))));
                // A constant-lag fit is diagnostic only. Test the same lag on
                // both halves of the window, so one transient cannot masquerade
                // as a reproducible phase match. Never move source or target time.
                constexpr int radius=144;
                const auto rawL=engine.diagnosticWeightedOwnerWindow(left->second,time-.002,samples,false);
                const auto rawR=engine.diagnosticWeightedOwnerWindow(right->second,time-.002-radius/48000.,samples+2*radius,false);
                if(rawL.size()==samples&&rawR.size()==samples+2*radius)
                {
                    const auto fit=[&](int lag,int begin,int end)
                    {
                        double xx=0,yy=0,xy=0,xs=0,ys=0;
                        for(int i=begin;i<end;++i)
                        {
                            const double x=rawL[i],y=rawR[i+radius+lag];
                            xx+=x*x;yy+=y*y;xy+=x*y;xs+=x;ys+=y;
                        }
                        const double n=end-begin;
                        xx-=xs*xs/n;yy-=ys*ys/n;xy-=xs*ys/n;
                        return xx>1.e-10&&yy>1.e-10?xy/std::sqrt(xx*yy):0.;
                    };
                    const auto zero=fit(0,0,samples);
                    double best=zero;int lag=0;
                    for(int candidate=-radius;candidate<=radius;++candidate)
                        if(const auto score=fit(candidate,0,samples);score>best){best=score;lag=candidate;}
                    row->setProperty("rawCorrelation",zero);
                    row->setProperty("bestLagSamples",lag);
                    row->setProperty("bestLagCorrelation",best);
                    row->setProperty("bestLagWorstHalf",std::min(fit(lag,0,samples/2),fit(lag,samples/2,samples)));
                    // Hold the inferred phase fixed and validate it on two
                    // disjoint 2 ms side windows. They were not used to fit.
                    const auto centered=[&](double start)
                    {
                        constexpr int side=96;
                        if(start<a||start+(side+std::abs(lag))/48000.>b||start+std::min(0,lag)/48000.<a)
                            return std::optional<double>{};
                        const auto x=engine.diagnosticWeightedOwnerWindow(left->second,start,side,false);
                        const auto y=engine.diagnosticWeightedOwnerWindow(right->second,start+lag/48000.,side,false);
                        if(x.size()!=side||y.size()!=side)return std::optional<double>{};
                        double xx=0,yy=0,xy=0,xs=0,ys=0;
                        for(int i=0;i<side;++i){xx+=double(x[i])*x[i];yy+=double(y[i])*y[i];xy+=double(x[i])*y[i];xs+=x[i];ys+=y[i];}
                        xx-=xs*xs/side;yy-=ys*ys/side;xy-=xs*ys/side;
                        if(std::min(xx,yy)<1.e-7)return std::optional<double>{};
                        return std::optional<double>{xy/std::sqrt(xx*yy)};
                    };
                    const auto before=centered(time-.004),after=centered(time+.002);
                    row->setProperty("lagHeldBefore",before?juce::var(*before):juce::var{});
                    row->setProperty("lagHeldAfter",after?juce::var(*after):juce::var{});
                }
                overlap.add(hold);
            }
        }
        if(phaseTrial.isNotEmpty())out.getChildFile("installed-phase-pairs.json").replaceWithText(juce::JSON::toString(juce::var(installedPhasePairs),true));
        if(!ownerTaps.isEmpty())out.getChildFile("mixer-owner-taps.json").replaceWithText(juce::JSON::toString(juce::var(ownerTaps),true));
        out.getChildFile("mixer-overlap-correlation.json").replaceWithText(juce::JSON::toString(juce::var(overlap)));
    }
    if(!engine.exportWav(out.getChildFile("render.wav"),error,{},from,to))return fail(error);
    if(juce::SHA256(input).toHexString()!=originalSHA)return fail("Input project changed during read-only diagnostic");
    stage("SUCCESS exact range WAV exported; original input SHA unchanged");return 0;
}
}
