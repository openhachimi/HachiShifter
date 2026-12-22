#pragma once
#include "../AudioEngine.h"
#include "../Mld5ContinuousSource.h"
#include <iostream>
namespace hachi
{
inline bool runMld5ContinuousAudioSmoke(const juce::File& root)
{
    root.createDirectory();bool ok=true;juce::String log,error;
    const auto check=[&](const char* name,bool pass){ok&=pass;log<<name<<"="<<(pass?"PASS":"FAIL")<<" "<<error<<"\n";std::cout<<name<<"="<<pass<<std::endl;error.clear();};
    const auto file=root.getChildFile("low-level-common-source.wav");
    {juce::AudioBuffer<float> pcm(1,48000);for(int i=0;i<48000;++i){double value=0;for(int h=1;h<=5;++h)value+=.015/h*std::sin(2*juce::MathConstants<double>::pi*261.6255653*h*i/48000);pcm.setSample(0,i,float(value));}juce::WavAudioFormat wav;auto stream=file.createOutputStream();std::unique_ptr<juce::AudioFormatWriter> writer(wav.createWriterFor(stream.release(),48000,1,24,{},0));if(!writer||!writer->writeFromAudioSampleBuffer(pcm,0,48000))return false;}
    const auto clip=[&](const char* id,double from,double end)
    {
        ClipData c;c.id=id;c.sourceFile=file;c.startSeconds=from;c.sourceOffsetSeconds=from;c.durationSeconds=c.sourceDurationSeconds=end-from;c.materialSourceUsageGroupId="original-source-pass";c.sourceTimeMap={{0,0},{c.durationSeconds,c.durationSeconds}};
        NoteData n;n.id=juce::String(id)+"-note";n.label="a";n.midiNote=65;n.sourceMidiCenter=60;n.sourcePitchMeasured=true;n.durationSeconds=c.durationSeconds;n.contour={{0,0,0,true},{n.durationSeconds,0,0,true}};c.notes={n};return c;
    };
    TrackData track;track.id="MLD5";track.trackType=TrackType::hachi;track.compose=true;track.pitchAlgorithm=PitchAlgorithm::mld5;track.renderOrder=RenderOrder::processThenSplice;track.mergeContiguousSource=true;track.mld5RenderPolicyInitialized=true;track.normalizeVolume=false;track.smoothOverlaps=false;track.volume=1;
    {
        ProjectData p; p.tracks.push_back(track);
        auto& lane=p.tracks.front();
        lane.clips={clip("first",0,.5),clip("second",.5,1)};
        const auto key=[&]{return AudioEngine::diagnosticUtauRenderKey(p,"first");};
        const auto wave=[&]{return AudioEngine::nativeClipWaveformHash(lane.clips.front(),lane);};
        auto before=key(); auto beforeWave=wave();
        lane.mld5UseNativeGrid = false;
        check("rate_policy_changes_render_and_waveform_keys",key()!=before && wave()!=beforeWave);
        lane.mld5UseNativeGrid = true;
        auto& peer=lane.clips.back(); peer.notes.front().midiNote+=2;
        check("continuous_peer_changes_audio_and_waveform_keys",key()!=before && wave()!=beforeWave);
        peer.sourceOffsetSeconds=0;
        before=key(); beforeWave=wave(); peer.notes.front().midiNote+=2;
        check("repeat_from_source_start_keeps_other_copy_cached",key()==before && wave()==beforeWave);
    }
    AudioEngine engine(false);engine.prepareToPlay(257,48000);
    const auto render=[&](std::vector<ClipData> clips,juce::AudioBuffer<float>& out,int& phrases,bool merge=true,RenderOrder order=RenderOrder::processThenSplice)
    {
        auto t=track;t.clips=std::move(clips);t.mergeContiguousSource=merge;t.renderOrder=order;ProjectData p;p.tracks={t};
        engine.syncProject(p);const auto deadline=juce::Time::getMillisecondCounterHiRes()+30000.;
        while(juce::Time::getMillisecondCounterHiRes()<deadline){const auto progress=engine.renderProgress();if(!progress||*progress>=.999)break;juce::Thread::sleep(5);}
        if(const auto progress=engine.renderProgress();progress&&*progress<.999){error="MLD5 continuous render timeout";return false;}
        if(const auto warnings=engine.activeRenderWarnings();warnings.isNotEmpty()){error=warnings;return false;}
        phrases=engine.diagnosticMergedPhraseCount();out.setSize(2,48002);out.clear();engine.setPosition(0);engine.play();for(int i=0;i<out.getNumSamples();i+=257)engine.getNextAudioBlock({&out,i,std::min(257,out.getNumSamples()-i)});engine.stop();return out.getMagnitude(0,out.getNumSamples())>1.e-6f;
    };
    const auto difference=[](const juce::AudioBuffer<float>& a,const juce::AudioBuffer<float>& b,int from=480,int to=47520,float gain=1.f)
    {if(a.getNumSamples()<to||b.getNumSamples()<to)return 100.;double worst=0;for(int ch=0;ch<2;++ch)for(int i=from;i<to;++i)worst=std::max(worst,std::abs(double(a.getSample(ch,i)-b.getSample(ch,i)*gain)));return worst;};
    auto whole=clip("whole",0,1);whole.sourceTimeMap={{0,0},{.49,.49},{.51,.51},{1,1}};
    auto a=clip("a",0,.51),b=clip("b",.49,1);juce::AudioBuffer<float> reference,shared,independent,withFades,half;
    int singleCount=0,sharedCount=0,independentCount=0,otherCount=0;
    check("low_level_full_source_reference_renders",render({whole},reference,singleCount));
    check("overlap_uses_one_recovered_continuous_source_session",render({a,b},shared,sharedCount)&&sharedCount==1);
    const auto overlapError=difference(shared,reference);log+="overlap_single_pass_max_error="+juce::String(overlapError,12)+"\n";
    check("overlap_reassembly_matches_one_pass_without_plus6dB_or_phase_reset",overlapError<2.e-6);
    check("legacy_per_note_order_remains_explicitly_selectable",render({a,b},independent,independentCount,false)&&independentCount==0);
    const auto legacyError=difference(independent,reference,22560,25440);log+="per_note_seam_error="+juce::String(legacyError,12)+"\n";
    check("default_continuous_session_removes_old_seam_residual",legacyError>overlapError+1.e-5);
    {
        auto left=a,right=b;
        left.notes.front().gain=.25f;
        right.notes.front().amplitudeEnvelopeBasePercent=50;
        juce::AudioBuffer<float> edited;int sessions=0;
        const bool done=render({left,right},edited,sessions);
        check("independent_note_gain_and_envelope_keep_shared_pitch_session",done&&sessions==1
            &&difference(edited,reference,480,20000,.25f)<2.e-6&&difference(edited,reference,26000,47000,.5f)<2.e-6);
        right.notes.front().tension=.6f; right.notes.front().breath=.8f;
        juce::AudioBuffer<float> timbre;
        check("member_tension_and_breath_change_only_that_member",render({left,right},timbre,sessions)&&sessions==1
            &&difference(timbre,edited,480,20000)<2.e-6&&difference(timbre,edited,26000,47000)>1.e-5);
    }
    {
        track.normalizeVolume=true;
        auto edit=whole;
        juce::AudioBuffer<float> normal,soft,envelope,newPitch;
        const bool baseline=render({edit},normal,otherCount);
        edit.notes.front().gain=.25f;
        check("normalized_MLD5_obeys_quarter_note_gain",baseline&&render({edit},soft,otherCount)
            &&difference(soft,normal,480,47520,.25f)<2.e-6);
        edit.notes.front().gain=1;
        edit.notes.front().amplitudeEnvelope={{0,0},{.35,0},{.55,-12},{1,-12}};
        edit.notes.front().nativeEnvelope.mode=1;
        edit.notes.front().nativeEnvelope.shape.startFraction=.7;
        edit.notes.front().nativeEnvelope.shape.endFraction=1;
        edit.notes.front().nativeEnvelope.shape.startGain=1;
        edit.notes.front().nativeEnvelope.shape.endGain=0;
        const bool hasEnvelope=render({edit},envelope,otherCount);
        check("manual_and_advanced_envelopes_multiply_on_note_clock",hasEnvelope&&difference(envelope,normal,480,12000)<2.e-6
            &&difference(envelope,normal,28000,31000,float(std::pow(10.,-12./20)))<2.e-6
            &&envelope.getRMSLevel(0,46500,700)<.1f*normal.getRMSLevel(0,46500,700));
        engine.refreshNativeWaveforms();
        const auto before=engine.nativeClipWaveforms();
        edit.notes.front().contour.back().hasManualTarget=true;
        edit.notes.front().contour.back().manualTargetCents=250.f;
        const bool changed=render({edit},newPitch,otherCount);
        engine.refreshNativeWaveforms();
        const auto after=engine.nativeClipWaveforms();
        check("edited_pitch_replaces_sound_and_waveform",changed&&difference(newPitch,envelope,12000,43000)>1.e-5
            &&before&&after&&!before->empty()&&!after->empty()&&before->front().peaks&&after->front().peaks
            &&before->front().peaks->maxima!=after->front().peaks->maxima);
        WavExportOptions options;options.sampleRate=48000;options.channels=2;options.bitDepth=32;
        const auto exported=root.getChildFile("edited-pitch-envelope.wav");
        const bool wrote=engine.exportWav(exported,error,track.id,0,1,options);
        juce::AudioFormatManager fm;fm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader(fm.createReaderFor(exported));
        juce::AudioBuffer<float> bounced(2,48000);
        check("edited_pitch_envelope_playback_matches_export",wrote&&reader&&reader->read(&bounced,0,48000,0,true,true)
            &&difference(bounced,newPitch,0,48000)<2.e-6);
        track.normalizeVolume=false;
    }
    a.crossfadeOutSeconds=.02;b.crossfadeInSeconds=.02;
    check("authored_complementary_fades_survive_group_slicing",render({a,b},withFades,otherCount)&&difference(withFades,reference)<2.e-6);
    {
        auto left=clip("touch-left",0,.5),right=clip("touch-right",.5,1),full=whole;full.sourceTimeMap={{0,0},{.5,.5},{1,1}};
        left.crossfadeOutSeconds=right.crossfadeInSeconds=.005;left.glideConnectedToNext=right.glideConnectedFromPrevious=true;
        juce::AudioBuffer<float> expected,actual,authorFades;int sessions=0;const bool complete=render({full},expected,sessions)&&render({left,right},actual,sessions);
        const auto errorAtJoin=difference(actual,expected,23520,24480);log+="touching_join_PCM_error="+juce::String(errorAtJoin,12)+"\n";
        check("same_stream_touching_successive_join_does_not_fade_to_silence",complete&&sessions==1&&errorAtJoin<2.e-6);
        left.fadeOutSeconds=right.fadeInSeconds=.005;
        check("explicit_author_fades_remain_separate_from_redundant_join_weights",render({left,right},authorFades,sessions)&&difference(authorFades,expected,23520,24480)>1.e-5);
    }
    a.crossfadeOutSeconds=0;b.crossfadeInSeconds=0;a.gain=.5;b.gain=.5;
    check("author_clip_gain_is_applied_once_not_cancelled_or_squared",render({a,b},half,otherCount)&&difference(half,reference,480,47520,.5f)<2.e-6);
    a.gain=1;b.gain=1;b.materialSourceUsageGroupId="separate-source-pass";
    juce::AudioBuffer<float> separate;check("independent_same_WAV_instances_are_not_silently_merged",render({a,b},separate,otherCount)&&otherCount==0);
    b.materialSourceUsageGroupId=a.materialSourceUsageGroupId;
    for(double fraction:{.25,.5,.75})
    {
        auto x=a,y=b,z=whole;const auto shift=fraction/48000.;x.startSeconds+=shift;y.startSeconds+=shift;z.startSeconds+=shift;
        juce::AudioBuffer<float> expected,actual;int n=0;const bool rendered=render({z},expected,n)&&render({x,y},actual,n);const auto delta=difference(actual,expected);
        log+="fraction_"+juce::String(fraction)+"_max_error="+juce::String(delta,12)+"\n";
        check("fractional_clip_boundaries_keep_common_phase_and_single_coverage",rendered&&n==1&&delta<2.e-6);
    }
    // One compatible source component uses the same native S/dS/R core in both
    // layouts. There must be no extra Signalsmith/RMS/window cascade in order2.
    auto nonlinear=whole;nonlinear.sourceTimeMap={{0,0},{.3,.2},{.7,.8},{1,1}};
    juce::AudioBuffer<float> sourceFirst,spliceFirst;int count=0;const bool sourceOk=render({nonlinear},sourceFirst,count,true);
    const bool spliceOk=render({nonlinear},spliceFirst,count,false,RenderOrder::stretchSpliceThenPitch);
    const auto orderDelta=difference(sourceFirst,spliceFirst);log+="nonlinear_order_PCM_delta="+juce::String(orderDelta,12)+"\n";
    check("single_component_native_layouts_do_not_add_a_second_spectral_stage",sourceOk&&spliceOk&&orderDelta<2.e-6);
    // Check that the common source planner retains the requested PSOLA
    // carrier, including its pulse phase and single gain application.
    track.pitchAlgorithm=PitchAlgorithm::psola;
    track.normalizeVolume=false;
    auto left=clip("pulse-a",0,.51),right=clip("pulse-b",.49,1);
    juce::AudioBuffer<float> unsplit,pair;
    const bool psolaOk=render({whole},unsplit,count)
        && engine.activeRenderBackends().contains("psola")
        && render({left,right},pair,count)
        && engine.activeRenderBackends().contains("psola");
    check("psola_continuous_source_keeps_backend_and_phase",
          psolaOk && count==1 && difference(unsplit,pair)<2.e-6);
    const bool ordered=render({left,right},pair,count,false,RenderOrder::stretchSpliceThenPitch);
    check("psola_splice_first_single_coverage",ordered && count==1 && difference(unsplit,pair)<2.e-6);
    right.materialSourceUsageGroupId="another-psola-take";
    check("psola_different_takes_keep_separate_pulses",render({left,right},pair,count)&&count==0);
    root.getChildFile("verification.txt").replaceWithText(log);return ok;
}
}
