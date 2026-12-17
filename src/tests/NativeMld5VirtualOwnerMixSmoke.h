#pragma once
#include "../AudioEngine.h"
#include "../NativeVirtualRenderPlan.h"
#include "../backend/Mld5OverlapPhase.h"
#include <juce_cryptography/juce_cryptography.h>
#include <cmath>
#include <iostream>
#include <array>
#include <algorithm>

namespace hachi
{
// Model-free actual MLD5 DSP through the normal AudioEngine callback. This
// proves routing and transposition, NOT cross-source phase/timbre quality or a
// single-decoder MLD5 source-assembly implementation.
inline bool runNativeMld5VirtualOwnerMixSmoke(const juce::File& output)
{
    const auto root=output.getChildFile("mld5-virtual-owner-mix-"+juce::Uuid().toString());
    if(root.createDirectory().failed())return false;
    bool ok=true;juce::String log,error;
    const auto check=[&](const juce::String& name,bool pass)
    {ok&=pass;log+=juce::String(pass?"PASS ":"FAIL ")+name+(error.isEmpty()?juce::String{}:" | "+error)+"\n";error.clear();};
    const auto finish=[&]
    {
        std::cout<<"native_mld5_virtual_owner_mix="<<ok<<"|output="<<root.getFullPathName()<<std::endl;
        if(!ok)std::cerr<<log<<std::endl;
        return root.getChildFile("verification.txt").replaceWithText(log,false,false,nullptr)&&ok;
    };
    constexpr double rate=48000.,sourceHz=220.;constexpr int sampleCount=72000;
    {
        // Anti-phase voiced input must yield a bounded transition back to
        // the untouched clock; a dry participant and an already aligned pair
        // must not acquire phase offsets.
        constexpr int count=4600;
        std::vector<float> x(count),y(count),gain(count,.5f);
        std::vector<unsigned char> wet(count,1),dry(count,0);
        for(int i=0;i<count;++i)
        {
            x[i]=float(.2*std::sin(i*juce::MathConstants<double>::twoPi*250./rate));
            y[i]=-x[i];
        }
        const auto plan=backend::planMld5OverlapPhase(x,y,wet,wet,gain,gain);
        bool closed=!plan.knots.empty()&&plan.knots.front().sample==0&&plan.knots.back().sample==count-1
            &&plan.knots.front().lag==0&&plan.knots.back().lag==0;
        for(std::size_t i=1;i<plan.knots.size();++i)
            closed&=plan.knots[i].sample>plan.knots[i-1].sample
                &&std::abs(plan.knots[i].lag-plan.knots[i-1].lag)<=12&&std::abs(plan.knots[i].lag)<=144;
        check("mld5_phase_plan_antiphase_returns_bounded_closed_path",closed);
        check("mld5_phase_plan_leaves_aligned_or_dry_owners_untouched",
            backend::planMld5OverlapPhase(x,x,wet,wet,gain,gain).knots.empty()
            &&backend::planMld5OverlapPhase(x,y,wet,dry,gain,gain).knots.empty());
    }
    const auto leftFile=root.getChildFile("left.wav"),rightFile=root.getChildFile("right.wav");
    const auto writeWave=[&](const juce::File& path,double phase)
    {
        juce::AudioBuffer<float> pcm(1,48000);
        for(int i=0;i<pcm.getNumSamples();++i)
            pcm.setSample(0,i,float(.08*std::sin(2*juce::MathConstants<double>::pi*sourceHz*i/rate+phase)));
        auto stream=path.createOutputStream();juce::WavAudioFormat format;
        std::unique_ptr<juce::AudioFormatWriter> writer(stream?format.createWriterFor(stream.release(),rate,1,24,{},0):nullptr);
        return writer&&writer->writeFromAudioSampleBuffer(pcm,0,pcm.getNumSamples());
    };
    check("owned_actual_sine_recordings",writeWave(leftFile,0)&&writeWave(rightFile,.3));
    const auto leftSHA=juce::SHA256(leftFile).toHexString(),rightSHA=juce::SHA256(rightFile).toHexString();
    ProjectData seed;TrackData track;track.id="mld5-native";track.name="MLD5 owner mix";track.trackType=TrackType::hachi;
    track.pitchAlgorithm=PitchAlgorithm::world; // existing authoring gate; routing later changes ONLY the test snapshot backend
    track.nativeNsfAudio=true;track.compose=true;track.normalizeVolume=false;track.smoothOverlaps=false;
    track.mergeContiguousSource=true;track.renderOrder=RenderOrder::processThenSplice;track.stretchAlgorithm=StretchAlgorithm::melodyneHybrid;
    for(int index=0;index<2;++index)
    {
        ClipData clip;clip.id=index==0?"left-owner":"right-owner";clip.sourceFile=index==0?leftFile:rightFile;
        clip.startSeconds=index==0?0.:.45;clip.durationSeconds=clip.sourceDurationSeconds=.65;
        clip.sourceTimeMap={{0,0},{.65,.65}};clip.gain=index==0?.75f:.85f;
        clip.fadeInSeconds=.012;clip.fadeOutSeconds=.017;
        NoteData note;note.id=index==0?"left":"right";note.label="a";note.durationSeconds=.65;
        note.midiNote=60;note.sourceMidiCenter=57;note.sourcePitchMeasured=true;note.nativeIndependentPitch=true;
        note.contour={{0,0,0,true},{.65,0,0,true}};clip.notes={note};track.clips.push_back(clip);
    }
    seed.tracks={track};ProjectModel linked;linked.resetDocument(seed);
    const auto groupId=linked.createNativeVirtualConnection({"left","right"},false,error);
    check("real_virtual_geometry_created_by_existing_Model",groupId.isNotEmpty());if(groupId.isEmpty())return finish();
    auto routed=linked.snapshot();routed.tracks[0].pitchAlgorithm=PitchAlgorithm::mld5;
    auto plain=seed;plain.tracks[0].pitchAlgorithm=PitchAlgorithm::mld5;
    NativeVirtualConnectionPlan geometry;
    check("physical_plan_stays_the_same_for_MLD5_route",resolveNativeVirtualGroup(routed.tracks[0],routed.nativeVirtualGroups[0],geometry,error));
    const auto render=[&](AudioEngine& engine,const ProjectData& project,juce::AudioBuffer<float>& pcm,
                           juce::String* backend=nullptr,juce::var* trace=nullptr,
                           std::shared_ptr<const std::vector<NativeRenderedWaveform>>* waves=nullptr)
    {
        engine.stop();engine.prepareToPlay(257,rate);engine.syncProject(project);
        const auto deadline=juce::Time::getMillisecondCounterHiRes()+30000;
        while(juce::Time::getMillisecondCounterHiRes()<deadline)
        {const auto p=engine.renderProgress();if(!p||*p>=.999999)break;juce::Thread::sleep(2);}
        if(const auto p=engine.renderProgress();p&&*p<.999999){error="Owned MLD5 render exceeded 30 seconds";return false;}
        if(engine.activeRenderWarnings().isNotEmpty()){error=engine.activeRenderWarnings();return false;}
        if(backend)*backend=engine.activeRenderBackends();if(trace)*trace=engine.diagnosticMld5SourceSessions();
        engine.refreshNativeWaveforms();if(waves)*waves=engine.nativeClipWaveforms();
        pcm.setSize(2,sampleCount);pcm.clear();engine.setPosition(0);engine.play();
        for(int i=0;i<sampleCount;i+=257)engine.getNextAudioBlock({&pcm,i,std::min(257,sampleCount-i)});
        engine.stop();return engine.activeRenderWarnings().isEmpty();
    };
    const auto energy=[](const juce::AudioBuffer<float>& pcm,double from,double to)
    {
        double sum=0;const auto first=std::max(0,int(from*rate)),last=std::min(pcm.getNumSamples(),int(to*rate));
        for(int i=first;i<last;++i){const auto x=pcm.getSample(0,i);if(!std::isfinite(x))return -1.;sum+=x*x;}
        return last>first?std::sqrt(sum/(last-first)):0.;
    };
    for(const auto mode:{PitchAlgorithm::mld5,PitchAlgorithm::mld3,PitchAlgorithm::mld3Smooth})
    {
        auto copy=routed;auto& lane=copy.tracks.front();lane.pitchAlgorithm=mode;
        lane.mld5RenderPolicyInitialized=false;initialiseMld5RenderPolicy(lane);
        AudioEngine isolated(false);juce::AudioBuffer<float> normal,edited;juce::String engineName;
        const bool base=render(isolated,copy,normal,&engineName);
        check("default_native_route_assembles_before_pitch_"+juce::String(int(mode)),base
            &&lane.renderOrder==RenderOrder::stretchSpliceThenPitch&&engineName.contains("source-assembly")
            &&engineName.contains(mode==PitchAlgorithm::mld5?"mld5":mode==PitchAlgorithm::mld3?"crisp":"smooth")
            &&energy(normal,.2,.8)>.001);
        lane.clips.front().notes.front().tension=.3f;lane.clips.front().notes.front().breath=.1f;
        const bool rerender=render(isolated,copy,edited);
        check("native_assembly_keeps_expression_"+juce::String(int(mode)),base&&rerender
            &&normal.getNumSamples()==edited.getNumSamples()&&energy(edited,.2,.8)>.001
            &&!std::equal(normal.getReadPointer(0),normal.getReadPointer(0)+normal.getNumSamples(),edited.getReadPointer(0)));
    }
    const auto frequency=[](const juce::AudioBuffer<float>& pcm,double from,double to)
    {
        // Actual waveform autocorrelation; search includes BOTH the unchanged
        // 220Hz source and requested C4 so a raw/dry fallback cannot pass.
        const int first=int(from*rate),last=std::min(pcm.getNumSamples()-300,int(to*rate));
        double best=-1;int lagBest=0;
        for(int lag=145;lag<=260;++lag)
        {
            double a=0,b=0,c=0;for(int i=first;i<last;++i)
            {const auto x=double(pcm.getSample(0,i)),y=double(pcm.getSample(0,i+lag));a+=x*y;b+=x*x;c+=y*y;}
            const auto score=b*c>1.e-20?a/std::sqrt(b*c):-1.;if(score>best){best=score;lagBest=lag;}
        }
        return lagBest?rate/lagBest:0.;
    };
    AudioEngine engine(false);juce::AudioBuffer<float> heard;juce::String backend;juce::var trace;
    std::shared_ptr<const std::vector<NativeRenderedWaveform>> waves;
    const bool voicedReady=render(engine,routed,heard,&backend,&trace,&waves);
    check("actual_MLD5_virtual_owners_finish_without_unsupported_assembly",voicedReady);
    check("backend_is_MLD5_not_an_NSF_or_WORLD_fallback",voicedReady&&backend.containsIgnoreCase("mld5")
        &&!backend.containsIgnoreCase("nsf")&&!backend.containsIgnoreCase("world"));
    bool routes=trace.isArray();int routedOwners=0;
    if(const auto* rows=trace.getArray())for(const auto& value:*rows)
        if(value.getProperty("assignment",{}).toString()=="virtual-processed-owner-mix")
        {
            ++routedOwners;routes&=value.getProperty("renderer",{}).toString()=="mld5"
                &&!static_cast<bool>(value.getProperty("singleDecoderAssembly",true));
            const auto source=value.getProperty("sourceMidi",{}),target=value.getProperty("targetMidi",{});
            routes&=source.isArray()&&target.isArray()&&source.size()==target.size()&&target.size()>20;
            if(target.isArray())for(int f=10;f<target.size()-10;++f)routes&=std::abs(float(target[f])-60.f)<.01f;
        }
    check("both_owners_take_processed_route_with_the_existing_final_F0",routes&&routedOwners==2);
    const auto hz=voicedReady?frequency(heard,.12,.32):0.;
    log+="actual_voiced_frequency="+juce::String(hz,9)+"Hz expected="+juce::String(sourceHz*std::exp2(3./12.),9)+"\n";
    check("actual_voiced_sine_is_transposed_three_semitones_not_raw_PCM",voicedReady&&energy(heard,.12,.32)>.005
        &&std::abs(hz-sourceHz*std::exp2(3./12.))<6.&&std::abs(hz-sourceHz)>20.);
    check("processed_contribution_waveforms_are_available_without_synthetic_assembly",waves&&waves->size()==2
        &&std::all_of(waves->begin(),waves->end(),[](const auto& w){return w.peaks&&w.peaks->virtualContributionsApplied&&!w.peaks->minima.empty()&&!w.peaks->maxima.empty();}));
    std::array<juce::AudioBuffer<float>,2> stems;bool solos=true;
    for(int i=0;i<2;++i){auto one=plain;one.tracks[0].clips={plain.tracks[0].clips[std::size_t(i)]};AudioEngine solo(false);solos&=render(solo,one,stems[std::size_t(i)]);}
    double mixError=0;
    if(voicedReady&&solos)for(int s=0;s<sampleCount;++s)for(int ch=0;ch<2;++ch)
    {
        double expected=0;for(int i=0;i<2;++i)expected+=nativeVirtualMemberContribution(geometry,std::size_t(i),s/rate)*stems[std::size_t(i)].getSample(ch,s);
        mixError=std::max(mixError,std::abs(double(heard.getSample(ch,s))-expected));
    }
    log+="voiced_actual_owner_partition_max_error="+juce::String(mixError,12)+"\n";
    check("normal_callback_applies_partition_author_fade_gain_exactly_once",voicedReady&&solos&&mixError<3.e-6);
    auto disabled=routed;disabled.nativeVirtualGroups[0].enabled=false;
    juce::AudioBuffer<float> off,baseline;
    AudioEngine baselineEngine(false);const bool baseReady=render(baselineEngine,plain,baseline);
    const bool offReady=render(engine,disabled,off);bool offSame=baseReady&&offReady;
    for(int ch=0;offSame&&ch<2;++ch)offSame&=std::equal(baseline.getReadPointer(ch),baseline.getReadPointer(ch)+sampleCount,off.getReadPointer(ch));
    check("disabling_group_restores_nonvirtual_processed_owner_audio",offSame);
    check("disabled_waveform_cache_identity_matches_plain_owner",AudioEngine::nativeClipWaveformHash(plain.tracks[0].clips[0],plain.tracks[0])
        ==AudioEngine::nativeClipWaveformHash(disabled.tracks[0].clips[0],disabled.tracks[0],&disabled.nativeVirtualGroups)
        &&AudioEngine::nativeClipWaveformHash(routed.tracks[0].clips[0],routed.tracks[0],&routed.nativeVirtualGroups)
            !=AudioEngine::nativeClipWaveformHash(disabled.tracks[0].clips[0],disabled.tracks[0],&disabled.nativeVirtualGroups));
    juce::AudioBuffer<float> again;const bool enabledAgain=render(engine,routed,again);bool sameAgain=enabledAgain&&voicedReady;
    for(int ch=0;sameAgain&&ch<2;++ch)sameAgain&=std::equal(again.getReadPointer(ch),again.getReadPointer(ch)+sampleCount,heard.getReadPointer(ch));
    check("same_engine_enable_disable_enable_never_reuses_empty_assembly_cache",sameAgain);
    auto shifted=routed;for(auto& c:shifted.tracks[0].clips)for(auto& n:c.notes)n.midiNote=62;
    juce::AudioBuffer<float> raised;const bool raisedReady=render(engine,shifted,raised);
    const auto raisedHz=raisedReady?frequency(raised,.12,.32):0.;
    check("same_engine_final_F0_edit_invalidates_processed_owner_cache",raisedReady&&std::abs(raisedHz-sourceHz*std::exp2(5./12.))<7.);
    // Declared UV must retain the existing original-PCM path. No forced F0/model
    // is introduced merely to make the virtual source emit sound.
    auto uv=routed;for(auto& c:uv.tracks[0].clips)for(auto& n:c.notes)
    {n.nativeUnpitched=true;for(auto& p:n.contour)p.voiced=false;}
    auto uvPlain=uv;uvPlain.nativeVirtualGroups.clear();std::array<juce::AudioBuffer<float>,2> uvStems;
    bool uvSolos=true;for(int i=0;i<2;++i){auto one=uvPlain;one.tracks[0].clips={uvPlain.tracks[0].clips[std::size_t(i)]};AudioEngine solo(false);uvSolos&=render(solo,one,uvStems[std::size_t(i)]);}
    AudioEngine uvEngine(false);juce::AudioBuffer<float> uvHeard;const bool uvReady=render(uvEngine,uv,uvHeard);double uvError=0;
    if(uvSolos&&uvReady)for(int s=0;s<sampleCount;++s)for(int ch=0;ch<2;++ch)
    {double sum=0;for(int i=0;i<2;++i)sum+=nativeVirtualMemberContribution(geometry,std::size_t(i),s/rate)*uvStems[std::size_t(i)].getSample(ch,s);uvError=std::max(uvError,std::abs(double(uvHeard.getSample(ch,s))-sum));}
    check("UV_original_PCM_route_uses_real_virtual_partition_not_silence",uvSolos&&uvReady&&energy(uvHeard,.12,.32)>.005&&uvError<3.e-6);
    // The same source owner contains untouched da and selected re. Selecting re
    // cannot silence or re-render da through an empty synthetic group output.
    auto multi=uv;auto& owner=multi.tracks[0].clips[0];owner.durationSeconds=owner.sourceDurationSeconds=.9;owner.sourceTimeMap={{0,0},{.9,.9}};
    auto da=owner.notes[0];da.id="unselected-da";da.startSeconds=0;da.durationSeconds=.4;da.contour={{0,0,0,false},{.4,0,0,false}};
    owner.notes[0].startSeconds=.4;owner.notes[0].durationSeconds=.5;owner.notes[0].contour={{0,0,0,false},{.5,0,0,false}};
    owner.notes.insert(owner.notes.begin(),da);multi.tracks[0].clips[1].startSeconds=.75;
    auto multiSeed=multi;multiSeed.nativeVirtualGroups.clear();multiSeed.tracks[0].pitchAlgorithm=PitchAlgorithm::world;
    ProjectModel multiModel;multiModel.resetDocument(multiSeed);const auto multiId=multiModel.createNativeVirtualConnection({"left","right"},false,error);
    check("partial_owner_virtual_group_does_not_split_author_notes",multiId.isNotEmpty());
    if(multiId.isNotEmpty())
    {
        multi=multiModel.snapshot();multi.tracks[0].pitchAlgorithm=PitchAlgorithm::mld5;
        auto multiPlain=multi;multiPlain.nativeVirtualGroups.clear();AudioEngine a(false),b(false);juce::AudioBuffer<float> original,mixed;
        std::shared_ptr<const std::vector<NativeRenderedWaveform>> multiWaves;
        const bool ready=render(a,multiPlain,original)&&render(b,multi,mixed,nullptr,nullptr,&multiWaves);
        bool daSame=ready;for(int ch=0;daSame&&ch<2;++ch)daSame&=std::equal(original.getReadPointer(ch),original.getReadPointer(ch)+int(.35*rate),mixed.getReadPointer(ch));
        check("unselected_da_retains_original_owner_PCM_outside_re_support",daSame&&energy(mixed,.08,.3)>.005);
        NativeVirtualConnectionPlan multiGeometry;const bool planned=resolveNativeVirtualGroup(multi.tracks[0],multi.nativeVirtualGroups[0],multiGeometry,error);
        std::array<juce::AudioBuffer<float>,2> parts;bool partsReady=true;
        for(int i=0;i<2;++i){auto one=multiPlain;one.tracks[0].clips={multiPlain.tracks[0].clips[std::size_t(i)]};AudioEngine solo(false);partsReady&=render(solo,one,parts[std::size_t(i)]);}
        double difference=0;
        if(ready&&partsReady&&planned)for(int s=0;s<sampleCount;++s)for(int ch=0;ch<2;++ch)
        {const auto t=s/rate;const auto left=t<.4?1.:nativeVirtualMemberContribution(multiGeometry,0,t);const auto right=nativeVirtualMemberContribution(multiGeometry,1,t);
         const auto expected=left*parts[0].getSample(ch,s)+right*parts[1].getSample(ch,s);difference=std::max(difference,std::abs(double(mixed.getSample(ch,s))-expected));}
        check("partial_owner_each_actual_member_weight_applied_once",ready&&partsReady&&planned&&difference<3.e-6);
        check("partial_owner_waveform_peaks_do_not_wait_for_MLD5_assembly",multiWaves&&multiWaves->size()==2);
    }
    check("original_wave_bytes_and_authoring_snapshot_never_rewritten",juce::SHA256(leftFile).toHexString()==leftSHA&&juce::SHA256(rightFile).toHexString()==rightSHA
        &&seed.tracks[0].pitchAlgorithm==PitchAlgorithm::world&&seed.nativeVirtualGroups.empty()
        &&routed.tracks[0].clips[0].notes.size()==1&&routed.nativeVirtualGroups[0].enabled);
    return finish();
}
}
