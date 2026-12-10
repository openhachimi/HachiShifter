#pragma once
#include "../AudioEngine.h"
#include "../backend/Mld3Renderer.h"
#include <iostream>

namespace hachi
{
inline bool runMld3MelodicSmoke(const juce::File& out)
{
    if(out.createDirectory().failed())return false;
    constexpr int sr=48000,sourceCount=24000,targetCount=30000;
    juce::AudioBuffer<float> source(1,sourceCount);
    constexpr double hz=261.6255653;
    for(int i=0;i<sourceCount;++i){const auto p=juce::MathConstants<double>::twoPi*hz*i/sr;source.setSample(0,i,float(.17*std::sin(p)+.05*std::sin(2*p+.3)));}
    bool ok=true;juce::String log;
    const auto check=[&](const char* name,bool pass){ok&=pass;log<<name<<"="<<(pass?"PASS":"FAIL")<<"\n";};
    const auto f0=[](const juce::AudioBuffer<float>& b){
        if(b.getNumSamples()<15000)return 0.;
        double best=-1.;int lag=0;
        for(int p=125;p<=185;++p){double x=0,y=0,z=0;for(int i=9000;i<14000;++i){const double a=b.getSample(0,i),c=b.getSample(0,i+p);x+=a*a;y+=c*c;z+=a*c;}const auto q=z/std::sqrt(std::max(1.e-30,x*y));if(q>best){best=q;lag=p;}}
        return lag?double(sr)/lag:0.;
    };
    backend::Mld3RenderRequest r;r.input=&source;r.sampleRate=sr;r.targetSamples=targetCount;
    r.sourceMidi.assign(126,60.f);r.targetMidi.assign(126,63.f);r.timeMap={{0.,0.},{.18,.13},{.625,.5}};
    backend::Mld3Renderer dsp;
    juce::AudioBuffer<float> results[2];
    for(int k=0;k<2;++k)
    {
        r.mode=k?backend::Mld3Mode::smooth:backend::Mld3Mode::crisp;
        const auto full=dsp.render(r);results[k]=full;const auto hzOut=f0(full);
        check(k?"smooth_pitch_and_duration":"crisp_pitch_and_duration",full.getNumSamples()==targetCount&&std::abs(hzOut-311.127)<6.);
        log<<"measured_hz="<<hzOut<<"\n";
        auto edited=r;edited.noteGain.assign(126,.3f);const auto quiet=dsp.render(edited);
        check(k?"smooth_gain_once":"crisp_gain_once",quiet.getNumSamples()==targetCount&&full.getNumSamples()==targetCount
            &&std::abs(quiet.getRMSLevel(0,9000,5000)-full.getRMSLevel(0,9000,5000)*.3f)<1.e-6f);
        edited=r;edited.formantSemitones.assign(126,4.f);const auto shaped=dsp.render(edited);
        check(k?"smooth_formant_changes_audio":"crisp_formant_changes_audio",shaped.getNumSamples()==targetCount&&full.getNumSamples()==targetCount
            &&std::abs(f0(shaped)-311.127)<6.&&std::abs(shaped.getRMSLevel(0,9000,5000)-full.getRMSLevel(0,9000,5000))>1.e-4f);
        edited=r;std::fill_n(edited.sourceMidi.begin(),24,0.f);std::fill_n(edited.targetMidi.begin(),24,0.f);
        const auto uv=dsp.render(edited);bool clean=uv.getNumSamples()==targetCount;
        if(clean)for(int i=0;i<5760;++i){const auto pos=double(i)*(.13/.18);const int a=int(pos);const float dry=source.getSample(0,a)+float(pos-a)*(source.getSample(0,a+1)-source.getSample(0,a));clean&=std::abs(dry-uv.getSample(0,i))<1.e-6f;}
        check(k?"smooth_unvoiced_preserves_dry_clock":"crisp_unvoiced_preserves_dry_clock",clean);
    }
    check("two_distinct_kernels",results[0].getNumSamples()==targetCount&&results[1].getNumSamples()==targetCount&&
        !std::equal(results[0].getReadPointer(0),results[0].getReadPointer(0)+targetCount,results[1].getReadPointer(0)));
    const auto file=out.getChildFile("source.wav");
    juce::WavAudioFormat format;auto stream=file.createOutputStream();
    std::unique_ptr<juce::AudioFormatWriter> writer(stream?format.createWriterFor(stream.release(),sr,1,24,{},0):nullptr);
    if(!writer||!writer->writeFromAudioSampleBuffer(source,0,sourceCount))return false;
    writer.reset();
    ProjectData data;TrackData track;track.id="m3-track";track.name="MLD3 test";track.trackType=TrackType::hachi;
    track.nativeNsfAudio=true;track.compose=true;track.normalizeVolume=false;
    ClipData clip;clip.id="m3-owner";clip.sourceFile=file;clip.durationSeconds=.625;clip.sourceDurationSeconds=.5;clip.sourceTimeMap={{0,0},{.18,.13},{.625,.5}};
    NoteData note;note.id="m3-note";note.label="a";note.durationSeconds=.625;note.midiNote=63;note.sourceMidiCenter=60;note.sourcePitchMeasured=true;note.nativeIndependentPitch=true;note.contour={{0,0,0,true},{.625,0,0,true}};
    clip.notes={note};track.clips={clip};data.tracks={track};
    AudioEngine engine(false);engine.prepareToPlay(512,sr);
    for(int k=0;k<2;++k)
    {
        const auto mode=k?PitchAlgorithm::mld3Smooth:PitchAlgorithm::mld3;
        data.tracks[0].pitchAlgorithm=mode;
        ProjectModel model;model.resetDocument(data);juce::String error;
        const auto path=out.getChildFile(k?"smooth.hjpx":"crisp.hjpx");
        const bool saved=model.save(path,error);ProjectModel cold;
        const bool loaded=saved&&cold.load(path,error)&&cold.snapshot().tracks.at(0).pitchAlgorithm==mode;
        check(k?"smooth_cold_codec":"crisp_cold_codec",loaded);
        if(!loaded)continue;
        engine.syncProject(cold.snapshot());
        const auto deadline=juce::Time::getMillisecondCounterHiRes()+15000;
        while(juce::Time::getMillisecondCounterHiRes()<deadline){const auto progress=engine.renderProgress();if(!progress||*progress>=.999999)break;juce::Thread::sleep(3);}
        const auto backend=engine.activeRenderBackends();log<<"backend="<<backend<<"\n";
        const auto wav=out.getChildFile(k?"smooth.wav":"crisp.wav");
        check(k?"smooth_authority_and_export":"crisp_authority_and_export",backend.contains(k?"smooth-case6":"crisp-case5")
            &&engine.activeRenderWarnings().isEmpty()&&engine.exportWav(wav,error));
    }
    std::cout<<log<<std::endl;
    return out.getChildFile("verification.txt").replaceWithText(log)&&ok;
}
}
