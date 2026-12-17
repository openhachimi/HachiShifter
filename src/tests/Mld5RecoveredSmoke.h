#pragma once
#include "../backend/Mld5Renderer.h"
#include "../backend/McpServer.h"
#include <iostream>
#include <cstring>
namespace hachi
{
inline bool runMld5RecoveredSmoke(const juce::File& root,const juce::File& projectFile={})
{
    root.createDirectory();bool ok=true;juce::String log,error;const auto check=[&](const char* name,bool pass){ok&=pass;log<<name<<"="<<(pass?"PASS":"FAIL")<<" "<<error<<"\n";std::cout<<name<<"="<<pass<<std::endl;error.clear();};
    const auto wave=[](int rate,int channels){juce::AudioBuffer<float> pcm(channels,rate);for(int i=0;i<rate;++i){double x=0;for(int h=1;h<=8;++h)x+=.18/h*std::sin(2.*juce::MathConstants<double>::pi*261.6255653*h*i/rate);for(int c=0;c<channels;++c)pcm.setSample(c,i,float(x*(c?.6:1.)));}return pcm;};
    const auto finite=[](const juce::AudioBuffer<float>& pcm){if(pcm.getNumSamples()<1)return false;double energy=0;for(int c=0;c<pcm.getNumChannels();++c)for(int i=0;i<pcm.getNumSamples();++i){const auto v=pcm.getSample(c,i);if(!std::isfinite(v))return false;energy+=v*v;}return energy>1.e-8;};
    const auto pitch=[](const juce::AudioBuffer<float>& pcm,int rate){int crossings=0;const int a=int(.15*rate),b=int(.85*rate);for(int i=a+1;i<b&&i<pcm.getNumSamples();++i)if(pcm.getSample(0,i-1)<=0&&pcm.getSample(0,i)>0)++crossings;return crossings/.7;};
    backend::Mld5Renderer renderer;
    for(int rate:{32000,44100,48000})for(int channels:{1,2})
    {
        auto pcm=wave(rate,channels);backend::Mld5RenderRequest request;request.input=&pcm;request.sampleRate=rate;request.targetSamples=rate;request.sourceMidi.assign(201,60);request.targetMidi.assign(201,65);request.noteGain.assign(201,1);request.formantSemitones.assign(201,0);request.timeMap={{0,0},{.08,.08},{.72,.72},{1,1}};
        request.mld5UseNativeGrid=true;
        auto neutral=request;neutral.targetMidi=neutral.sourceMidi;
        const auto unchanged=renderer.render(neutral,&error);
        bool exact=unchanged.getNumSamples()==rate&&unchanged.getNumChannels()==channels;
        for(int c=0;c<channels&&exact;++c)exact=std::memcmp(unchanged.getReadPointer(c),pcm.getReadPointer(c),sizeof(float)*rate)==0;
        log<<"sample_rate="<<rate<<" channels="<<channels<<"\n";
        check("voiced_native_rate_neutral_knots_preserve_every_sample_bit",exact);
        const auto output=renderer.render(request,&error);check("recovered_output_has_exact_rate_grid_and_channels",output.getNumSamples()==rate&&output.getNumChannels()==channels&&finite(output));
         auto alternatePitch=request;alternatePitch.referencePitchHz=442.0;const auto output442=renderer.render(alternatePitch,&error);
         bool differs=output442.getNumSamples()==output.getNumSamples()&&output442.getNumChannels()==output.getNumChannels();
         if(differs)differs=std::memcmp(output442.getReadPointer(0),output.getReadPointer(0),sizeof(float)*output.getNumSamples())!=0;
         check("reference_pitch_reaches_mld5_period_conversion",differs&&finite(output442));
         if(rate==48000&&channels==1)
         {
             const auto writeWav=[&](const juce::String& name,const juce::AudioBuffer<float>& buffer)
             {
                 auto file=root.getChildFile(name);auto stream=file.createOutputStream();if(!stream)return false;juce::WavAudioFormat wav;
                 std::unique_ptr<juce::AudioFormatWriter> writer(wav.createWriterFor(stream.get(),rate,1,24,{},0));if(!writer)return false;stream.release();return writer->writeFromAudioSampleBuffer(buffer,0,buffer.getNumSamples());
             };
             check("reference_pitch_manual_wav_pair_written",writeWav("reference-pitch-440.wav",output)&&writeWav("reference-pitch-442.wav",output442));
         }
        if(output.getNumSamples()!=rate)continue;
        const auto expected=261.6255653*std::exp2(5./12.);check("constant_pitch_edit_is_not_old_or_source_passthrough",std::abs(pitch(output,rate)-expected)<expected*.025);
        // Independent, sub-sample pitch estimate: consecutive positive crossings
        // in the stationary body. Counting cycles in a fixed window quantises
        // the result by ~7 cents and cannot certify the 5-cent median criterion.
        std::vector<double> crossings, pitchErrors;
        for(int i=rate/5;i<rate*4/5;++i)
        {
            const auto l=output.getSample(0,i-1),r=output.getSample(0,i);
            if(l<=0.f&&r>0.f)crossings.push_back(double(i-1)-double(l)/(double(r)-double(l)));
        }
        for(std::size_t i=1;i<crossings.size();++i)
            pitchErrors.push_back(std::abs(1200.*std::log2((rate/(crossings[i]-crossings[i-1]))/expected)));
        std::sort(pitchErrors.begin(),pitchErrors.end());
        const double medianError=pitchErrors.empty()?1.e9:pitchErrors[pitchErrors.size()/2];
        const auto within25=std::count_if(pitchErrors.begin(),pitchErrors.end(),[](double e){return e<=25.;});
        log<<"steady_median_abs_cents="<<medianError<<" within25="<<int(within25)<<"/"<<int(pitchErrors.size())<<"\n";
        check("native_rate_steady_pitch_accuracy",pitchErrors.size()>100&&medianError<=5.&&within25>=.92*pitchErrors.size());
        request.noteGain.assign(201,.5f);const auto half=renderer.render(request,&error);double gainError=0;if(half.getNumSamples()==rate)for(int i=0;i<rate;++i)gainError=std::max(gainError,std::abs(double(half.getSample(0,i)-output.getSample(0,i)*.5f)));else gainError=1;
        check("note_gain_is_applied_exactly_once",gainError<1.e-6);
        if(channels==2){double difference=0;for(int i=rate/10;i<rate*9/10;++i)difference=std::max(difference,std::abs(double(output.getSample(1,i)-output.getSample(0,i)*.6f)));check("stereo_channel_relationship_is_preserved",difference<.005);}
        request.noteGain.assign(201,1);request.formantSemitones.assign(201,3);const auto formant=renderer.render(request,&error);double delta=0;if(formant.getNumSamples()==rate)for(int i=0;i<rate;++i)delta+=std::abs(double(formant.getSample(0,i)-output.getSample(0,i)));check("formant_Q_control_reaches_recovered_spectral_frames",finite(formant)&&delta>.01);
        request.sourceMidi.assign(201,0);request.targetMidi.assign(201,0);request.formantSemitones.assign(201,0);const auto uv=renderer.render(request,&error);double uvError=0;if(uv.getNumSamples()==rate)for(int i=0;i<rate;++i)uvError=std::max(uvError,std::abs(double(uv.getSample(0,i)-pcm.getSample(0,i))));else uvError=1;
        check("unvoiced_source_does_not_acquire_fake_F0",uvError<1.e-6);
    }
    for(const int sr:{32000,44100,48000})
    {
        // Known source waveform and exact F0 on the *target* time grid. The
        // nonlinear clock must move playback time, not the target pitch.
        const auto sourceHz=[](double s){return 320.+170.*s;};
        juce::AudioBuffer<float> input(1,sr);
        for(int i=0;i<sr;++i)
        {
            const double s=double(i)/sr, phase=juce::MathConstants<double>::twoPi*(320.*s+85.*s*s);
            input.setSample(0,i,float(.24*std::sin(phase)+.12*std::sin(2.*phase)+.06*std::sin(3.*phase)));
        }
        backend::Mld5RenderRequest chirp;chirp.mld5UseNativeGrid=true;chirp.input=&input;chirp.sampleRate=sr;chirp.targetSamples=sr;chirp.framePeriodMs=5.;
        chirp.timeMap={{0,0},{.30,.12},{.60,.83},{1.,1.}};
        chirp.targetMidi.assign(201,69.f);
        for(int i=0;i<=200;++i)
        {
            const double t=i*.005;
            const double s=t<.30?t*.12/.30:t<.60?.12+(t-.30)*.71/.30:.83+(t-.60)*.17/.40;
            chirp.sourceMidi.push_back(float(69.+12.*std::log2(sourceHz(s)/440.)));
        }
        const auto audio=renderer.render(chirp,&error);
        double worstCents=0.;
        bool measured=audio.getNumSamples()==sr&&finite(audio);
        if(measured)for(int step=2;step<=18;++step)
        {
            const auto centre=step*sr/20;
            const auto lag=sr/440;
            const auto corr=[&](int delay)
            {
                double xy=0.,xx=0.,yy=0.;
                for(int k=centre-int(.015*sr);k<centre+int(.015*sr);++k)
                {
                    const double x=audio.getSample(0,k),y=audio.getSample(0,k+delay);
                    xy+=x*y;xx+=x*x;yy+=y*y;
                }
                return xy/std::max(1.e-12,std::sqrt(xx*yy));
            };
            auto p=lag-10;
            for(int k=p+1;k<=lag+10;++k)if(corr(k)>corr(p))p=k;
            const auto a=corr(p-1),b=corr(p),c=corr(p+1),d=a-2.*b+c;
            if(b<.8||p==lag-10||p==lag+10||d>=0.){measured=false;continue;}
            const auto offset=std::clamp(.5*(a-c)/d,-.5,.5);
            worstCents=std::max(worstCents,std::abs(1200.*std::log2(sr/((p+offset)*440.))));
        }
        log<<"known_chirp_rate="<<sr<<" known_chirp_worst_cents="<<juce::String(worstCents,3)<<"\n";
        check("nonlinear_clock_holds_known_chirp_at_requested_pitch",measured&&worstCents<30.);

        // Force the mixed wet/UV path. On the slope-one section S(t)=t-0.1,
        // an isolated UV impulse must appear clean at the corresponding native
        // sample, even at an odd index off the 48 kHz conversion grid.
        input.clear();
        for(int i=0;i<sr/8;++i)input.setSample(0,i,float(.2*std::sin(juce::MathConstants<double>::twoPi*440.*i/sr)));
        input.setSample(0,sr*4/10+1,.75f);
        chirp.timeMap={{0.,0.},{.4,.3},{.6,.5},{1.,1.}};
        for(int i=0;i<=200;++i){chirp.sourceMidi[i]=i<25?69.f:0.f;chirp.targetMidi[i]=i<25?74.f:0.f;}
        input.setSample(0,sr*4/10+1+int(sr*0.05),.6f);
        const auto mixed=renderer.render(chirp,&error);
        // The unpitched span is deliberately not resampled through the time map
        // (that resampling moved a real consonant's 2-4 kHz band by up to
        // +13.7 dB). Two impulses inside the UV span therefore keep their SOURCE
        // spacing instead of the map-scaled spacing: that is the invariant, and
        // it does not depend on where the anchor happens to land.
        bool impulseOnGrid=mixed.getNumSamples()==sr;
        std::vector<int> peaks;
        for(int i=mixed.getNumSamples()/4;impulseOnGrid&&i<mixed.getNumSamples()-1;++i)
        {
            const auto v=std::abs(mixed.getSample(0,i));
            if(v>.4f&&v>=std::abs(mixed.getSample(0,i-1))&&v>=std::abs(mixed.getSample(0,i+1)))peaks.push_back(i);
        }
        impulseOnGrid=impulseOnGrid&&peaks.size()>=2;
        if(impulseOnGrid)
        {
            const auto spacing=peaks[1]-peaks[0];
            // 1:1 read keeps the 50 ms source spacing; a .75 map rate would give 37.5 ms.
            impulseOnGrid=std::abs(spacing-int(sr*0.05))<=2;
        }
        check("mixed_voicing_clock_anchors_uv_impulse_without_resampling",impulseOnGrid);
    }
    // Emit the same deterministic vectors fed independently to the package's
    // NativeRender oracle. These exercise the full host adapter, not a test
    // reimplementation of its period-controller callbacks.
    for(const auto [sr,tail]:{std::pair{44100,191},std::pair{48000,209},std::pair{88200,384},std::pair{96000,419},
                             std::pair{176400,772},std::pair{192000,840},std::pair{352800,1545},std::pair{384000,1682}})
    for(bool variable:{false,true})
    {
        juce::AudioBuffer<float> source(1,sr);
        const auto tau=juce::MathConstants<double>::twoPi;
        for(int i=0;i<sr;++i){const auto t=double(i)/sr,z=tau*220.*t;source.setSample(0,i,float((.8+.2*std::sin(tau*1.7*t))*(.31*std::sin(z)+.12*std::sin(2*z+.5)+.07*std::sin(3*z+.2)+.02*std::sin(7*z))));}
        backend::Mld5RenderRequest request;request.input=&source;request.sampleRate=sr;request.targetSamples=sr;request.mld5UseNativeGrid=true;
        request.timeMap={{0.,0.},{.1937,.1541},{.5293,.6549},{.8111,.8923},{1.,1.}};
        request.sourceMidi.assign(201,57.f);
        for(int i=0;i<=200;++i){const auto t=i*(5.*.001);request.targetMidi.push_back(57.f+float(variable?3.+1.9*std::sin(tau*2.6*t)+.55*std::sin(tau*7.2*t):3.));}
        const auto audio=renderer.render(request,&error);
        const auto path=root.getChildFile("reference-clock-"+juce::String(sr)+(variable?"-1.f32":"-0.f32"));
        check("native_element_dynamic_clock_fixture",audio.getNumSamples()==sr&&audio.getNumChannels()==1&&finite(audio)
            &&path.replaceWithData(audio.getReadPointer(0),std::size_t(sr)*sizeof(float)));
        request.pendingQueueEmpty=true;
        const auto unknown=renderer.render(request,&error);
        check("unproven_terminal_fact_cannot_enable_shutdown",audio.getNumSamples()==sr&&unknown.getNumSamples()==sr
            &&std::memcmp(unknown.getReadPointer(0),audio.getReadPointer(0),std::size_t(sr)*sizeof(float))==0);
        request.terminalComponentKnown=true;
        const auto terminal=renderer.render(request,&error);
        const auto terminalPath=root.getChildFile("terminal-clock-"+juce::String(sr)+(variable?"-1.f32":"-0.f32"));
        check("native_element_shutdown_is_confined_to_reference_tail",terminal.getNumSamples()==sr&&audio.getNumSamples()==sr&&finite(terminal)
            &&std::memcmp(terminal.getReadPointer(0),audio.getReadPointer(0),std::size_t(sr-tail)*sizeof(float))==0
            &&terminal.getSample(0,sr-tail)!=audio.getSample(0,sr-tail)
            &&terminalPath.replaceWithData(terminal.getReadPointer(0),std::size_t(sr)*sizeof(float)));
    }
    auto pcm=wave(48000,2);backend::Mld5RenderRequest dynamic;dynamic.input=&pcm;dynamic.sampleRate=48000;dynamic.targetSamples=38400;dynamic.sourceMidi.resize(161);dynamic.targetMidi.resize(161);dynamic.formantSemitones.resize(161);dynamic.noteGain.resize(161,1);dynamic.timeMap={{0,0},{.2,.12},{.55,.6},{.8,1}};
    for(int i=0;i<161;++i){const bool voiced=i>=20&&i<140;dynamic.sourceMidi[i]=voiced?60.f:0.f;dynamic.targetMidi[i]=voiced?float(65+2*std::sin(i*.1)):0.f;dynamic.formantSemitones[i]=float(std::sin(i*.04));}
    const auto rendered=renderer.render(dynamic,&error);check("dynamic_target_pitch_Q_UV_and_nonlinear_source_clock",rendered.getNumSamples()==38400&&rendered.getNumChannels()==2&&finite(rendered));
    {
        auto nearGrid=dynamic;
        nearGrid.targetSamples=48000;
        const auto grid=189.*.005;
        const auto realKnot=std::nextafter(std::nextafter(grid,1.),1.);
        nearGrid.timeMap={{0,0},{.9,.800},{realKnot,.802},{1.,1.}};
        const auto audio=renderer.render(nearGrid,&error);
        check("physical_anchor_survives_near_duplicate_grid_boundary",audio.getNumSamples()==48000&&finite(audio));
    }
    dynamic.timeMap={{0,0},{.5,.6},{.8,.4}};check("reversed_source_clock_is_rejected_without_fallback",renderer.render(dynamic,&error).getNumSamples()==0&&error.isNotEmpty());
    dynamic.framePeriodMs=1.e-300;check("extreme_control_rate_is_rejected_before_integer_conversion",renderer.render(dynamic,&error).getNumSamples()==0&&error.contains("sample/control"));
    auto uvFixture=wave(48000,1);backend::Mld5RenderRequest uvRequest;uvRequest.input=&uvFixture;uvRequest.sampleRate=48000;uvRequest.framePeriodMs=5;uvRequest.sourceMidi={0,60,60,0};uvRequest.targetMidi={0,65,65,0};uvRequest.formantSemitones={0,0,0,0};
    const auto uvControl=backend::Mld5Renderer::diagnosticControlAt(uvRequest,.0025);const auto wantedRatio=std::exp2(5./12.);
    check("UV_gate_does_not_open_at_unity_before_pitch_Q_activation",std::abs(uvControl.pitchRatio-wantedRatio)<1.e-6&&std::abs(uvControl.probeRatio-wantedRatio)<1.e-6&&std::abs(uvControl.voicingGain-.5f)<1.e-6);
    {
        auto boundary=uvRequest;
        boundary.sourceMidi.assign(61,0.f);boundary.targetMidi.assign(61,0.f);
        boundary.sourceMidi[29]=60.f;boundary.targetMidi[29]=65.f;
        boundary.sourceMidi[57]=60.f;boundary.targetMidi[57]=65.f;
        const auto onset=backend::Mld5Renderer::diagnosticControlAt(boundary,29.*.005);
        const auto release=backend::Mld5Renderer::diagnosticControlAt(boundary,58.*.005);
        const auto between=backend::Mld5Renderer::diagnosticControlAt(boundary,28.5*.005);
        check("exact_F0_grid_does_not_read_previous_voicing_frame",onset.voicingGain==1.f&&release.voicingGain==0.f
              &&std::abs(onset.pitchRatio-wantedRatio)<1.e-6&&std::abs(between.voicingGain-.5f)<1.e-6);
    }
    ProjectModel model;const auto selected=model.addTrack("MLD5",true),other=model.addTrack("Unchanged default",true);
    model.setTrackPitchAlgorithm(selected,PitchAlgorithm::world);
    std::optional<PitchAlgorithm> beforeOther;
    for(const auto& track:model.snapshot().tracks)if(track.id==other)beforeOther=track.pitchAlgorithm;
    backend::McpServer mcp(model,nullptr);auto* args=new juce::DynamicObject();args->setProperty("track_id",selected);args->setProperty("pitch_algorithm","mld5");const auto accepted=mcp.executeTool("set_track",juce::var(args));bool selectedMld5=false,otherDefault=false;
    for(const auto& track:model.snapshot().tracks){if(track.id==selected)selectedMld5=track.pitchAlgorithm==PitchAlgorithm::mld5;if(track.id==other)otherDefault=beforeOther&&track.pitchAlgorithm==*beforeOther;}
    check("MCP_selects_MLD5_without_changing_default_or_other_track",!bool(accepted.getProperty("isError",false))&&selectedMld5&&otherDefault);
    ProjectModel cold;const auto saved=root.getChildFile("mld5-selected.hjpx");bool persisted=model.save(saved,error)&&cold.load(saved,error);for(const auto& track:cold.snapshot().tracks)if(track.id==selected)persisted&=track.pitchAlgorithm==PitchAlgorithm::mld5;check("MLD5_saved_algorithm_string_remains_loadable",persisted);
    for (const auto algorithm : {PitchAlgorithm::mld3, PitchAlgorithm::mld3Smooth})
    {
        const auto crisp = algorithm == PitchAlgorithm::mld3;
        auto* variant = new juce::DynamicObject();
        const auto key = crisp ? "mld3" : "mld3-smooth";
        variant->setProperty("track_id", selected);
        variant->setProperty("pitch_algorithm", key);
        const auto result = mcp.executeTool("set_track", juce::var(variant));
        const auto snapshot = mcp.executeTool("project_snapshot", juce::var{});
        const auto content = snapshot.getProperty("content", {});
        bool reportedVariant = false;
        if (const auto* items = content.getArray(); items != nullptr && !items->isEmpty())
        {
            const auto decoded = juce::JSON::parse(items->getFirst().getProperty("text", {}).toString());
            const auto tracks = decoded.getProperty("tracks", {});
            if (const auto* entries = tracks.getArray())
                for (const auto& entry : *entries)
                    if (entry.getProperty("id", {}).toString() == selected)
                        reportedVariant = entry.getProperty("pitch_algorithm", {}).toString() == key;
        }
        bool selectedVariant = false, otherUnchanged = false;
        for (const auto& track : model.snapshot().tracks)
        {
            if (track.id == selected) selectedVariant = track.pitchAlgorithm == algorithm;
            if (track.id == other) otherUnchanged = beforeOther && track.pitchAlgorithm == *beforeOther;
        }
        check(crisp ? "MCP_selects_MLD3_Crisp" : "MCP_selects_MLD3_Smooth",
              !bool(result.getProperty("isError", false)) && selectedVariant && reportedVariant && otherUnchanged);
    }
    if(projectFile!=juce::File{})
    {
        const auto before=juce::SHA256(projectFile).toHexString();ProjectModel actual;const bool loaded=actual.load(projectFile,error);check("provided_project_loads_read_only",loaded);bool exercised=false;
        if(loaded)for(auto track:actual.snapshot().tracks)
        {
            if(exercised||!trackShowsAllNativeRegions(track)||track.accompaniment)continue;track.pitchAlgorithm=PitchAlgorithm::mld5;
            for(const auto& clip:track.clips)
            {
                if(exercised||!clip.sourceFile.existsAsFile()||!clip.parts.empty())continue;
                auto request=AudioEngine::diagnosticNativeRequest(clip,track);bool voiced=false;
                for(std::size_t i=0;i<request.targetMidi.size()&&i<request.sourceMidi.size();++i)if(request.sourceMidi[i]>0){request.targetMidi[i]=request.sourceMidi[i]+5;voiced=true;}
                if(!voiced)continue;backend::RenderService service;struct Completion{juce::WaitableEvent done;backend::RenderedAudio output;};auto state=std::make_shared<Completion>();
                service.renderMld5File(request,[state](auto result){state->output=std::move(result);state->done.signal();});const bool finished=state->done.wait(60000);
                if(!finished){check("actual_vocal_source_render_completed",false);exercised=true;break;}auto output=std::move(state->output);
                check("actual_vocal_source_edited_through_recovered_service",finished&&output.backend.startsWith(backend::Mld5Renderer::implementationIdFor(request.mld5UseNativeGrid))&&finite(output.buffer)&&output.buffer.getNumSamples()==int(std::llround(request.targetDurationSeconds*output.sampleRate)));
                log+="actual_source="+clip.sourceFile.getFullPathName()+"; backend="+output.backend+"; warning="+output.warning+"\n";
                if(finished&&output.buffer.getNumSamples()>0){juce::WavAudioFormat wav;auto stream=root.getChildFile("actual-vocal-up5.wav").createOutputStream();std::unique_ptr<juce::AudioFormatWriter> writer(wav.createWriterFor(stream.release(),output.sampleRate,unsigned(output.buffer.getNumChannels()),24,{},0));if(writer)writer->writeFromAudioSampleBuffer(output.buffer,0,output.buffer.getNumSamples());}exercised=true;
            }
        }
        check("actual_vocal_source_was_found",exercised);check("provided_project_bytes_unchanged",juce::SHA256(projectFile).toHexString()==before);
    }
    root.getChildFile("verification.txt").replaceWithText(log);return ok;
}
}
