#pragma once
#include "backend/AudioFileReader.h"
#include "OttoMaterialIO.h"
#include "MaterialSourceAnalysisCache.h"
#include "PronunciationTiming.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_cryptography/juce_cryptography.h>

namespace hachi::inbox
{
// Immutable media shared across annotation versions. No sidecars are written
// next to an imported recording. Call only on the owned annotation worker.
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
// Warm only explicitly dropped files. No guessed pronunciation is published.
// Join the managed root transaction after inference so a concurrent annotation
// save cannot be silently reverted by a long running analysis.
inline bool warm(const juce::File& root,const Source& source,const backend::AnalysisConfig& config,
                 const juce::String& signature,const std::function<bool()>& cancelled,
                 bool& hit,juce::String& error)
{
    hit=false;const auto manifest=root.getChildFile("otto.ini");
    if(signature.isEmpty()||source.file.getParentDirectory()!=root.getChildFile("Audio")||cancelled())return false;
    backend::AnalysisResult facts;
    if(manifest.exists())
    {
        auto existing=OttoMaterialIO::sharedDocument(manifest,error);if(!existing)return false;
        if(MaterialSourceAnalysisCache::lookup(*existing,manifest,source.file,source.sha,signature,facts,error))
        {hit=true;return true;}
        error.clear();
    }
    if(cancelled())return false;
    facts=backend::AnalysisService::analyse(source.file,config,error,{});
    if(cancelled()||error.isNotEmpty())return false;
    juce::String encoded;
    if(!MaterialSourceAnalysisCache::encode(source.file,source.sha,signature,facts,encoded,error))return false;
    OttoMaterialIO::Document doc;
    if(manifest.exists()&&!OttoMaterialIO::loadDocument(manifest,doc,error))return false;
    const auto rel="Audio/"+source.file.getFileName();
    if(std::none_of(doc.audio.begin(),doc.audio.end(),[&](const auto& a){return a.relativePath==rel;}))
    {OttoMaterialIO::Audio entry;entry.relativePath=rel;entry.id="a"+juce::Uuid().toString();doc.audio.push_back(std::move(entry));}
    return MaterialSourceAnalysisCache::store(doc,manifest,source.file,encoded,error)&&!cancelled()&&OttoMaterialIO::saveDocument(manifest,doc,error);
}
struct Excerpt
{
    Source source;juce::File wav;juce::String id,document;double begin=0,end=0;
    std::vector<std::pair<double,double>> activity;
};
inline bool excerpt(const juce::File& file,double from,double to,Excerpt& result,juce::String& error)
{
    if(!inspect(file,result.source,error))return false;
    const auto& s=result.source;
    if(!std::isfinite(from)||!std::isfinite(to)||from<0||from>=s.duration||to<=from||to-from>30.000001)
        return reject(error,"Choose up to 30 seconds of source audio");
    const auto a=juce::int64(std::llround(from*s.rate)),b=juce::int64(std::llround(std::min(to,s.duration)*s.rate));
    if(b<=a)return reject(error,"Empty audio range");
    juce::AudioFormatManager formats;formats.registerBasicFormats();auto reader = backend::openProjectReader(formats, file);
    if(!reader||reader->sampleRate!=s.rate||reader->numChannels<1||reader->numChannels>2||reader->lengthInSamples<b)return reject(error,"Audio changed");
    result.id=juce::Uuid().toString();result.begin=a/s.rate;result.end=b/s.rate;
    result.wav=juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("HachiListen-"+result.id+".wav");
    juce::TemporaryFile tmp(result.wav);auto stream=tmp.getFile().createOutputStream();juce::WavAudioFormat wav;
    if(!stream)return reject(error,"Cannot open listening file");
    std::unique_ptr<juce::AudioFormatWriter> writer(wav.createWriterFor(stream.get(),s.rate,reader->numChannels,24,{},0));
    if(!writer)return reject(error,"Cannot create WAV");stream.release();
    const int hop=std::max(1,int(std::round(.01*s.rate)));juce::AudioBuffer<float> pcm(int(reader->numChannels),hop);
    std::vector<float> rms;
    for(auto i=a;i<b;i+=hop)
    {
        const auto n=int(std::min<juce::int64>(hop,b-i));
        if(!reader->read(&pcm,0,n,i,true,true)||!writer->writeFromAudioSampleBuffer(pcm,0,n))return reject(error,"Audio read/write failed");
        float peak=0;for(int c=0;c<pcm.getNumChannels();++c)peak=std::max(peak,pcm.getRMSLevel(c,0,n));rms.push_back(peak);
    }
    writer.reset();if(juce::SHA256(file).toHexString()!=s.sha||!tmp.overwriteTargetFileWithTemporary())return reject(error,"Source changed or WAV publication failed");
    // Conservative phrase hints only. Never equate silence with phonemes or UV.
    const float gate=std::max(1.e-5f,*std::max_element(rms.begin(),rms.end())*.008f);
    int first=-1,last=-1;
    const auto finish=[&]{if(first>=0&&last-first>=2)result.activity.emplace_back((a+first*hop)/s.rate,std::min(result.end,(a+(last+1)*hop)/s.rate));};
    for(int i=0;i<int(rms.size());++i)if(rms[std::size_t(i)]>=gate){if(first<0||i-last>12){finish();first=i;}last=i;}
    finish();return true;
}
struct Draft
{
    Excerpt evidence;juce::String token;OttoMaterialIO::Audio variant;
};
inline bool plan(const Excerpt& source,const juce::var& regions,Draft& result,juce::String& error)
{
    if(!regions.isArray()||regions.size()<1||regions.size()>128)return reject(error,"Provide 1..128 proposed ranges");
    result={};result.evidence=source;result.token=juce::Uuid().toString();auto& audio=result.variant;
    audio.id="a"+result.token;audio.relativePath="Audio/"+source.source.sha+source.source.file.getFileExtension().toLowerCase();
    for(const auto& v:*regions.getArray())
    {
        SampleRegionSetting r;r.name=v["label"].toString().trim();if(r.name.isEmpty())r.name="-";
        r.regionStartSeconds=v["start"];r.regionEndSeconds=v["end"];r.alignmentSeconds=double(v.getProperty("p",r.regionStartSeconds));
        const auto fixedEnd=double(v.getProperty("c_end",r.alignmentSeconds));r.fixedDurationSeconds=fixedEnd-r.regionStartSeconds;
        if(r.name.length()>128||r.name.containsAnyOf("\r\n\t")||!std::isfinite(r.regionStartSeconds)||!std::isfinite(r.regionEndSeconds)
            ||!std::isfinite(r.alignmentSeconds)||!std::isfinite(fixedEnd)||r.regionStartSeconds<source.begin-1.e-9||r.regionEndSeconds>source.end+1.e-9
            ||r.regionEndSeconds-r.regionStartSeconds<.001||r.alignmentSeconds<r.regionStartSeconds||r.alignmentSeconds>r.regionEndSeconds
            ||fixedEnd<r.regionStartSeconds||fixedEnd>r.regionEndSeconds)return reject(error,"Range or marker outside reviewed source interval");
        r.materialAudioId=audio.id;r.materialRegionId="p"+juce::Uuid().toString();r.provenance="assisted";r.confidence=0.f;
        r.nativeUnpitched=bool(v["unpitched"]);r.role=r.nativeUnpitched?NativeSegmentRole::noise:NativeSegmentRole::vowel;
        if(!applyPronunciationTiming(r,pronunciationTimingFor(r),error))return false;
        audio.rows.push_back(std::move(r));
    }
    OttoMaterialIO::Document doc;doc.audio.push_back(audio);return OttoMaterialIO::validate(doc,error);
}
inline bool publish(const juce::File& root,const Draft& proposal,Source& managed,juce::String& error)
{
    const auto& src=proposal.evidence.source;
    if(!src.file.existsAsFile()||juce::SHA256(src.file).toHexString()!=src.sha)return reject(error,"STALE_SOURCE: listen again");
    if(!adopt(root,src,managed,error))return false;
    OttoMaterialIO::Document doc;const auto manifest=root.getChildFile("otto.ini");
    if(manifest.exists()&&!OttoMaterialIO::loadDocument(manifest,doc,error))return false;
    auto variant=proposal.variant;variant.relativePath="Audio/"+managed.file.getFileName();
    for(const auto& a:doc.audio)if(a.id==variant.id)return reject(error,"Already published");
    // Promote the cache-only placeholder instead of creating a second empty
    // choice for the same file. Never consume an authored/DS variant.
    for(auto& a:doc.audio)if(a.relativePath==variant.relativePath&&a.rows.empty()&&!a.analysisCache.isEmpty()&&a.sourceAnnotation.isVoid())
    {variant.analysisCache=a.analysisCache;a=std::move(variant);return OttoMaterialIO::saveDocument(manifest,doc,error);}
    doc.audio.push_back(std::move(variant));return OttoMaterialIO::saveDocument(manifest,doc,error);
}
}
