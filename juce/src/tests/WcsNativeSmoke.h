#pragma once
#include "../WcsTonePanel.h"
#include "../backend/WcsNativeRenderer.h"
#include "../backend/WcsNeural.h"
namespace hachi
{
inline bool runWcsNativeSmoke(const juce::File& root,const juce::String& path)
{
    root.createDirectory();bool pass=true;juce::String error;
    const auto check=[&](juce::String name,bool success){pass&=success;std::cout<<name<<"="<<success<<" "<<error<<std::endl;error.clear();};
    constexpr int rate=48000;
    ProjectData seed;TrackData t;t.id="lead";t.trackType=TrackType::hachi;t.compose=true;t.pitchAlgorithm=PitchAlgorithm::wcsK2;
    t.renderOrder=RenderOrder::stretchSpliceThenPitch;t.normalizeVolume=false;t.smoothOverlaps=false;t.stretchAlgorithm=StretchAlgorithm::melodyneHybrid;
    auto assembly=std::make_shared<backend::NsfHifiganSourceAssembly>();
    for(int p=0;p<2;++p){
        auto source=std::make_shared<juce::AudioBuffer<float>>(1,rate);
        const double freq=p?300.:220.;
        for(int i=0;i<rate;i++){const double a=juce::MathConstants<double>::twoPi*i*freq/rate+.2*p;
            source->setSample(0,i,float(.09*std::sin(a)+.03*std::sin(2*a)+.012*std::sin(3*a)+.005*std::sin(7*a)));}
        ClipData c;c.id=p?"clip-b":"clip-a";c.startSeconds=p?.35:0.;c.durationSeconds=.55;c.sourceDurationSeconds=.6;
        c.sourceTimeMap={{0,0},{.23,.19},{.55,.6}};c.sourceFile=root.getChildFile(c.id+".wav");
        auto stream=c.sourceFile.createOutputStream();if(!stream)return false;stream->setPosition(0);stream->truncate();juce::WavAudioFormat fmt;
        std::unique_ptr<juce::AudioFormatWriter> writer(fmt.createWriterFor(stream.release(),rate,1,24,{},0));if(!writer||!writer->writeFromAudioSampleBuffer(*source,0,rate))return false;
        NoteData n;n.id=p?"b":"a";n.label="a";n.midiNote=64;n.sourceMidiCenter=float(69+12*std::log2(freq/440.));n.sourcePitchMeasured=true;n.durationSeconds=.55;
        n.nativeIndependentPitch=true;n.contour={{0,0,0,true},{.55,0,0,true}};c.notes={n};t.clips.push_back(c);
        auto& part=assembly->emplace_back();part.source=source;part.sampleRate=rate;part.supportFrom=c.startSeconds;part.supportTo=c.startSeconds+.55;
        part.sourceMidiAt=[midi=n.sourceMidiCenter](double){return midi;};part.timeMap={{c.startSeconds,0},{c.startSeconds+.23,.19},{c.startSeconds+.55,.6}};
    }
    seed.tracks={t};ProjectModel model;model.resetDocument(seed);
    check("legacy_engine_not_selectable",!parsePitchAlgorithm("llsm2")&&pitchAlgorithmName(PitchAlgorithm::wcsK2)=="wcsndm-k2");
    check("model_creates_native_group",model.createNativeVirtualConnection({"a","b"},false,error).isNotEmpty());if(!pass)return false;
    auto linked=model.snapshot();backend::WcsLane lane{3,18,true,{{0,-10},{.5,65},{1,25}}};
    check("batch_curve",model.editWcsLane(t.id,{"a","b"},lane,model.revisionNumber()));
    auto edited=model.snapshot();auto values=edited.tracks[0].clips[1].notes[0].wcsTone;
    check("curve_interpolation",std::abs(values.at(.25)[3]-27.5)<.001);
    model.undo();check("batch_single_undo",model.snapshot().tracks[0].clips[0].notes[0].wcsTone.lanes.empty());model.redo();
    const auto copy=root.getChildFile("controls.hjpx");ProjectModel loaded;
    check("tone_round_trip",model.save(copy,error)&&loaded.load(copy,error)&&loaded.snapshot().tracks[0].clips[1].notes[0].wcsTone==values);
    I18n lang;lang.setLanguage(I18n::Language::zhCN);backend::WcsLane applied;
    auto facts=model.selectedNoteFacts({"a","b"},"a");bool continuous=false;int selectedKernel=-1;
    WcsTonePanel panel(facts.notes,facts.absoluteStarts,[&](auto key){return lang.text(key);},[&](const auto& v,bool span,int id){if(v)applied=*v;continuous=span;selectedKernel=id;return true;});
    for(auto* child:panel.getChildren()){
        if(auto* box=dynamic_cast<juce::ComboBox*>(child)){
            const bool kernel=box->getComponentID()=="wcs-note-kernel";
            if(kernel)check("only_inherit_HF_HN",box->getNumItems()==3&&box->indexOfItemId(1)>=0&&box->indexOfItemId(19)>=0&&box->indexOfItemId(20)>=0);
            box->setSelectedId(kernel?19:4,juce::sendNotificationSync);
        }
        if(auto* toggle=dynamic_cast<juce::ToggleButton*>(child);toggle&&toggle->getComponentID()=="wcs-span")toggle->setToggleState(true,juce::sendNotificationSync);
    }
    if(auto out=root.getChildFile("tone.png").createOutputStream())juce::PNGImageFormat().writeImageToStream(panel.createComponentSnapshot(panel.getLocalBounds()),*out);
    const juce::Point<float> point{116,151};const auto when=juce::Time::getCurrentTime();
    const juce::MouseEvent click(juce::Desktop::getInstance().getMainMouseSource(),point,juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier),1,0,0,0,0,&panel,&panel,when,point,when,1,false);
    panel.mouseDown(click);panel.mouseUp(click);
    for(auto* c:panel.getChildren())if(auto* b=dynamic_cast<juce::TextButton*>(c);b&&b->getButtonText().contains("(2)"))b->onClick();
    check("actual_curve_gesture",applied.valid()&&applied.enabled&&applied.parameter==3&&applied.points.size()==4);
    check("actual_kernel_and_continuous",continuous&&selectedKernel==19&&model.editWcsSelection(t.id,{"a","b"},applied,true,selectedKernel,model.revisionNumber()));
    const auto joinedEdits=model.snapshot();const auto& ca=joinedEdits.tracks[0].clips[0].notes[0];const auto& cb=joinedEdits.tracks[0].clips[1].notes[0];
    check("overlap_shares_absolute_curve",ca.wcsKernel==PitchAlgorithm::wcsHF&&cb.wcsKernel==ca.wcsKernel&&std::abs(ca.wcsTone.at(.45/.55)[3]-cb.wcsTone.at(.1/.55)[3])<.001f&&ca.wcsTone!=cb.wcsTone);
    check("batch_one_undo",model.undo()&&model.snapshot().tracks[0].clips[0].notes[0].wcsKernel==std::nullopt&&model.redo());
    check("inherit_keeps_tone",model.editWcsSelection(t.id,{"a"},{},false,0,model.revisionNumber())&&model.snapshot().tracks[0].clips[0].notes[0].wcsTone==ca.wcsTone);
    check("reject_non_native_override",!model.editWcsSelection(t.id,{"a"},{},false,7,model.revisionNumber()));
    const auto mixFile=root.getChildFile("mixed.hjpx");ProjectModel reopened;
    check("legacy_kernel_codec_retained",model.editWcsSelection(t.id,{"b"},{},false,16,model.revisionNumber()));
    check("mixed_override_reload",model.save(mixFile,error)&&reopened.load(mixFile,error)&&!reopened.snapshot().tracks[0].clips[0].notes[0].wcsKernel&&reopened.snapshot().tracks[0].clips[1].notes[0].wcsKernel==PitchAlgorithm::wcsK1);
    auto stale=model.revisionNumber();model.setTrackPitchAlgorithm(t.id,PitchAlgorithm::world);
    check("non_wcs_ignores_tone",!model.editWcsLane(t.id,{"a"},applied,stale)&&!model.editWcsLane(t.id,{"a"},applied,model.revisionNumber())&&AudioEngine::diagnosticNativeRequest(edited.tracks[0].clips[0],model.snapshot().tracks[0]).wcsTone.empty());
    auto split=seed;split.tracks[0].clips[0].notes[0].wcsTone=values;model.resetDocument(split);
    auto halfId=model.splitNote("a",.275);auto halves=model.snapshot().tracks[0].clips[0].notes;
    check("split_continuous_tone",halfId.isNotEmpty()&&halves.size()==2&&halves[0].wcsTone.at(1)[3]==65&&halves[1].wcsTone.at(0)[3]==65);
    const auto play=[&](AudioEngine& engine,const ProjectData& data,double start,int samples,juce::String label){
        engine.stop();engine.prepareToPlay(512,rate);engine.syncProject(data);
        const bool realTrack=label.startsWith("real-");
        auto deadline=juce::Time::getMillisecondCounterHiRes()+(realTrack?900000.:60000.);while(engine.renderProgress()&&juce::Time::getMillisecondCounterHiRes()<deadline)juce::Thread::sleep(10);
        const auto names=engine.activeRenderBackends();error=engine.activeRenderWarnings();std::cout<<"backend "<<names<<std::endl;
        check(label+"_render",!engine.renderProgress()&&error.isEmpty()&&engine.diagnosticScheduledNsfUtauRenders()==0);
        check(label+"_route",names.contains(pitchAlgorithmName(data.tracks.front().pitchAlgorithm))&&names.contains("source-assembly")&&!names.containsIgnoreCase("utau"));
        juce::AudioBuffer<float> out(2,samples);out.clear();engine.setPosition(start);engine.play();
        for(int i=0;i<samples;i+=512)engine.getNextAudioBlock({&out,i,std::min(512,samples-i)});engine.stop();
        check(label+"_play",std::isfinite(out.getMagnitude(0,samples))&&out.getRMSLevel(0,0,samples)>.0001f);
        return out;
    };
    const auto frequency=[](const auto& pcm,int first){double best=-1,answer=0;
        for(int lag=115;lag<=250;++lag){double ab=0,aa=0,bb=0;for(int i=first;i<first+3200;++i){double a=pcm.getSample(0,i),b=pcm.getSample(0,i+lag);ab+=a*b;aa+=a*a;bb+=b*b;}
            if(aa*bb>1.e-13&&ab/std::sqrt(aa*bb)>best){best=ab/std::sqrt(aa*bb);answer=48000./lag;}}
        return answer;};
    {
        AudioEngine mix(false);auto mixed=reopened.snapshot();play(mix,mixed,0,43200,"mixed");
        check("two_kernels_one_group",mix.activeRenderBackends().contains("wcsndm-k1")&&mix.activeRenderBackends().contains("wcsndm-k2"));
        mixed.tracks[0].clips[1].notes[0].wcsKernel.reset();play(mix,mixed,0,43200,"inherited");
        check("override_invalidates_group",!mix.activeRenderBackends().contains("wcsndm-k1"));
        auto one=seed.tracks[0].clips[0];one.notes[0].durationSeconds=.275;auto tail=one.notes[0];tail.id="tail";tail.startSeconds=.275;tail.wcsKernel=PitchAlgorithm::wcsK1;one.notes.push_back(tail);
        auto r=AudioEngine::diagnosticNativeRequest(one,t);backend::WcsNativeRenderer::Components evidence;
        auto out=backend::WcsNativeRenderer::render(*assembly->front().source,26400,rate,r,nullptr,{},&evidence);
        check("same_take_two_kernels",evidence.kernels.size()==2&&out.getNumSamples()==26400&&out.getRMSLevel(0,13000,400)>.0001f);
    }
    const auto ready=[](PitchAlgorithm a){return (a!=PitchAlgorithm::wcsHF&&a!=PitchAlgorithm::wcsHN)||backend::wcs_neural::available({},a==PitchAlgorithm::wcsHN);};
    for(auto& choice:nativeWcsChoices){
        const auto algo=choice.algorithm;
        const auto name=pitchAlgorithmName(algo);std::cout<<name<<std::endl;
        if(!ready(algo)){std::cout<<name<<"_model_unavailable=SKIP"<<std::endl;continue;}
        backend::Mld5FileRenderRequest req;req.sourceAssembly=assembly;req.targetMidi.assign(181,64.f);req.referencePitchHz=432.;
        auto testTrack=t;testTrack.pitchAlgorithm=algo;
        req.pitchBackend=AudioEngine::diagnosticNativeRequest(t.clips[0],testTrack).pitchBackend;
        model.resetDocument(linked);model.setTrackPitchAlgorithm(t.id,algo);
        auto file=root.getChildFile(name+".hjpx");ProjectModel saved;
        check(name+"_round_trip",model.save(file,error)&&saved.load(file,error)&&saved.snapshot().tracks.front().pitchAlgorithm==algo
            &&saved.snapshot().tracks.front().renderOrder==RenderOrder::stretchSpliceThenPitch&&parsePitchAlgorithm(name)==algo);
        auto draw=[&](double gain,bool gap){for(int p=0;p<2;p++)(*assembly)[p].gainAt=[=](double t){const double x=std::clamp((t-.35)/.2,0.,1.);return float(gap&&t>=.42&&t<.49?0.:gain*(p?x:1-x));};
            backend::WcsNativeRenderer::Components evidence;
            auto out=backend::WcsNativeRenderer::render(*assembly->front().source,43200,rate,req,nullptr,{},&evidence);
            if(backend::isWcsNeural(req.pitchBackend))check(name+"_single_group_decode",evidence.neuralDecodes==1&&evidence.separatedSources==(algo==PitchAlgorithm::wcsHN?2:0));
            return out;};
        if(backend::isWcsNeural(req.pitchBackend)){
            auto missing=req;missing.hifiganModelDirectory=root.getChildFile("not-installed");bool failed=false;
            try{(void)backend::WcsNativeRenderer::render(*assembly->front().source,43200,rate,missing);}catch(const std::exception&){failed=true;}
            check(name+"_missing_fails_closed",failed);
            auto subset=req;subset.wcsPartKernels={backend::PitchRenderBackend::wcsK1,req.pitchBackend};
            backend::WcsNativeRenderer::Components e;
            auto mixed=backend::WcsNativeRenderer::render(*assembly->front().source,43200,rate,subset,nullptr,{},&e);
            check(name+"_mixed_neural_and_acoustic",e.neuralDecodes==1&&e.kernels.size()==2&&e.separatedSources==(algo==PitchAlgorithm::wcsHN?1:0)
                &&mixed.getNumSamples()==43200&&mixed.getRMSLevel(0,4000,5000)>.0001f&&mixed.getRMSLevel(0,30000,5000)>.0001f);
        }
        auto full=draw(1,false),half=draw(.5,false),gap=draw(1,true);
        check(name+"_size",full.getNumSamples()==43200&&half.getNumSamples()==43200&&gap.getNumSamples()==43200);if(!full.getNumSamples()||!half.getNumSamples()||!gap.getNumSamples())continue;
        for(int pos:{6000,19800,32000}){auto f=frequency(full,pos);std::cout<<"frequency="<<f<<std::endl;check(name+"_reference_pitch_"+juce::String(pos),std::abs(f-432*std::exp2(-5./12))<5);}
        auto ratio=half.getRMSLevel(0,4000,35000)/full.getRMSLevel(0,4000,35000);std::cout<<"gain ratio="<<ratio<<std::endl;
        check(name+"_gain_once",std::abs(ratio-.5)<.04);check(name+"_silent_gap",gap.getMagnitude(0,20160,3360)==0.f);
        if(backend::usesWcsK1(req.pitchBackend)){
            // Read both source components from this exact render, not a second
            // noise realisation. Verify the donor, calibration and actual sum.
            const bool v1=algo==PitchAlgorithm::wcsV1,v2=algo==PitchAlgorithm::wcsV2;
            auto bend=req;
            for(int i=0;i<181;i++)bend.targetMidi[i]=i<87?60.f:i>93?72.f:60.f+2.f*(i-87);
            const auto knots=bend.targetMidi;
            for(int p=0;p<2;++p)(*assembly)[p].gainAt=[p](double t){const double x=std::clamp((t-.35)/.2,0.,1.);return float(p?x:1-x);};
            juce::AudioBuffer<float> residual;
            backend::WcsNativeRenderer::Components parts;
            auto output=backend::WcsNativeRenderer::render(*assembly->front().source,43200,rate,bend,&residual,{},&parts);
            const auto& carrier=v1?parts.k2Harmonic:parts.k1Harmonic;
            const auto& donor=v2?parts.k2Noise:parts.k1Noise;
            const auto& reference=v1?parts.k2Noise:parts.k1Noise;
            const auto energy=[](const auto& y){double e=0;for(float s:y)e+=double(s)*s;return e;};
            const double scale=energy(donor)>43200.e-18?std::sqrt(energy(reference)/energy(donor)):1.;
            bool correct=output.getNumSamples()==43200&&residual.getNumSamples()==43200&&carrier.size()==43200&&donor.size()==43200&&reference.size()==43200;
            double waveformError=0,noiseError=0;
            for(int i=0;correct&&i<43200;++i){const double sample=residual.getSample(0,i);
                noiseError=std::max(noiseError,std::abs(sample-donor[i]*scale));
                waveformError=std::max(waveformError,std::abs(output.getSample(0,i)-sample-carrier[i]));}
            check(name+"_component_identity",correct&&energy(carrier)>.0001&&energy(donor)>1.e-12&&noiseError<1.e-6&&waveformError<1.e-6);
            std::cout<<"harmonic_density="<<parts.harmonicDensity<<" component_error="<<waveformError<<" noise_error="<<noiseError<<std::endl;
            check(name+"_fast_bend",correct&&parts.harmonicDensity>1&&parts.harmonicDensity<=6&&knots==bend.targetMidi
                &&std::abs(frequency(output,10000)-432*std::exp2(-9./12))<6&&output.getRMSLevel(0,20880,1440)>.0001f);
            if(correct){
                auto stream=root.getChildFile(name+"-bend.wav").createOutputStream();juce::WavAudioFormat fmt;
                std::unique_ptr<juce::AudioFormatWriter> writer(fmt.createWriterFor(stream.release(),rate,2,32,{},0));
                juce::AudioBuffer<float> inspection(2,43200);inspection.copyFrom(0,0,output,0,0,43200);inspection.copyFrom(1,0,carrier.data(),43200);
                if(writer)writer->writeFromAudioSampleBuffer(inspection,0,43200);
                // A short integer-lag detector locks to sidebands on this multi-harmonic fixture.
                // Check both signals independently over a band containing both sources,
                // the starting pitch, arrival, and their first overtones (1 Hz bins).
                const auto peak=[&](int channel,int start){
                    constexpr int length=6400;constexpr double tau=juce::MathConstants<double>::twoPi;
                    double best=0;int answer=0;
                    std::vector<double> window(length);for(int i=0;i<length;++i)window[i]=inspection.getSample(channel,start+i)*(1-std::cos(tau*i/length));
                    for(int f=100;f<=1200;++f){double c=2*std::cos(tau*f/rate),a=0,b=0;
                        for(auto s:window){double next=s+c*a-b;b=a;a=next;}
                        double power=a*a+b*b-c*a*b;if(power>best){answer=f;best=power;}}
                    return answer;};
                for(int ch:{0,1}){auto from=peak(ch,10000),to=peak(ch,27500);
                    std::cout<<"channel="<<ch<<" start_hz="<<from<<" arrival_hz="<<to<<std::endl;
                    check(name+"_octave_arrival_"+juce::String(ch),std::abs(from-432*std::exp2(-9./12))<2&&std::abs(to-432*std::exp2(3./12))<2);}}
            auto cancelled=backend::WcsNativeRenderer::render(*assembly->front().source,43200,rate,bend,nullptr,[]{return true;});
            check(name+"_cancellation",cancelled.getNumSamples()==0);
        }
        auto data=linked;data.tracks[0].pitchAlgorithm=algo;AudioEngine engine(false);
        auto before=play(engine,data,0,43200,name);data.tracks[0].clips[0].notes[0].wcsTone=values;
        auto after=play(engine,data,0,43200,name+"_edit");check(name+"_cache_invalidated",!std::equal(before.getReadPointer(0),before.getReadPointer(0)+43200,after.getReadPointer(0)));
        check(name+"_export",engine.exportWav(root.getChildFile(name+".wav"),error,t.id,0,.9));
        const auto original=AudioEngine::diagnosticNativeRequest(t.clips[0],data.tracks[0]);
        auto active=original;active.wcsTone.resize(active.targetMidi.size());
        for(int j=0;j<14;j++)for(auto& frame:active.wcsTone)frame[j]=backend::wcsMax(j)*.2f;
        auto controlled=backend::WcsNativeRenderer::render(*assembly->front().source,26400,rate,active);
        check(name+"_14_controls_finite",controlled.getNumSamples()==26400&&controlled.getMagnitude(0,26400)>.001f&&std::isfinite(controlled.getMagnitude(0,26400)));
        for(int i=0;i<32;i++){engine.refreshNativeWaveforms();const auto snapshot=engine.nativeClipWaveforms();if(snapshot&&!snapshot->empty())break;}
        const auto waves=engine.nativeClipWaveforms();check(name+"_waveforms",waves&&!waves->empty());
        if(backend::wcsHasComponents(req.pitchBackend)){
            double levels[2]{};int j=0;
            for(auto which:{WavExportComponent::breath,WavExportComponent::nonBreath}){
                engine.syncProject(data,true,which);auto end=juce::Time::getMillisecondCounterHiRes()+45000;
                while(engine.renderProgress()&&juce::Time::getMillisecondCounterHiRes()<end)juce::Thread::sleep(10);
                const auto stem=root.getChildFile(name+(j?"-harmonic.wav":"-noise.wav"));
                const bool exported=engine.exportWav(stem,error,t.id,0,.9,{rate,1,32,which});
                juce::AudioFormatManager fm;fm.registerBasicFormats();std::unique_ptr<juce::AudioFormatReader> reader(fm.createReaderFor(stem));
                juce::AudioBuffer<float> pcm(1,43200);pcm.clear();if(reader&&reader->read(&pcm,0,43200,0,true,false))levels[j]=pcm.getRMSLevel(0,0,43200);
                check(name+(j?"_harmonic_export":"_noise_export"),exported&&reader&&reader->lengthInSamples==43200&&levels[j]>1.e-9&&std::isfinite(levels[j])&&engine.activeRenderBackends().contains("source-assembly"));++j;
            }
            check(name+"_distinct_stems",levels[1]>levels[0]*1.2);
        }
        auto owner=data;owner.tracks.front().renderOrder=RenderOrder::processThenSplice;
        engine.syncProject(owner);const auto limit=juce::Time::getMillisecondCounterHiRes()+30000;
        while(engine.renderProgress()&&juce::Time::getMillisecondCounterHiRes()<limit)juce::Thread::sleep(10);
        auto backendNames=engine.activeRenderBackends();error=engine.activeRenderWarnings();
        check(name+"_process_first_distinct",error.isEmpty()&&backendNames.contains(name)&&!backendNames.contains("source-assembly"));
        auto joined=seed;auto& track=joined.tracks[0];track.pitchAlgorithm=algo;auto& a=track.clips[0];auto& b=track.clips[1];
        a.sourceDurationSeconds=.4;b.sourceDurationSeconds=.4;b.sourceOffsetSeconds=.4;b.startSeconds=.55;b.sourceFile=a.sourceFile;
        a.sourceTimeMap=b.sourceTimeMap={{0,0},{.55,.4}};b.notes[0].sourceMidiCenter=57;
        a.glideConnectedToNext=true;b.glideConnectedFromPrevious=true;
        engine.syncProject(joined);const auto until=juce::Time::getMillisecondCounterHiRes()+30000;
        while(engine.renderProgress()&&juce::Time::getMillisecondCounterHiRes()<until)juce::Thread::sleep(10);
        error=engine.activeRenderWarnings();check(name+"_one_contiguous_phrase",error.isEmpty()&&engine.diagnosticMergedPhraseCount()==1&&engine.activeRenderBackends().contains(name));
    }
    if(path.isNotEmpty()){
        ProjectModel real;if(!real.load(juce::File(path),error)){check("fixture",false);return false;}
        auto data=real.snapshot();std::erase_if(data.tracks,[](auto& tr){return !trackShowsAllNativeRegions(tr)||tr.referenceOnly;});if(data.tracks.empty())return false;
        data.tracks.resize(1);auto& tr=data.tracks[0];tr.muted=false;tr.solo=false;tr.renderOrder=RenderOrder::stretchSpliceThenPitch;
        std::erase_if(data.nativeVirtualGroups,[&](auto& g){return g.trackId!=tr.id;});
        std::cout<<"real clips="<<tr.clips.size()<<" groups="<<data.nativeVirtualGroups.size()<<std::endl;
        check("real_group_retained",!data.nativeVirtualGroups.empty()&&!tr.clips.empty());
        for(auto& choice:nativeWcsChoices){
            if(!ready(choice.algorithm))continue;
            tr.pitchAlgorithm=choice.algorithm;AudioEngine engine(false);auto name="real-"+pitchAlgorithmName(choice.algorithm);
            play(engine,data,24.5,72000,name);check(name+"_export",engine.exportWav(root.getChildFile(name+".wav"),error,tr.id,23.8,32.));}
    }
    return pass;
}
}
