#pragma once
#include "../NativeAutomaticMaterial.h"
#include "../OttoMaterialIO.h"
#include "../NativeCrossfade.h"
#include <iostream>

namespace hachi
{
inline bool runManualMaterialJoinSmoke(const juce::File& output)
{
    using Auto=NativeAutomaticMaterial;
    const auto library=output.getChildFile("library-"+juce::Uuid().toString());
    if(library.createDirectory().failed())return false;
    juce::String error;
    const auto check=[&](const char* name,bool ok){std::cout<<name<<"="<<ok<<" "<<error.toStdString()<<std::endl;return ok;};
    auto wav=[&](const juce::File& file,int hz){
        juce::AudioBuffer<float> pcm(1,16000);
        for(int i=0;i<16000;++i)pcm.setSample(0,i,float(.25*std::sin(i*juce::MathConstants<double>::twoPi*hz/16000.)));
        juce::WavAudioFormat fmt;auto out=file.createOutputStream();if(!out)return false;
        std::unique_ptr<juce::AudioFormatWriter> w(fmt.createWriterFor(out.release(),16000,1,16,{},0));
        return w&&w->writeFromAudioSampleBuffer(pcm,0,16000);};
    const auto phrase=library.getChildFile("original.wav"),newTa=library.getChildFile("new.wav"),donors=library.getChildFile("bridge.wav");
    if(!wav(phrase,225)||!wav(newTa,270)||!wav(donors,400))return false;
    const auto row=[](juce::String rec,juce::String name,double a,double b,juce::String next={},bool vc=false)
    { SampleRegionSetting s;s.name=s.materialRegionId=name;s.materialAudioId=rec;s.regionStartSeconds=a;s.regionEndSeconds=b;
      s.alignmentSeconds=vc?(a+b)*.5:a;s.connectedNextRegionId=next;s.pronunciationKind=vc?PronunciationKind::transition:PronunciationKind::normal;return s; };
    std::vector<SampleRegionSetting> old={row("old","wa",0,.3,"ta"),row("old","ta",.3,.6,"shi"),row("old","shi",.6,.9)};
    const std::vector<SampleRegionSetting> chosen={row("new","ta",.05,.42),row("new","ka",.49,.85)};
    const std::vector<SampleRegionSetting> bank={row("bank","wa",0,.18,"a_t"),row("bank","a_t",.18,.24,"ta",true),
        row("bank","ta",.24,.52,"a_s"),row("bank","a_s",.52,.60,"shi",true),row("bank","shi",.60,.88)};
    OttoMaterialIO::Document d;d.audio={{"old",phrase.getFileName(),old},{"new",newTa.getFileName(),chosen},{"bank",donors.getFileName(),bank}};
    if(!check("manifest",OttoMaterialIO::saveDocument(library.getChildFile("otto.ini"),d,error)))return false;
    auto catalog=Auto::Catalog::index({{library}});
    const auto selected=std::find_if(catalog.entries.begin(),catalog.entries.end(),[&](const auto& e){return e.audio==newTa&&e.alias=="ta";});
    if(!check("candidate_index",catalog.ok()&&selected!=catalog.entries.end()))return false;
    ProjectModel initial;
    const auto trackId=initial.addTrack("voice",true);
    const auto clipId=initial.addMaterialPronunciations(phrase,old,{"wa","ta","shi"},.2,trackId,error);
    if(!check("import_physical_chain",clipId.isNotEmpty()))return false;
    const auto before=initial.snapshot();
    auto& clip=before.tracks.front().clips.front();
    const auto targetId=clip.notes[1].id;
    const auto prepare=[&](ProjectModel& m,Auto::ManualEdit& edit,const auto& available){
        return Auto::prepareManual(m.snapshot(),m.revisionNumber(),targetId,*selected,chosen,available,edit,error);};
    ProjectModel model;model.resetDocument(before);
    const auto original=model.contentFingerprint();
    Auto::ManualEdit edit;
    if(!check("worker_prepares_without_mutation",prepare(model,edit,catalog.entries)&&model.contentFingerprint()==original)
       ||!check("one_apply",Auto::commitManual(model,edit,error)))return false;
    const auto ref=std::make_shared<std::vector<NativeSourcePitchPoint>>();
    for(int i=0;i<100;++i)ref->push_back({.005+i*.01,65,65,true});
    for(const auto& ticket:edit.tickets)model.completeMaterialSourceAnalysis(ticket,{},error,ref);
    auto after=model.snapshot();
    const auto inspect=[&](const ProjectData& data){
        const auto& t=data.tracks.front();
        std::set<juce::String> aliases; int physical=0;
        for(const auto& c:t.clips)for(const auto& n:c.notes)if(n.materialBridgeLeft.isNotEmpty())
        {
            aliases.insert(n.materialBoundAlias);
            if(c.sourceFile==donors&&c.nativeSourcePitch&&c.nativeSourcePitch->size()==100&&!c.muted
                &&!n.pitchControlPoints.empty()&&n.durationSeconds==c.durationSeconds)++physical;
        }
        return physical==2 && aliases==std::set<juce::String>{"a_s","a_t"};};
    if(!check("both_real_transitions_audible",!edit.missingBridge&&inspect(after)))return false;
    if(!check("neighbour_note_timing_preserved",after.tracks[0].clips[0].notes[0].id==clip.notes[0].id &&
        after.tracks[0].clips[0].notes[2].id==clip.notes[2].id && after.tracks[0].clips[0].notes[2].startSeconds==clip.notes[2].startSeconds))return false;
    if(!check("real_overlap_mixer",nativeCrossfadesFor(after.tracks.front()).size()>=4))return false;
    const auto persisted=output.getChildFile("manual-join.hjpx"); ProjectModel reopened;
    if(!check("save_reopen",model.save(persisted,error)&&reopened.load(persisted,error)&&inspect(reopened.snapshot())))return false;
    Auto::ManualEdit repeat;
    if(!check("repeat_keeps_donors",prepare(reopened,repeat,catalog.entries)&&Auto::commitManual(reopened,repeat,error)&&inspect(reopened.snapshot())))return false;
    const auto ka=std::find_if(catalog.entries.begin(),catalog.entries.end(),[&](const auto& e){return e.audio==newTa&&e.alias=="ka";});
    Auto::ManualEdit changedAlias;
    if(!check("different_pronunciation_removes_incompatible_generated_donors",ka!=catalog.entries.end()
        &&Auto::prepareManual(reopened.snapshot(),reopened.revisionNumber(),targetId,*ka,chosen,catalog.entries,changedAlias,error)
        &&changedAlias.missingBridge&&changedAlias.removedClips.size()==2&&Auto::commitManual(reopened,changedAlias,error)
        &&reopened.snapshot().tracks[0].clips.size()==1 && reopened.undo()&&inspect(reopened.snapshot())))return false;
    reopened.removeNote(targetId);
    const auto removed=reopened.snapshot();
    if(!check("removing_endpoint_removes_generated_audio",std::none_of(removed.tracks[0].clips.begin(),removed.tracks[0].clips.end(),
        [](const auto& c){return c.sourceFile.getFileName()=="bridge.wav";})))return false;
    if(!check("one_undo",model.undo()&&model.contentFingerprint()==original&&!model.canUndo()))return false;
    auto grouped=before;
    grouped.tracks.front().nativeVirtualGroups.push_back({"connected",{clip.notes.front().id,targetId,clip.notes.back().id},true});
    model.resetDocument(grouped);
    if(!check("virtual_group_swap",prepare(model,edit,catalog.entries)&&Auto::commitManual(model,edit,error)))return false;
    for(const auto& ticket:edit.tickets)model.completeMaterialSourceAnalysis(ticket,{},error,ref);
    const auto ensemble=model.snapshot();
    if(!check("virtual_route_uses_five_actual_sources",inspect(ensemble)&&ensemble.tracks[0].nativeVirtualGroups[0].enabled
        &&ensemble.tracks[0].nativeVirtualGroups[0].orderedNoteIds.size()==5))return false;
    if(!check("group_fixture",model.save(output.getChildFile("manual-join-group.hjpx"),error)))return false;
    auto separated=before;
    auto& separateClips=separated.tracks.front().clips;
    separateClips.clear();
    for(size_t i=0;i<clip.notes.size();++i)
    {
        auto part=clip;
        auto n=clip.notes[i];
        part.id="physical-"+juce::String(int(i));
        part.startSeconds=clip.startSeconds+n.startSeconds;
        part.sourceOffsetSeconds=n.nativeSourceStartSeconds;
        part.durationSeconds=part.sourceDurationSeconds=n.durationSeconds;
        part.audioStartSeconds=0;part.audioDurationSeconds=-1;
        part.sourceTimeMap={{0,0},{part.durationSeconds,part.sourceDurationSeconds}};
        n.startSeconds=0;n.nativeIndependentPitch=true;
        n.pitchControlPoints={{-.04,64},{.11,67},{n.durationSeconds+.02,62}};
        part.notes={n};part.parts.clear();part.glideConnectedFromPrevious=i>0;part.glideConnectedToNext=i+1<clip.notes.size();
        separateClips.push_back(std::move(part));
    }
    model.resetDocument(separated);
    if(!check("independent_glide_sources_swapped",prepare(model,edit,catalog.entries)&&Auto::commitManual(model,edit,error)))return false;
    for(const auto& ticket:edit.tickets)model.completeMaterialSourceAnalysis(ticket,{},error,ref);
    auto linked=model.snapshot();
    const auto& rebound=linked.tracks[0].clips[1];
    const auto& handles=rebound.notes.front().pitchControlPoints;
    if(!check("independent_handles_and_external_glides_preserved",inspect(linked)&&!rebound.parts.empty()
        &&rebound.parts.front().glideConnectedFromPrevious && rebound.parts.back().glideConnectedToNext
        && handles.size()==3 && handles.front().timeSeconds==-.04 && handles[1].targetMidi==67))return false;
    auto independent=before;independent.nativeConnections.clear();
    for(auto& n:independent.tracks[0].clips[0].notes){n.materialConnectedNextRegionId.clear();n.connectedToNext=n.connectedToPrevious=false;}
    model.resetDocument(independent);
    if(!check("adjacency_does_not_create_join",prepare(model,edit,catalog.entries)&&Auto::commitManual(model,edit,error)&&model.snapshot().tracks[0].clips.size()==1))return false;
    auto onlyVirtual=independent;
    onlyVirtual.tracks[0].nativeVirtualGroups.push_back({"optional",{clip.notes[0].id,targetId,clip.notes[2].id},false});
    model.resetDocument(onlyVirtual);
    if(!check("disabled_virtual_only_creates_no_audio",prepare(model,edit,catalog.entries)&&!edit.missingBridge&&Auto::commitManual(model,edit,error)
        &&model.snapshot().tracks[0].clips.size()==1))return false;
    onlyVirtual.tracks[0].nativeVirtualGroups[0].enabled=true;model.resetDocument(onlyVirtual);
    if(!check("enabled_virtual_only_repairs_both_sides",prepare(model,edit,catalog.entries)&&Auto::commitManual(model,edit,error)))return false;
    for(const auto& ticket:edit.tickets)model.completeMaterialSourceAnalysis(ticket,{},error,ref);
    auto enabled=model.snapshot();
    if(!check("optional_audio_enabled",inspect(enabled)))return false;
    enabled.tracks[0].nativeVirtualGroups[0].enabled=false;
    model.resetDocument(enabled);
    const auto disabled=model.snapshot();
    if(!check("optional_audio_silent_after_disable",disabled.tracks[0].clips.size()==3&&disabled.tracks[0].nativeVirtualGroups[0].orderedNoteIds.size()==5
        &&disabled.tracks[0].clips[1].muted&&disabled.tracks[0].clips[2].muted&&nativeCrossfadesFor(disabled.tracks[0]).empty()))return false;
    independent.nativeConnections=before.nativeConnections;
    for(auto& link:independent.nativeConnections)link.type="pitch-portamento";
    model.resetDocument(independent);
    if(!check("pitch_only_portamento_does_not_splice_audio",!independent.nativeConnections.empty()&&prepare(model,edit,catalog.entries)
        &&!edit.missingBridge&&Auto::commitManual(model,edit,error)&&model.snapshot().tracks[0].clips.size()==1))return false;
    model.resetDocument(before);
    const std::vector<Auto::Catalog::Entry> noDonor{*selected};
    return check("unavailable_donor_keeps_artist_choice",prepare(model,edit,noDonor)&&edit.missingBridge&&Auto::commitManual(model,edit,error)
        &&model.snapshot().tracks[0].clips.size()==1);
}
}
