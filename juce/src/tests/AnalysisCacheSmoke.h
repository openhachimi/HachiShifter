#pragma once
#include "../backend/Mld5AnalysisBank.h"
#include "../backend/Mld3Renderer.h"
#include "../backend/WorldRenderer.h"
#include "../backend/WcsNativeRenderer.h"
#include "../backend/GameAnalyzer.h"
#include "../backend/NsfHifiganRenderer.h"
namespace hachi {
inline bool runCachedProjectSmoke(const juce::File& input,const juce::File& out,bool warm)
{
    ProjectModel model;juce::String error;if(!model.load(input,error))return false;
    auto song=model.snapshot();std::erase_if(song.tracks,[](auto& t){return !trackShowsAllNativeRegions(t)||t.referenceOnly;});
    if(song.tracks.empty())return false;song.tracks.resize(1);auto& tr=song.tracks.front();
    tr.muted=tr.solo=false;tr.renderOrder=RenderOrder::stretchSpliceThenPitch;
    std::erase_if(song.nativeVirtualGroups,[&](auto& g){return g.trackId!=tr.id;});
    std::cout<<"clips="<<tr.clips.size()<<" groups="<<song.nativeVirtualGroups.size()<<std::endl;
    bool ok=true;out.createDirectory();
    for(auto mode:{PitchAlgorithm::mld5,PitchAlgorithm::mld3,PitchAlgorithm::mld3Smooth,PitchAlgorithm::wcsK2}){
        tr.pitchAlgorithm=mode;AudioEngine engine(false);engine.prepareToPlay(512,48000);engine.syncProject(song);
        const auto deadline=juce::Time::getMillisecondCounterHiRes()+900000.;
        while(engine.renderProgress()&&juce::Time::getMillisecondCounterHiRes()<deadline)juce::Thread::sleep(10);
        const auto label=pitchAlgorithmName(mode);error=engine.activeRenderWarnings();
        const bool valid=!engine.renderProgress()&&error.isEmpty()&&engine.exportWav(out.getChildFile(label+".wav"),error,tr.id,23.8,32.);
        std::cout<<label<<" exported="<<valid<<" warning="<<error<<" backend="<<engine.activeRenderBackends()<<std::endl;ok&=valid;
    }
    for(auto tag:{"mld5-period-v1","mld5-spectrum-v1","mld3-period-v1","wcs-k2-v1"}){const auto m=acache::stats(tag);
        std::cout<<tag<<" memory="<<m.memory<<" disk="<<m.disk<<" writes="<<m.writes<<std::endl;ok&=warm?m.disk>0:m.writes>0;}
    auto info=acache::inspect();std::cout<<"entries="<<info.files<<" invalid="<<info.total.invalid<<std::endl;
    return ok&&info.files>0&&info.total.invalid==0;
}
inline bool runAnalysisCacheSmoke(const juce::File& audio,const juce::File& models,const juce::String& mode)
{
    using namespace backend;
    bool pass=true;const auto check=[&](juce::String label,bool ok){pass&=ok;std::cout<<label<<"="<<ok<<std::endl;};
    const bool warm=mode=="warm",repair=mode=="repair";
    const auto report=[&](std::string name){const auto m=acache::stats(name);
        std::cout<<name<<" disk="<<m.disk<<" memory="<<m.memory<<" writes="<<m.writes<<" rejected="<<m.invalid<<std::endl;
        check(name,warm?m.disk>0:repair?m.invalid&&m.writes:m.writes>0);};
    juce::String error;GameAnalyzer::Options options;options.inference=InferenceBackend::cpu;options.intraOpThreads=1;options.preserveFullSourcePitch=true;
    auto analyse=[&]{return GameAnalyzer::analyse(audio,models.getChildFile("game/small"),models.getChildFile("fcpe/fcpe.onnx"),options,error);};
    auto first=analyse();std::cout<<"detected="<<first.notes.size()<<" voiced="<<first.sourcePitchVoicedPoints<<" "<<error<<" "<<first.warning<<std::endl;
    check("real_analysis",!first.notes.empty()&&first.fcpeUsed&&first.sourcePitchVoicedPoints>0);
    for(auto tag:{"native-f0-v1","fcpe-f0-v1","game-regions-v1"})report(tag);
    auto second=analyse();check("fresh_ids",!first.notes.empty()&&first.notes.size()==second.notes.size()&&first.notes[0].id!=second.notes[0].id&&first.sourcePitchVoicedPoints==second.sourcePitchVoicedPoints);
    constexpr int fs=48000,n=24000;juce::AudioBuffer<float> pcm(1,n);
    for(int i=0;i<n;++i){const double a=i*juce::MathConstants<double>::twoPi*220/fs;pcm.setSample(0,i,float(.15*std::sin(a)+.04*std::sin(2*a)+.025*std::cos(5*a)));}
    auto digest=[](const auto& out){return out.getNumSamples()==n&&out.getNumChannels()&&out.getRMSLevel(0,0,n)>1.e-6f?juce::SHA256(out.getReadPointer(0),n*sizeof(float)).toHexString():juce::String{};};
    std::vector<float> source(101,57.f),target(101,60.f),formant(101,0.f);
    Mld5RenderRequest m5;m5.input=&pcm;m5.sourceMidi=source;m5.targetMidi=target;m5.formantSemitones=formant;m5.mld5UseNativeGrid=true;
    const auto render5=[&]{return digest(Mld5Renderer{}.render(m5,&error));};
    auto a=render5();report("mld5-period-v1");report("mld5-spectrum-v1");
    auto hits=Mld5AnalysisBank::reused.load();auto b=render5();
    check("mld5_fft_reused",Mld5AnalysisBank::reused>hits&&(!warm||hits>0));
    check("mld5_unmodified",a.isNotEmpty()&&a==b);
    const auto indexHits=Mld5AnalysisBank::indexHits.load();
    check("mld5_immutable_index",render5()==a&&Mld5AnalysisBank::indexHits.load()>indexHits);
    m5.formantSemitones.assign(101,1.5f);auto c=render5();
    {acache::Bypass off;check("mld5_edited_equals_clean",c.isNotEmpty()&&c!=a&&c==render5());}
    m5.sourceMidiHint=source;m5.targetMidiIntent=target;m5.sourceMidi[50]=m5.targetMidi[50]=0;int repaired=0;m5.sourceRecoveryObserver=[&](int k){repaired=k;};
    auto filled=render5();report("mld5-gap-f0-v1");m5.targetMidiIntent[50]=65;
    auto revised=render5();{acache::Bypass off;check("mld5_gap_current_target",repaired==1&&filled!=revised&&revised==render5());}
    Mld3RenderRequest m3;m3.input=&pcm;m3.sourceMidi=source;m3.targetMidi=target;
    auto render3=[&]{return digest(Mld3Renderer{}.render(m3));};
    auto crisp=render3();report("mld3-period-v1");m3.mode=Mld3Mode::smooth;m3.targetMidi.assign(101,64.f);m3.formantSemitones.assign(101,2.f);
    auto smooth=render3();{acache::Bypass off;check("mld3_shared_source_distinct_target",acache::stats("mld3-period-v1").memory&&smooth!=crisp&&smooth==render3()&&smooth.isNotEmpty());}
    auto world=[&]{return digest(WorldRenderer::render(pcm,n,fs,5,source,target,formant,{}));};
    auto wet=world();report("world-f0-v1");report("world-sp-ap-v1");target.assign(101,62.f);auto shifted=world();
    {acache::Bypass off;check("world_new_pitch",wet!=shifted&&shifted.isNotEmpty()&&shifted==world());}
    auto nsf=[&](NsfHifiganStretchOrder order){auto out=NsfHifiganRenderer::render(pcm,fs,n,5,target,formant,{{0,0},{.5,.5}},models.getChildFile("nsf_hifigan"),{InferenceBackend::cpu,-1,1},order,false,{},{},true,true,false,source);std::cout<<out.error<<std::endl;return out.usedModel&&digest(out.buffer).isNotEmpty();};
    check("nsf_fixed",nsf(NsfHifiganStretchOrder::fixedHop));check("nsf_variable",nsf(NsfHifiganStretchOrder::spliceThenShift));report("nsf-mel-v1");report("source-uv-v1");
    Mld5FileRenderRequest r;r.sourceMidi=source;r.targetMidi=target;r.inference={InferenceBackend::cpu,-1,1};r.hifiganModelDirectory=models.getChildFile("nsf_hifigan");
    const auto wcs=[&]{return digest(WcsNativeRenderer::render(pcm,n,fs,r));};
    for(auto& choice:nativeWcsChoices){TrackData t;t.pitchAlgorithm=choice.algorithm;t.trackType=TrackType::hachi;ClipData clip;clip.durationSeconds=clip.sourceDurationSeconds=.5;
        r.pitchBackend=AudioEngine::diagnosticNativeRequest(clip,t).pitchBackend;r.targetMidi=target;
        const auto original=wcs();r.targetMidi.assign(101,65.f);const auto changed=wcs();
        check(choice.key,original.isNotEmpty()&&changed.isNotEmpty()&&original!=changed);
        std::cout<<choice.key<<" original="<<original<<" changed="<<changed<<std::endl;}
    for(auto tag:{"wcs-k0-v1","wcs-k1-v1","wcs-k2-v1"}){report(tag);check(juce::String(tag)+"_edit_hits",acache::stats(tag).memory>0);}
    const auto totalHits=[](auto name){auto m=acache::stats(name);return m.disk+m.memory;};
    const auto beforeNonLoop=totalHits("wcs-k2-v1");check("nsf_nonloop",nsf(NsfHifiganStretchOrder::wcsNonLoop));
    if(warm)check("nonloop_layer_hit",totalHits("wcs-k2-v1")>beforeNonLoop);
    auto uv=r;uv.pitchBackend=PitchRenderBackend::wcsK2;for(int i=30;i<57;++i)uv.sourceMidi[i]=0;
    auto beforeUv=totalHits("wcs-k2-v1");auto mixed=WcsNativeRenderer::render(pcm,n,fs,uv);
    check("k2_mixed_voicing",mixed.getNumSamples()==n&&(!warm||totalHits("wcs-k2-v1")>beforeUv));
    // Control only the diagnostic process's C noise generator; production
    // synthesis keeps its existing seed policy and scheduling.
    {
        juce::AudioFormatManager formats;formats.registerBasicFormats();std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(audio));
        if(!reader||reader->lengthInSamples<4800)return false;
        const int samples=int(std::min<double>(reader->lengthInSamples,reader->sampleRate*1.2));
        juce::AudioBuffer<float> take(1,samples);if(!reader->read(&take,0,samples,0,true,false))return false;
        const auto& track=first.sourcePitchNotes.front();auto takeRequest=r;takeRequest.sourceMidi.clear();takeRequest.targetMidi.clear();
        for(auto& point:track.contour){takeRequest.sourceMidi.push_back(point.voiced?track.sourceMidiCenter+point.relativeCents*.01f:0.f);takeRequest.targetMidi.push_back(point.voiced?63.f:0.f);}
        for(auto backend:{PitchRenderBackend::wcsK0,PitchRenderBackend::wcsK1,PitchRenderBackend::wcsK2,PitchRenderBackend::wcsPK,PitchRenderBackend::wcsV1,PitchRenderBackend::wcsV2}){
            takeRequest.pitchBackend=backend;const auto render=[&]{std::srand(271);auto y=WcsNativeRenderer::render(take,samples,reader->sampleRate,takeRequest);
                return y.getNumSamples()==samples?juce::SHA256(y.getReadPointer(0),samples*sizeof(float)).toHexString():juce::String{};};
            const auto measured=render();const auto again=render();acache::Bypass off;
            check("real_fixed_noise_"+juce::String(int(backend)),measured.isNotEmpty()&&again==measured&&measured==render());
        }
    }
    const auto beforeMap=acache::stats("mld3-period-v1");m3.timeMap={{0,0},{.13,.2},{.5,.5}};
    const auto shiftedClock=render3();{acache::Bypass off;check("time_handle_rebuild",shiftedClock!=smooth&&shiftedClock==render3()&&(warm||acache::stats("mld3-period-v1").writes>beforeMap.writes));}
    if(!warm&&!repair){
        auto before=acache::stats("world-sp-ap-v1");pcm.setSample(0,531,.3f);auto replace=world();
        check("same_length_changed_pcm_miss",acache::stats("world-sp-ap-v1").writes>before.writes&&replace!=shifted);
        const auto previous=acache::stats("native-f0-v1");{acache::Refresh refresh;auto forced=NativeAnalyzer::analyse(audio,error);}
        check("manual_reanalysis_writes",acache::stats("native-f0-v1").writes==previous.writes+1);
    }
    return pass;
}
}
