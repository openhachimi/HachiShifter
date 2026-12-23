#pragma once
namespace hachi {
inline bool checkConsonantClocks(const juce::File& dir)
{
    if(dir.exists()||!dir.createDirectory())return false;
    constexpr int rate=48000;
    constexpr double c=.24,d=.96;
    juce::String error;
    for(bool voiced:{true,false}){
        const juce::String kind=voiced?"voiced":"fricative";
        const auto wav=dir.getChildFile(kind+".wav");
        juce::AudioBuffer<float> pcm(1,rate);juce::Random random(12345);
        double phase=0.;
        for(int i=0;i<rate;++i){
            const double t=i/double(rate)-.02;
            const double ramp=std::clamp((t-c+.004)/.008,0.,1.);
            const auto angle=juce::MathConstants<double>::twoPi*t;
            phase+=juce::MathConstants<double>::twoPi*(4200.+(random.nextDouble()-.5)*3800.)/rate;
            const auto onset=voiced?.09*(std::sin(180*angle)+.24*std::sin(360*angle)):.085*std::sin(phase);
            const auto vowel=.23*(std::sin(300*angle)+.21*std::sin(600*angle));
            pcm.setSample(0,i,float(((1.-ramp)*onset+ramp*vowel)*std::clamp(std::min(t,d-t)/.006,0.,1.)));
        }
        juce::WavAudioFormat fmt;auto out=wav.createOutputStream();if(!out)return false;
        std::unique_ptr<juce::AudioFormatWriter> writer(fmt.createWriterFor(out.release(),rate,1,24,{},0));
        if(!writer||!writer->writeFromAudioSampleBuffer(pcm,0,rate))return false;writer.reset();
        const auto hash=juce::SHA256(wav).toHexString();
        for(const auto alg:{PitchAlgorithm::mld3,PitchAlgorithm::mld5})for(const int velocity:{100,50,150}){
            const auto tag=kind+"-"+(alg==PitchAlgorithm::mld3?"mld3":"mld5")+"-"+juce::String(velocity);
            NoteData n;n.id="n";n.label="test";n.durationSeconds=d;n.consonantSeconds=c;n.utauConsonantVelocity=100;
            n.nativeIndependentPitch=true;n.sourcePitchMeasured=true;n.pitchUserAuthored=true;
            n.midiNote=n.sourceMidiCenter=float(69.+12.*std::log2(300./440.));
            n.nativeSourceStartSeconds=.02;n.nativeSourceEndSeconds=.98;
            for(int j=0;j<=192;++j){const double t=j*.005;const float cents=t<c&&voiced?float(1200.*std::log2(180./300.)):0.f;
                PitchPoint point;point.timeSeconds=t;point.relativeCents=point.withoutVibratoCents=point.manualTargetCents=cents;
                point.voiced=voiced||t>=c;point.hasManualTarget=true;n.contour.push_back(point);}
            ClipData clip;clip.id="sample";clip.sourceFile=wav;clip.sourceOffsetSeconds=.02;clip.durationSeconds=clip.sourceDurationSeconds=d;
            clip.sourceTimeMap={{0,0},{c,c},{d,d}};clip.notes={n};
            TrackData tr;tr.id="voice";tr.trackType=TrackType::hachi;tr.pitchAlgorithm=alg;tr.normalizeVolume=false;tr.clips={clip};
            ProjectData seed;seed.tracks={tr};ProjectModel model;model.resetDocument(seed);
            if(velocity!=100&&!model.setNotesUtauConsonantVelocity({"n"},velocity,&error)){std::cout<<error<<std::endl;return false;}
            const auto data=model.snapshot();const auto& track=data.tracks.front();const auto& owner=track.clips.front();
            const auto request=AudioEngine::diagnosticNativeRequest(owner,track);
            const auto expected=c*std::exp2((100.-velocity)/100.);bool edge=false;
            const auto at=size_t(std::lround(expected*.5*1000./request.framePeriodMs));
            if(at>=request.sourceMidi.size()||at>=request.targetMidi.size())return false;
            std::cout<<tag<<" onset sourceMidi="<<request.sourceMidi[at]<<" targetMidi="<<request.targetMidi[at]<<std::endl;
            juce::String rows="target_seconds,source_seconds\n";
            for(const auto& point:request.timeMap){
                rows<<juce::String(point.targetSeconds,10)<<","<<juce::String(request.sourceOffsetSeconds+point.sourceSeconds,10)<<"\n";
                edge|=std::abs(point.targetSeconds-expected)<1.e-7&&std::abs(point.sourceSeconds-c)<1.e-7;
            }
            if(!dir.getChildFile(tag+".csv").replaceWithText(rows)||!model.save(dir.getChildFile(tag+".hjpx"),error))return false;
            AudioEngine engine(false);engine.prepareToPlay(512,rate);engine.syncProject(data,true);
            for(int j=0;j<6000&&engine.renderProgress();++j)juce::Thread::sleep(10);
            WavExportOptions opts;opts.channels=1;opts.sampleRate=rate;opts.bitDepth=16;
            const auto backend=engine.activeRenderBackends();
            const bool exported=!engine.renderProgress()&&engine.hasCurrentRenderedAudio()&&engine.activeRenderWarnings().isEmpty()
                &&engine.exportWav(dir.getChildFile(tag+".wav"),error,tr.id,0,d,opts);
            std::cout<<tag<<" edge="<<edge<<" offset="<<request.sourceOffsetSeconds<<" duration="<<request.sourceDurationSeconds
                <<" backend="<<backend<<" export="<<exported<<" "<<error<<engine.activeRenderWarnings()<<std::endl;
            if(!exported||!edge||backend.isEmpty()||std::abs(request.sourceOffsetSeconds-.02)>1.e-7
                ||std::abs(request.sourceDurationSeconds-d)>1.e-7||std::abs(request.targetDurationSeconds-d)>1.e-7)return false;
        }
        if(hash!=juce::SHA256(wav).toHexString())return false;
    }
    return true;
}
}
