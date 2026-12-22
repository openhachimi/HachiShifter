#pragma once
#include "../AudioEngine.h"
#include "../backend/Mld3Renderer.h"
#include <algorithm>
#include <cmath>
#include <iostream>

namespace hachi
{
inline bool runMld3MelodicSmoke(const juce::File& out)
{
    if(out.createDirectory().failed())return false;
    constexpr int sr=48000,sourceCount=24000,targetCount=30000;
    juce::AudioBuffer<float> source(1,sourceCount),tone(1,sourceCount);
    constexpr double hz=261.6255653;
    for(int i=0;i<sourceCount;++i)
    {
        const auto p=juce::MathConstants<double>::twoPi*hz*i/sr;
        tone.setSample(0,i,float(.17*std::sin(p)));
        source.setSample(0,i,float(.17*std::sin(p)+.05*std::sin(2*p+.3)));
    }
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
    // Two noise bands separated at source 300 ms. The nonuniform map below
    // moves this transition to 150 ms without changing either local spectrum.
    juce::AudioBuffer<float> noise(1,sourceCount),silence(1,sourceCount);
    silence.clear();
    juce::Random random(0x71b52);
    double phase=0.;
    for(int i=0;i<sourceCount;++i)
    {
        const double carrier=i<14400?5200.:2900.;
        phase+=juce::MathConstants<double>::twoPi*(carrier+1800.*(2.*random.nextDouble()-1.))/sr;
        noise.setSample(0,i,float(.15*std::sin(phase)));
    }
    // One-sample correlation estimates the centre frequency of a narrow band
    // even when its phase is random. Reject empty or effectively silent output.
    const auto bandHz=[](const juce::AudioBuffer<float>& b,int start,int end){
        if(b.getNumChannels()<1||b.getNumSamples()<end||b.getRMSLevel(0,start,end-start)<.025f)return 0.;
        double xy=0.,xx=0.,yy=0.;
        for(int i=start+1;i<end;++i)
        {
            const double x=b.getSample(0,i-1),y=b.getSample(0,i);
            xy+=x*y;xx+=x*x;yy+=y*y;
        }
        return sr*std::acos(std::clamp(xy/std::sqrt(xx*yy),-1.,1.))/juce::MathConstants<double>::twoPi;
    };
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
        // Missing frames are recoverable only from periodic PCM with both
        // authorisations. Use a different target from either neighbour.
        int recovered=0;
        edited=r;
        edited.input=&tone;
        edited.sourceRecoveryObserver=[&](int count){recovered=count;};
        edited.sourceMidiHint=r.sourceMidi;
        edited.targetMidiIntent=r.targetMidi;
        std::fill_n(edited.sourceMidi.begin()+32,33,0.f);
        std::fill_n(edited.targetMidi.begin()+32,33,0.f);
        std::fill_n(edited.targetMidiIntent.begin()+32,33,65.f);
        const auto repaired=dsp.render(edited);
        const auto recoveredHz=f0(repaired);
        log<<"recovered_frames="<<recovered<<" repaired_hz="<<recoveredHz<<"\n";
        check(k?"smooth_recover_pitch_gap":"crisp_recover_pitch_gap",
            repaired.getNumSamples()==targetCount&&recovered==33&&std::abs(recoveredHz-349.228)<6.);

        recovered=0;
        edited.targetMidiIntent.assign(101,0.f);
        edited.sourceMidi.assign(101,0.f);
        edited.targetMidi.assign(101,0.f);
        edited.sourceMidiHint.assign(101,60.f);
        edited.targetSamples=sourceCount;
        edited.timeMap.clear();
        const auto identity=dsp.render(edited);
        check(k?"smooth_unvoiced_identity":"crisp_unvoiced_identity",
            recovered==0&&identity.getNumSamples()==sourceCount&&identity.getNumChannels()==1
            &&std::equal(tone.getReadPointer(0),tone.getReadPointer(0)+sourceCount,identity.getReadPointer(0)));

        recovered=0;
        edited.input=&noise;
        edited.sourceMidi.assign(126,0.f);
        edited.targetMidi.assign(126,0.f);
        edited.sourceMidiHint=r.sourceMidi;
        edited.targetMidiIntent=r.targetMidi;
        edited.targetSamples=targetCount;
        edited.timeMap={{0.,0.},{.15,.30},{.625,.5}};
        const auto uv=dsp.render(edited);
        const auto compressedHz=bandHz(uv,1440,5760),stretchedHz=bandHz(uv,10080,13920);
        log<<"uv_compressed_hz="<<compressedHz<<" uv_stretched_hz="<<stretchedHz<<"\n";
        check(k?"smooth_unvoiced_piecewise_clock":"crisp_unvoiced_piecewise_clock",
            uv.getNumSamples()==targetCount&&recovered==0
            &&std::abs(compressedHz-bandHz(noise,2880,11520))<500.
            &&std::abs(stretchedHz-bandHz(noise,15600,22080))<350.);

        recovered=0;
        edited.input=&silence;
        const auto silent=dsp.render(edited);
        check(k?"smooth_no_recovery_on_silence":"crisp_no_recovery_on_silence",
            recovered==0&&silent.getNumSamples()==targetCount&&silent.getNumChannels()==1&&silent.getMagnitude(0,targetCount)==0.f);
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
    // Zero gain is an intentional render, never a request for dry source audio.
    for(const auto algo:{PitchAlgorithm::mld3,PitchAlgorithm::mld3Smooth,PitchAlgorithm::mld5})
    {
        auto silent=data;
        silent.tracks.front().pitchAlgorithm=algo;
        silent.tracks.front().clips.front().notes.front().gain=0.f;
        engine.syncProject(silent,true);
        const auto deadline=juce::Time::getMillisecondCounterHiRes()+20000.;
        while(engine.renderProgress()&&juce::Time::getMillisecondCounterHiRes()<deadline)juce::Thread::sleep(4);
        const auto name=algo==PitchAlgorithm::mld3?"crisp":algo==PitchAlgorithm::mld3Smooth?"smooth":"mld5";
        const auto wav=out.getChildFile(juce::String(name)+"-muted.wav");
        juce::String err;
        bool silentOk=engine.exportWav(wav,err);
        juce::AudioFormatManager formats;formats.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(wav));
        juce::AudioBuffer<float> pcm(2,targetCount);
        engine.refreshNativeWaveforms();
        const auto peaks=engine.nativeClipWaveforms();
        check(algo==PitchAlgorithm::mld3?"crisp_silent_gain":algo==PitchAlgorithm::mld3Smooth?"smooth_silent_gain":"mld5_silent_gain",
            silentOk&&peaks&&peaks->size()==1&&reader&&reader->lengthInSamples==targetCount
            &&reader->read(&pcm,0,targetCount,0,true,true)&&pcm.getMagnitude(0,targetCount)<1.e-6f);
    }
    // A saved WCSNDM track must retain its kernel when another one uses Smooth.
    {
        auto mixed=data; auto wcs=track;wcs.id="wcs-k1";wcs.clips.clear();
        wcs.pitchAlgorithm=wcs.lastWcsKernel=PitchAlgorithm::wcsK1;
        mixed.tracks.push_back(wcs);mixed.referencePitchHz=432.;
        ProjectModel model,cold;model.resetDocument(mixed);juce::String error;
        const auto saved=out.getChildFile("smooth-k1-432.hjpx");
        bool good=model.save(saved,error)&&cold.load(saved,error);
        const auto doc=cold.snapshot();
        check("smooth_and_K1_keep_independent_keys",good&&doc.tracks.size()==2
            &&doc.tracks.front().pitchAlgorithm==PitchAlgorithm::mld3Smooth
            &&doc.tracks.back().pitchAlgorithm==PitchAlgorithm::wcsK1
            &&std::abs(doc.referencePitchHz-432.)<.01);
    }
    {
        auto vc=data;
        auto& t=vc.tracks.front();t.pitchAlgorithm=PitchAlgorithm::mld5;
        auto& c=t.clips.front();
        c.durationSeconds=.08;c.sourceDurationSeconds=.08;c.sourceTimeMap={{0,0},{.04,.035},{.08,.08}};
        auto& n=c.notes.front();n.durationSeconds=.08;n.contour.back().timeSeconds=.08;
        n.pronunciationKind=PronunciationKind::transition;
        ProjectModel model;model.resetDocument(vc);juce::String error;
        check("VC_diagnostic_fixture",model.save(out.getChildFile("short-vc.hjpx"),error));
    }
    // Three independent source owners. The first join overlaps by 50 ms,
    // the next is a zero-width cut. Keep the last authored fade intact.
    auto& grouped=data.tracks.front();grouped.clips.clear();grouped.volume=.25f;
    for(int i=0;i<3;++i)
    {
        auto part=clip;part.id="owner-"+juce::String(i);
        part.startSeconds=i==0?0.:i==1?.575:1.20;
        part.notes.front().id="note-"+juce::String(i);
        part.notes.front().midiNote=float(63+i);
        part.sourceFile=out.getChildFile(part.id+".wav");
        if(!file.copyFileTo(part.sourceFile))return false;
        if(i==2)part.fadeOutSeconds=.015;
        grouped.clips.push_back(part);
    }
    ProjectModel connected;connected.resetDocument(data);juce::String issue;
    const bool joined=connected.setNativeVirtualConnection({"note-0","note-1","note-2"},true,issue);
    check("MLD3_virtual_owners",joined);
    if(!joined)log<<"group error: "<<issue<<"\n";
    if(joined)
    {
        const auto save=out.getChildFile("connected.hjpx");
        ProjectModel reopened;
        check("MLD3_virtual_reopen",connected.save(save,issue)&&reopened.load(save,issue)
            &&!reopened.snapshot().tracks.front().nativeVirtualGroups.empty());
        auto fixture=reopened.snapshot();
        for(const auto algo:{PitchAlgorithm::mld3,PitchAlgorithm::mld3Smooth,PitchAlgorithm::mld5})
        {
            fixture.tracks.front().pitchAlgorithm=algo;
            engine.syncProject(fixture,true);
            const auto deadline=juce::Time::getMillisecondCounterHiRes()+20000.;
            while(engine.renderProgress()&&juce::Time::getMillisecondCounterHiRes()<deadline)juce::Thread::sleep(4);
            engine.refreshNativeWaveforms();
            const auto peaks=engine.nativeClipWaveforms();
            const auto name=algo==PitchAlgorithm::mld3?"crisp":algo==PitchAlgorithm::mld3Smooth?"smooth":"mld5";
            check(algo==PitchAlgorithm::mld3?"crisp_group":algo==PitchAlgorithm::mld3Smooth?"smooth_group":"mld5_group",
                engine.activeRenderWarnings().isEmpty()&&peaks&&peaks->size()==3
                &&engine.exportWav(out.getChildFile(juce::String(name)+"-group.wav"),issue,{},0.,1.825,{48000,2,24}));
            log<<name<<": "<<engine.activeRenderBackends()<<" "<<issue<<" "<<engine.activeRenderWarnings()<<"\n";
        }
    }
    std::cout<<log<<std::endl;
    return out.getChildFile("verification.txt").replaceWithText(log)&&ok;
}
}
