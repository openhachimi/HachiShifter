#pragma once
#include "MaterialInbox.h"
#include "TuningFragmentStore.h"
#include "ProjectModel.h"
#include "AudioEngine.h"
#include <map>
namespace hachi::collection
{
// Shared by the panel and Live MCP. All media verification, copies and
// serialization take place on the owned worker, never in the audio callback.
inline bool store(const juce::File& library,ProjectData phrase,juce::String name,const juce::String& kind,
                  bool managed,const juce::String& tags,TuningFragment& added,juce::String& error)
{
    if(phrase.tracks.size()!=1||library==juce::File{}||tags.length()>512)return inbox::reject(error,"Invalid collection request");
    TuningFragment meta;meta.kind=kind;meta.storage=managed?"managed":"reference";meta.tags=tags.trim();
    juce::StringArray files,audios,labels;std::map<juce::String,inbox::Source> media;
    double earliest=1.e100,latest=-1.e100;
    const auto owner=[&](ClipData& c){
        if(c.sourceFile==juce::File{}||c.sourceFile.hasFileExtension("ust;ustx;mid;midi"))return true;
        auto& item=media[c.sourceFile.getFullPathName()];
        if(item.sha.isEmpty())
        {
            inbox::Source original;if(!inbox::inspect(c.sourceFile,original,error))return false;
            if(managed){if(!inbox::adopt(library.getSiblingFile("MaterialInbox"),original,item,error))return false;}
            else item=original;
            if(!files.contains(item.file.getFullPathName())){files.add(item.file.getFullPathName());meta.sourceHashes.add(item.sha);}
        }
        if(c.materialSourceFingerprint.isNotEmpty()&&c.materialSourceFingerprint!=item.sha)return inbox::reject(error,"Recording changed since analysis");
        c.sourceFile=item.file;return true;
    };
    const auto note=[&](const NoteData& n,double origin){
        labels.add(n.label);earliest=std::min(earliest,origin+n.startSeconds);latest=std::max(latest,origin+n.startSeconds+n.durationSeconds);
        if(n.materialAudioId.isNotEmpty())audios.addIfNotAlreadyThere(n.materialAudioId);
    };
    for(auto& c:phrase.tracks.front().clips)
    {
        if(c.parts.empty()&&!owner(c))return false;
        for(auto& p:c.parts){if(!owner(p))return false;for(const auto& n:p.notes)note(n,c.startSeconds+p.startSeconds);}
        for(const auto& n:c.notes)note(n,c.startSeconds);
    }
    if(labels.isEmpty())return inbox::reject(error,"No notes or segments to collect");
    const auto summary=labels.joinIntoString(" ").trim().substring(0,120);
    if(name.trim().isEmpty())name=(summary.isEmpty()?juce::String("Phrase"):summary.substring(0,45))+" · "+juce::Uuid().toString().substring(0,6);
    ProjectModel codec;codec.resetDocument(std::move(phrase));
    return TuningFragmentStore(library).add(name,codec.serializeState(),labels.size(),latest-earliest,files,audios,summary,added,error,&meta);
}
inline bool restore(const juce::File& library,const juce::String& id,ProjectData& result,juce::String& error)
{
    std::vector<TuningFragment> list;if(!TuningFragmentStore(library).load(list,error))return false;
    const auto found=std::find_if(list.begin(),list.end(),[&](const auto& f){return f.id==id;});
    if(found==list.end())return inbox::reject(error,"Unknown collection item");
    std::map<juce::String,juce::File> resolved;
    for(int i=0;i<found->sourceFiles.size();++i)
    {
        const juce::File original(found->sourceFiles[i]);auto f=original;
        if(found->storage=="managed")f=library.getSiblingFile("MaterialInbox").getChildFile("Audio").getChildFile(original.getFileName());
        if(!f.existsAsFile()||(!found->sourceHashes.isEmpty()&&juce::SHA256(f).toHexString()!=found->sourceHashes[i]))
            return inbox::reject(error,"Missing or modified collection recording: "+f.getFileName());
        resolved.emplace(original.getFullPathName(),f);
    }
    juce::MemoryBlock bytes;ProjectModel codec;
    if(!TuningFragmentStore::payloadBytes(*found,bytes)||!codec.loadSerializedState(bytes,{},error))return false;
    result=codec.snapshot();if(result.tracks.size()!=1)return inbox::reject(error,"Invalid collection payload");
    const auto rebind=[&](ClipData& c){
        if(c.sourceFile==juce::File{}||c.sourceFile.hasFileExtension("ust;ustx;mid;midi"))return true;
        auto it=resolved.find(c.sourceFile.getFullPathName());
        if(it==resolved.end())return inbox::reject(error,"Unverified recording in collection payload");
        c.sourceFile=it->second;return true;
    };
    for(auto& c:result.tracks[0].clips){if(c.parts.empty()&&!rebind(c))return false;for(auto& p:c.parts)if(!rebind(p))return false;}
    return true;
}
inline bool fromRecording(const inbox::Excerpt& source,const juce::var& regions,ProjectData& result,juce::String& error)
{
    if(!source.source.file.existsAsFile()||juce::SHA256(source.source.file).toHexString()!=source.source.sha)return inbox::reject(error,"Listen again: source changed");
    ProjectModel draft;const auto track=draft.addTypedTrack(TrackType::hachi,"Material");
    inbox::Draft proposed;if(!inbox::plan(source,regions,proposed,error))return false;
    const auto& rows=proposed.variant.rows;std::vector<juce::String> ids;
    double previous=source.begin;
    for(const auto& r:rows)
    {
        if(r.regionStartSeconds<previous-1.e-9)return inbox::reject(error,"Choose one ordered layer, not overlapping alternatives");
        previous=r.regionEndSeconds;
        ids.push_back(r.materialRegionId);
    }
    // Keep adjacent slices in one physical recording. The shared insertion
    // planner already separates discontinuous ranges without playing gaps.
    if(draft.addMaterialPronunciations(source.source.file,rows,ids,0.,track,error,{}).isEmpty())return false;
    result=draft.snapshot();return true;
}
inline bool renderRange(const ProjectData& phrase,const juce::String& trackId,double start,double end,
                        juce::File& wav,juce::String& error,const std::function<bool()>& cancelled)
{
    if(!std::isfinite(start)||!std::isfinite(end)||start<0||end<=start||end-start>180.)return inbox::reject(error,"Invalid preview range");
    if(cancelled&&cancelled())return inbox::reject(error,"Cancelled");
    AudioEngine engine(false);engine.prepareToPlay(512,48000);engine.syncProject(phrase,true);
    const auto deadline=juce::Time::getMillisecondCounterHiRes()+120000.;
    while(engine.renderProgress())
    {
        if((cancelled&&cancelled())||juce::Time::getMillisecondCounterHiRes()>deadline)return inbox::reject(error,"Preview cancelled or timed out");
        juce::Thread::sleep(20);
    }
    if(engine.activeRenderWarnings().isNotEmpty())return inbox::reject(error,engine.activeRenderWarnings());
    if(cancelled&&cancelled())return inbox::reject(error,"Cancelled");
    wav=juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("HachiCollection-"+juce::Uuid().toString()+".wav");
    WavExportOptions options;options.sampleRate=48000;options.channels=2;options.bitDepth=24;
    return engine.exportWav(wav,error,trackId,start,end,options);
}
inline bool audition(const juce::File& library,const juce::String& id,juce::File& wav,juce::String& error,
                     const std::function<bool()>& cancelled={})
{
    ProjectData phrase;if(!restore(library,id,phrase,error))return false;
    const auto& track=phrase.tracks.front();double start=1.e100,end=0.;bool haveSource=false;
    for(const auto& clip:track.clips)
    {
        const auto inspect=[&](const ClipData& owner,double at){
            if(owner.sourceFile==juce::File{}||owner.sourceFile.hasFileExtension("ust;ustx;mid;midi"))return;
            haveSource=true;start=std::min(start,at);end=std::max(end,at+owner.durationSeconds);
        };
        if(clip.parts.empty())inspect(clip,clip.startSeconds);
        else for(const auto& part:clip.parts)inspect(part,clip.startSeconds+part.startSeconds);
    }
    if(!haveSource||!std::isfinite(start)||!std::isfinite(end)||end<=start||end-start>180.)
        return inbox::reject(error,"Preview requires a recording and a phrase up to 180 seconds");
    return renderRange(phrase,track.id,start,end,wav,error,cancelled);
}
}
