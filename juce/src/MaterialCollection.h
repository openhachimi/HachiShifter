#pragma once
// Adapted from openhachimi/HachiShifter dev 1f89c43. No writes in the source folder.
#include "OttoMaterialIO.h"
#include "PronunciationTiming.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_cryptography/juce_cryptography.h>
#include "TuningFragmentStore.h"
#include "ProjectModel.h"
#include "AudioEngine.h"
#include <map>
namespace hachi::collection::mediaIO
{
// Immutable media shared across annotation versions. No sidecars are written
// next to an imported recording. Call only on the owned collection worker.
struct Source
{
    juce::File file;
    juce::String sha;
    double duration=0.,rate=0.;
};
inline bool reject(juce::String& error,const juce::String& text){error=text;return false;}
inline bool inspect(const juce::File& file,Source& result,juce::String& error)
{
    if(!file.existsAsFile()||file.getSize()<1||!file.hasFileExtension("wav;flac;mp3;aif;aiff;ogg"))return reject(error,"Unsupported or missing recording");
    juce::AudioFormatManager formats;formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
    if(!reader||!std::isfinite(reader->sampleRate)||reader->sampleRate<8000||reader->sampleRate>384000
        ||reader->lengthInSamples<1||!reader->numChannels||reader->numChannels>2)return reject(error,"Expected readable mono/stereo audio");
    result={file,juce::SHA256(file).toHexString(),reader->lengthInSamples/reader->sampleRate,reader->sampleRate};return true;
}
inline bool adopt(const juce::File& root,const Source& input,Source& managed,juce::String& error)
{
    if(root==juce::File{}||input.sha.length()!=64||!input.sha.containsOnly("0123456789abcdef"))return reject(error,"Invalid managed source");
    const auto dir=root.getChildFile("Audio");if(dir.createDirectory().failed())return reject(error,"Cannot create media store");
    juce::InterProcessLock lock("HachiInbox-"+input.sha);
    if(!lock.enter(3000))return reject(error,"Media store busy");
    struct Release {juce::InterProcessLock& lock;~Release(){lock.exit();}} guard{lock};
    auto target=dir.getChildFile(input.sha+input.file.getFileExtension().toLowerCase());
    for(const auto& f:dir.findChildFiles(juce::File::findFiles,false,input.sha+".*"))if(f.hasFileExtension("wav;flac;mp3;aif;aiff;ogg")){target=f;break;}
    if(!target.exists())
    {
        juce::TemporaryFile tmp(target);
        if(!input.file.copyFileTo(tmp.getFile())||juce::SHA256(tmp.getFile()).toHexString()!=input.sha
            ||!tmp.overwriteTargetFileWithTemporary())return reject(error,"Copy failed or original changed");
    }
    if(!inspect(target,managed,error)||managed.sha!=input.sha)return reject(error,"Managed copy verification failed");
    return true;
}
}
namespace hachi::collection
{
// Keep file I/O and project serialization on the collection worker.
inline bool store(const juce::File& library,ProjectData phrase,juce::String name,const juce::String& kind,
                  bool managed,const juce::String& tags,TuningFragment& added,juce::String& error)
{
    if(phrase.tracks.size()!=1||library==juce::File{}||tags.length()>512)return mediaIO::reject(error,"Invalid collection request");
    TuningFragment meta;meta.kind=kind;meta.storage=managed?"managed":"reference";meta.tags=tags.trim();
    juce::StringArray files,audios,labels;std::map<juce::String,mediaIO::Source> media;
    double earliest=1.e100,latest=-1.e100;
    const auto owner=[&](ClipData& c){
        if(c.sourceFile==juce::File{}||c.sourceFile.hasFileExtension("ust;ustx;mid;midi"))return true;
        auto& item=media[c.sourceFile.getFullPathName()];
        if(item.sha.isEmpty())
        {
            mediaIO::Source original;if(!mediaIO::inspect(c.sourceFile,original,error))return false;
            if(managed){if(!mediaIO::adopt(library.getSiblingFile("MaterialInbox"),original,item,error))return false;}
            else item=original;
            if(!files.contains(item.file.getFullPathName())){files.add(item.file.getFullPathName());meta.sourceHashes.add(item.sha);}
        }
        if(c.materialSourceFingerprint.isNotEmpty()&&c.materialSourceFingerprint!=item.sha)return mediaIO::reject(error,"Recording changed since analysis");
        c.sourceFile=item.file;return true;
    };
    const auto note=[&](const NoteData& n,double origin){
        labels.add(n.label);earliest=std::min(earliest,origin+n.startSeconds);latest=std::max(latest,origin+n.startSeconds+n.durationSeconds);
        if(n.materialAudioId.isNotEmpty())audios.addIfNotAlreadyThere(n.materialAudioId);
    };
    for(auto& c:phrase.tracks.front().clips)
    {
        if (!c.parts.empty() && c.sourceFile != juce::File{})
        {
            // A segmented recording can share the parent's file with all its parts.
            const auto file = c.sourceFile;
            if (std::any_of(c.parts.begin(), c.parts.end(), [&](const auto& p) { return p.sourceFile == file; })
                && !owner(c)) return false;
        }
        if(c.parts.empty()&&!owner(c))return false;
        for(auto& p:c.parts){if(!owner(p))return false;for(const auto& n:p.notes)note(n,c.startSeconds+p.startSeconds);}
        for(const auto& n:c.notes)note(n,c.startSeconds);
    }
    if(labels.isEmpty())return mediaIO::reject(error,"No notes or segments to collect");
    const auto summary=labels.joinIntoString(" ").trim().substring(0,120);
    if(name.trim().isEmpty())name=(summary.isEmpty()?juce::String("Phrase"):summary.substring(0,45))+" · "+juce::Uuid().toString().substring(0,6);
    return TuningFragmentStore(library).add(name,ProjectModel::encodeFavourite(phrase),labels.size(),latest-earliest,files,audios,summary,added,error,&meta);
}
inline bool restore(const juce::File& library,const juce::String& id,ProjectData& result,juce::String& error)
{
    std::vector<TuningFragment> list;if(!TuningFragmentStore(library).load(list,error))return false;
    const auto found=std::find_if(list.begin(),list.end(),[&](const auto& f){return f.id==id;});
    if(found==list.end())return mediaIO::reject(error,"Unknown collection item");
    std::map<juce::String,juce::File> resolved;
    for(int i=0;i<found->sourceFiles.size();++i)
    {
        const juce::File original(found->sourceFiles[i]);auto f=original;
        if(found->storage=="managed")f=library.getSiblingFile("MaterialInbox").getChildFile("Audio").getChildFile(original.getFileName());
        if(!f.existsAsFile()||(!found->sourceHashes.isEmpty()&&juce::SHA256(f).toHexString()!=found->sourceHashes[i]))
            return mediaIO::reject(error,"Missing or modified collection recording: "+f.getFileName());
        resolved.emplace(original.getFullPathName(),f);
    }
    juce::MemoryBlock bytes;
    if(!TuningFragmentStore::payloadBytes(*found,bytes)||!ProjectModel::decodeFavourite(bytes,result,error))return false;
    if(result.tracks.size()!=1)return mediaIO::reject(error,"Invalid collection payload");
    const auto rebind=[&](ClipData& c){
        if(c.sourceFile==juce::File{}||c.sourceFile.hasFileExtension("ust;ustx;mid;midi"))return true;
        auto it=resolved.find(c.sourceFile.getFullPathName());
        if(it==resolved.end())return mediaIO::reject(error,"Unverified recording in collection payload");
        c.sourceFile=it->second;return true;
    };
    for(auto& c:result.tracks[0].clips){if((c.parts.empty()||resolved.contains(c.sourceFile.getFullPathName()))&&!rebind(c))return false;for(auto& p:c.parts)if(!rebind(p))return false;}
    return true;
}
inline bool fromRecording(const juce::File& audio, const juce::File& root, const juce::String& variant,
                          const juce::StringArray& selected, ProjectData& phrase, juce::String& error)
{
    std::vector<SampleRegionSetting> rows;
    std::vector<juce::String> ids(selected.begin(), selected.end());
    if (ids.empty())
    {
        mediaIO::Source source;
        if (!mediaIO::inspect(audio, source, error)) return false;
        auto& row = rows.emplace_back();
        row.name = audio.getFileNameWithoutExtension().substring(0, 100);
        if (row.name.trim().isEmpty()) row.name = "-";
        row.materialAudioId = "a" + juce::Uuid().toString();
        row.materialRegionId = "p" + juce::Uuid().toString();
        row.regionStartSeconds = row.alignmentSeconds = row.fixedDurationSeconds = 0.;
        row.regionEndSeconds = source.duration;
        row.role = NativeSegmentRole::vowel;
        if (!applyPronunciationTiming(row, pronunciationTimingFor(row), error)) return false;
        ids.push_back(row.materialRegionId);
    }
    else if (!OttoMaterialIO::loadAudio(root.getChildFile("otto.ini"), audio, rows, error, nullptr, variant))
        return false;
    ProjectModel draft;
    const auto track = draft.addTypedTrack(TrackType::hachi, "Material");
    if (draft.addMaterialPronunciations(audio, rows, ids, 0., track, error).isEmpty()) return false;
    phrase = draft.snapshot();
    return true;
}

inline bool audition(const juce::File& library,const juce::String& id,const juce::File& wav,juce::String& error,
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
        return mediaIO::reject(error,"Preview requires a recording and a phrase up to 180 seconds");
    if(cancelled&&cancelled())return mediaIO::reject(error,"Cancelled");
    AudioEngine engine(false);engine.prepareToPlay(512,48000);engine.syncProject(phrase,true);
    const auto deadline=juce::Time::getMillisecondCounterHiRes()+120000.;
    while(engine.renderProgress())
    {
        if((cancelled&&cancelled())||juce::Time::getMillisecondCounterHiRes()>deadline)return mediaIO::reject(error,"Preview cancelled or timed out");
        juce::Thread::sleep(20);
    }
    if(engine.activeRenderWarnings().isNotEmpty())return mediaIO::reject(error,engine.activeRenderWarnings());
    WavExportOptions options;options.sampleRate=48000;options.channels=2;options.bitDepth=24;
    return engine.exportWav(wav,error,track.id,start,end,options);
}
}
