#pragma once
#include <iostream>
namespace hachi {
// Exercise the real scheduler and file codec against a pending import fixture.
// Never edit the input or reuse a destination, even if the test fails.
void MainComponent::diagnosticResumeAnalysis(const juce::File& input,const juce::File& folder,
    std::function<void(bool)> done,int poll)
{
    juce::String error;
    if(poll==0)
    {
        stopTimer();pianoRoll.setReadsVoicebankInBackground(false);
        if(folder.exists()||folder.createDirectory().failed()||!project.load(input,error))
        {std::cout<<error<<std::endl;done(false);return;}
        scheduleNativeTrimSourceAnalysis(project.snapshot());
        if(!pendingNativeAnalyses){done(false);return;}
    }
    if(pendingNativeAnalyses || !nativeAnalysisRetryScheduled.empty())
    {
        if(poll%100==0)std::cout<<"progress="<<nativeAnalysisProgress<<std::endl;
        if(poll>9000){done(false);return;}
        juce::Timer::callAfterDelay(100,[this,input,folder,done,poll]{diagnosticResumeAnalysis(input,folder,done,poll+1);});
        return;
    }
    std::cout<<lastNativeAnalysisTrace<<std::endl;
    const auto output=folder.getChildFile("analysed.hjpx");
    ProjectModel original,reopened;
    if(output.exists()||!project.save(output,error)||!reopened.load(output,error)||!original.load(input,error))
    {std::cout<<error<<std::endl;done(false);return;}
    const auto before=original.snapshot(),after=reopened.snapshot();
    int restored=0;
    for(const auto& t:before.tracks)for(const auto& c:t.clips)if(c.needsNativeSegmentation())
    {
        bool found=false;
        for(const auto& track:after.tracks)if(track.id==t.id)for(const auto& clip:track.clips)if(clip.id==c.id)
        {
            found=!clip.notes.empty()&&!clip.nativeSegmentationPending&&clip.sourceFile==c.sourceFile
                &&clip.startSeconds==c.startSeconds&&clip.sourceOffsetSeconds==c.sourceOffsetSeconds
                &&clip.audioStartSeconds==c.audioStartSeconds&&clip.audioLength()==c.audioLength();
            for(const auto& n:clip.notes)found&=n.startSeconds>=c.audioStartSeconds-1.e-6
                &&n.startSeconds+n.durationSeconds<=c.audioStartSeconds+c.audioLength()+1.e-6;
        }
        if(!found){done(false);return;}
        ++restored;
    }
    std::cout<<"restored_placements="<<restored<<std::endl;
    done(restored>0);
}

void MainComponent::diagnosticAnalysisDelivery(const juce::File& folder,std::function<void(bool)> done)
{
    stopTimer();pianoRoll.setReadsVoicebankInBackground(false);
    if(folder.exists()||folder.createDirectory().failed()){done(false);return;}
    ClipData c;c.id="source";c.durationSeconds=c.sourceDurationSeconds=1.;c.sourceFile=folder.getChildFile("source.wav");
    {
        juce::WavAudioFormat wav;auto stream=c.sourceFile.createOutputStream();if(!stream){done(false);return;}
        std::unique_ptr<juce::AudioFormatWriter> w(wav.createWriterFor(stream.release(),8000,1,16,{},0));
        juce::AudioBuffer<float> pcm(1,8000);pcm.clear();if(!w||!w->writeFromAudioSampleBuffer(pcm,0,8000)){done(false);return;}
    }
    ProjectData d;TrackData t;t.id="track";t.trackType=TrackType::hachi;t.pitchAlgorithm=PitchAlgorithm::mld5;t.compose=true;t.clips={c};d.tracks={t};
    auto destination=t;destination.id="material";destination.compose=false;destination.referenceOnly=true;destination.clips.clear();
    auto backing=t;backing.id="backing";backing.accompaniment=true;backing.clips[0].id="accompaniment";
    auto scenario=d;scenario.tracks.push_back(destination);scenario.tracks.push_back(backing);project.resetDocument(scenario);
    auto task=std::make_shared<NativeAnalysisTask>();task->key="delivery";task->document=project.documentIdentity();task->file=c.sourceFile;
    task->failureKey=nativeAnalysisEpisodeKey(task->file,task->document);
    task->fingerprint=juce::SHA256(c.sourceFile).toHexString();task->accepting=false;task->recipients.push_back({c.id,c,{}});
    nativeAnalysisTasks[task->key]=task;++pendingNativeAnalyses;
    NoteData n;n.id="detector";n.durationSeconds=1;n.midiNote=n.sourceMidiCenter=60;n.sourcePitchMeasured=true;n.contour={{0,0,0,true},{1,0,0,true}};
    auto facts=std::make_shared<const std::vector<NoteData>>(std::vector<NoteData>{n});
    auto passed=std::make_shared<bool>(true);const auto check=[passed](const char* name,bool pass){*passed&=pass;std::cout<<name<<'='<<pass<<std::endl;};
    const auto duplicate=[&](double at){std::map<juce::String,juce::String> ids;const auto id=project.duplicateClip(c.id,at,t.id,&ids);linkCopiedAnalysis(ids);return id;};
    const auto first=duplicate(2.);
    const auto raw=project.addAudioFile(c.sourceFile,1.,8.,t.id,nullptr,UtauMode::classic,false);
    task->accepting=true;
    scheduleNativeTrimSourceAnalysis(project.snapshot());
    task->accepting=false;
    const auto right=project.splitClip(raw,8.25);
    project.removeClip(raw);
    project.moveClips({right},1.,1);
    check("split_move_undo_redo",right.isNotEmpty()&&project.undo()&&project.redo());
    ProjectModel restored;juce::String error;
    const auto archive=folder.getChildFile("pending.hjpx");
    const bool loaded=project.save(archive,error)&&restored.load(archive,error);
    const auto saved=restored.snapshot();
    check("split_pending_roundtrip",loaded&&saved.tracks.size()==3&&saved.tracks[1].compose
        &&saved.tracks[1].clips.size()==1&&saved.tracks[1].clips[0].needsNativeSegmentation()
        &&!saved.tracks[2].clips[0].needsNativeSegmentation());
    scheduleNativeTrimSourceAnalysis(project.snapshot());
    check("reuse_frozen_segmentation",nativeAnalysisTasks.size()==1&&originalSourceAnalysisPending(right,c.sourceFile));
    deliverCopiedAnalysis(task,0,facts,[this,task,check,passed,done,facts,c,d,right](bool delivered,bool applied){
        const auto data=project.snapshot();std::set<juce::String> unique;
        for(const auto& clip:data.tracks[0].clips)if(!clip.notes.empty())unique.insert(clip.notes.front().id);
        check("two_batches_unique_notes",delivered&&applied&&unique.size()==4);
        const auto& moved=data.tracks[1].clips;
        check("split_retained_audio",moved.size()==1&&moved[0].id==right&&!moved[0].nativeSegmentationPending
            &&moved[0].notes.size()==1&&moved[0].notes[0].sourcePitchMeasured
            &&std::abs(moved[0].startSeconds-9.25)<1.e-6&&std::abs(moved[0].notes[0].durationSeconds-.75)<1.e-6
            &&std::abs(moved[0].notes[0].nativeSourceStartSeconds-.25)<1.e-6
            &&std::abs(moved[0].notes[0].nativeSourceEndSeconds-1.)<1.e-6);
        check("backing_not_segmented",data.tracks[2].clips[0].notes.empty());
        check("retired_once",nativeAnalysisTasks.empty()&&pendingNativeAnalyses==0);
        const auto abandon=[&](const char* key,bool cancel){
            task->key=key;task->cancelled=cancel;nativeAnalysisTasks[key]=task;++pendingNativeAnalyses;
            deliverCopiedAnalysis(task,0,facts,[check,key](bool ok,bool changed){check(key,!ok&&!changed);});
        };
        abandon("cancelled_delivery",true);project.resetDocument(d);abandon("replaced_document",false);
        check("stale_jobs_release_counter",nativeAnalysisTasks.empty()&&!pendingNativeAnalyses&&project.snapshot().tracks[0].clips[0].notes.empty());
        task->key="mutated";task->document=project.documentIdentity();nativeAnalysisTasks[task->key]=task;++pendingNativeAnalyses;
        c.sourceFile.appendText("changed");deliverCopiedAnalysis(task,0,facts,[this,check,done,passed](bool ok,bool changed){
            check("source_bytes_changed",!ok&&!changed&&nativeAnalysisTasks.empty()&&!pendingNativeAnalyses&&project.snapshot().tracks[0].clips[0].notes.empty());done(*passed);
        });
    });
    const auto second=duplicate(4.),third=duplicate(6.);
    check("copies_remain_pending_until_ack",pendingNativeAnalyses==1&&originalSourceAnalysisPending(first,c.sourceFile)
        &&originalSourceAnalysisPending(second,c.sourceFile)&&originalSourceAnalysisPending(third,c.sourceFile)&&task->recipients.size()==6);
}

bool MainComponent::diagnosticMaterialOwner(const juce::File& folder)
{
    stopTimer();if(folder.createDirectory().failed())return false;
    bool ok=true;
    const auto check=[&](const char* label,bool pass){ok&=pass;std::cout<<label<<'='<<pass<<std::endl;};
    ClipData first;first.id="one";first.durationSeconds=first.sourceDurationSeconds=2.;first.sourceFile=folder.getChildFile("first.wav");
    auto second=first;second.id="two";second.startSeconds=2.;second.audioStartSeconds=.25;second.audioDurationSeconds=1.5;
    second.sourceFile=folder.getChildFile("second.wav");second.sourceOffsetSeconds=1.;
    second.sourceTimeMap={{.25,0.},{.75,1.25},{1.75,2.}};
    for(auto file:{first.sourceFile,second.sourceFile}){
        juce::WavAudioFormat wav;auto out=file.createOutputStream();if(!out)return false;
        std::unique_ptr<juce::AudioFormatWriter> writer(wav.createWriterFor(out.release(),8000,1,16,{},0));
        juce::AudioBuffer<float> buffer(1,32000);buffer.clear();
        if(!writer||!writer->writeFromAudioSampleBuffer(buffer,0,32000))return false;
    }
    ClipData parent;parent.id="merged";parent.startSeconds=15.;parent.durationSeconds=4.;parent.parts={first,second};
    NoteData note;note.id="target";note.clipPartId=second.id;note.startSeconds=2.5;note.durationSeconds=.75;
    note.materialSourceStartSeconds=.1;note.materialSourceEndSeconds=3.7;
    parent.notes={note};TrackData track;track.id="t";track.trackType=TrackType::hachi;track.pitchAlgorithm=PitchAlgorithm::mld5;track.clips={parent};
    ProjectData data;data.tracks={track};project.resetDocument(data);
    const auto resolve=[&](double a,double b,const juce::String& variant,const juce::String& region){
        bool seen=false;
        resolveSelectedMaterial("target",[&](auto file,auto,auto pronunciation,auto audioId,auto range){
            seen=file==second.sourceFile&&pronunciation==region&&audioId==variant
                &&std::abs(range.getStart()-a)<1.e-8&&std::abs(range.getEnd()-b)<1.e-8;
        });return seen;
    };
    const auto revision=project.revisionNumber();
    check("parent_offset_and_child_nonlinear_clock",resolve(1.625,2.625,{},{}));
    check("navigation_does_not_edit_or_publish",revision==project.revisionNumber()&&!project.canUndo()&&!folder.getChildFile("otto.ini").exists());
    auto& n=data.tracks[0].clips[0].notes[0];n.nativeScoreMaterialAligned=true;n.nativeSourceStartSeconds=.75;n.nativeSourceEndSeconds=2.3;
    n.materialAudioId="variant-b";n.materialRegionId="pronunciation-b";project.replace(data);
    check("explicit_score_slice_and_variant",resolve(.75,2.3,"variant-b","pronunciation-b"));
    check("undo_restores_owner",project.undo()&&resolve(1.625,2.625,{},{}));
    check("redo_restores_binding",project.redo()&&resolve(.75,2.3,"variant-b","pronunciation-b"));
    juce::String error;const auto saved=folder.getChildFile("source.hjpx");
    check("cold_reopen_same_owner",project.save(saved,error)&&project.load(saved,error)&&resolve(.75,2.3,"variant-b","pronunciation-b"));
    check("no_guess_for_unselected_parts",!exactMaterialOwner(parent,nullptr));
    parent.parts.resize(1);check("stale_explicit_part_never_falls_back",!exactMaterialOwner(parent,&note));
    note.clipPartId.clear();check("single_unambiguous_legacy_owner",exactMaterialOwner(parent,&note)==&parent.parts.front());
    auto& c=data.tracks[0].clips[0];c.parts.push_back(second);
    check("duplicate_owner_blocks_picker",!exactMaterialOwner(c,&n)&&materialBindingKey(data,n.id).isEmpty());
    pianoRoll.onNoteSelected=nullptr;selectedTrackId="t";selectedClipId="merged";selectedNoteId="target";
    pianoRoll.setSelectedNoteIds({"target","sibling"});
    auto s=std::make_shared<MaterialInputSession>();materialInputSession=s;s->serial=++materialInputSerial;
    s->openedDocument=project.documentIdentity();s->openedTrack="t";s->openedClip="merged";s->openedNote="target";
    s->openedSelection={"sibling","target"};s->noteId="target";s->noteIds={"target"};
    check("picker_keeps_original_multiselection",materialViewCurrent(s));
    selectedClipId="elsewhere";check("clip_change_blocks_refocus",!materialViewCurrent(s));selectedClipId="merged";
    selectedTrackId="other";check("track_change_blocks_preview",!materialViewCurrent(s));selectedTrackId="t";
    selectedNoteId="sibling";check("lead_change_blocks_refocus",!materialViewCurrent(s));selectedNoteId="target";
    pianoRoll.setSelectedNoteIds({"target"});check("partial_selection_blocks_requery",!materialViewCurrent(s));
    const auto count=materialCycleCommitCount;const auto rev=project.revisionNumber();
    s->wheelMode=s->ready=s->resolving=true;s->wheelSteps=3;
    finishMaterialPronunciationInput(true,{},MaterialInputCompletion::sourceCommitted);
    check("confirmed_wheel_preserves_new_view",!s->active&&!materialInputSession&&!s->wheelSteps&&materialCycleCommitCount==count+1
        &&project.revisionNumber()==rev&&pianoRoll.selectedNoteIds()==std::vector<juce::String>{"target"});
    auto next=std::make_shared<MaterialInputSession>();materialInputSession=next;next->serial=++materialInputSerial;
    next->openedDocument=project.documentIdentity();next->openedTrack="t";next->openedClip="merged";next->openedNote="target";next->openedSelection={"target"};
    check("new_session_rejects_old_callback",materialViewCurrent(next)&&!materialViewCurrent(s));
    next->liveQuery=true;next->ready=true;next->noteId="target";next->noteIds={"target"};next->expectedRevision=project.revisionNumber();
    MaterialPronunciationCandidate row;row.audio=first.sourceFile;row.audioId="audio";row.regionId="region";row.endSeconds=1.;
    next->recommendations={row,row};juce::String issue;const auto opened=liveMaterialChoice("open",{},issue);
    auto args=juce::var(new juce::DynamicObject());args.getDynamicObject()->setProperty("picker_id",opened["picker_id"]);
    const auto list=liveMaterialChoice("list",args,issue);
    check("live_picker_lists_without_apply",issue.isEmpty()&&list["candidates"].size()==2&&project.revisionNumber()==rev);
    args.getDynamicObject()->setProperty("candidate_id",list["candidates"][0]["candidate_id"]);
    liveMaterialChoice("choose",args,issue);check("duplicate_candidate_refused",issue.contains("ambiguous")&&!next->resolving);
    issue.clear();next->recommendations.resize(1);next->recommendations.front().endSeconds=.8;
    liveMaterialChoice("choose",args,issue);check("changed_slice_refused",issue.contains("STALE_CANDIDATE")&&!next->resolving);
    issue.clear();selectedTrackId="elsewhere";liveMaterialChoice("list",args,issue);selectedTrackId="t";
    check("live_picker_stale_focus_hides_results",issue.contains("STALE_PICKER"));
    project.resetDocument(project.snapshot());check("identical_reopen_rejects_old_picker",!materialViewCurrent(next));
    issue.clear();liveMaterialChoice("list",args,issue);check("old_picker_token_cannot_read_new_document",issue=="STALE_PICKER");
    dismissMaterialPronunciationInput();
    {
        ProjectData pending;TrackData lane;lane.id="origin";lane.trackType=TrackType::hachi;lane.compose=true;lane.pitchAlgorithm=PitchAlgorithm::mld5;
        lane.clips={first};pending.tracks={lane};project.resetDocument(pending);
        auto task=std::make_shared<NativeAnalysisTask>();task->file=first.sourceFile;task->document=project.documentIdentity();
        task->recipients.push_back({first.id,first,{}});nativeAnalysisTasks["synthetic"]=task;
        std::map<juce::String,juce::String> ids;const auto copy=project.duplicateClip(first.id,3.,lane.id,&ids);
        linkCopiedAnalysis(ids);linkCopiedAnalysis(ids);
        check("pending_clip_joined_exactly_once",copy.isNotEmpty()&&task->recipients.size()==2&&task->recipients.back().importedClip.id==copy);
        task->accepting=false;const auto secondTrack=project.duplicateTrack(lane.id,&ids);linkCopiedAnalysis(ids);
        check("closing_analysis_accepts_late_track_copies",secondTrack.isNotEmpty()&&task->recipients.size()==4);
        NoteData detected;detected.id="detector";detected.label="a";detected.durationSeconds=2.;detected.midiNote=detected.sourceMidiCenter=60;
        detected.sourcePitchMeasured=true;detected.contour={{0,0,0,true},{1,15,10,true},{2,0,0,true}};
        bool applied=true;for(const auto& r:task->recipients)applied&=project.setClipAudioAnalysis(r.clipId,{detected},r.importedClip,task->document);
        std::set<juce::String> identities;const auto mapped=project.snapshot();
        for(const auto& t:mapped.tracks)for(const auto& item:t.clips)if(!item.notes.empty())identities.insert(item.notes.front().id);
        check("one_analysis_four_unique_editable_notes",applied&&identities.size()==4);
        check("wrong_import_owner_refused",!project.setClipAudioAnalysis(copy,{detected},first,task->document));
        const auto prior=task->document;project.resetDocument(pending);
        const auto fresh=project.duplicateClip(first.id,4.,lane.id,&ids);linkCopiedAnalysis(ids);
        check("old_task_cannot_receive_new_document_copy",task->recipients.size()==4&&!project.setClipAudioAnalysis(first.id,{detected},first,prior));
        auto capture=first;capture.id=fresh;auto hand=detected;hand.id="hand";hand.label="edited";
        check("hand_drawn_copy_survives_late_result",project.setClipNotesIfEmpty(fresh,{hand})&&!project.setClipAudioAnalysis(fresh,{detected},capture,project.documentIdentity())
            &&project.snapshot().tracks.front().clips.back().notes.front().label=="edited");
        nativeAnalysisTasks.erase("synthetic");
    }
    return ok;
}
}
