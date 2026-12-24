#pragma once
#include "../backend/Mld5Renderer.h"
#include <cstdint>
#include <cstring>
#include <iostream>
namespace hachi
{
inline bool runMld5FalseUvAudioSmoke(const juce::File& out)
{
    out.createDirectory();bool ok=true;juce::String log,error;const auto check=[&](const char* name,bool pass){ok&=pass;log<<name<<"="<<(pass?"PASS":"FAIL")<<" "<<error<<"\n";std::cout<<name<<"="<<pass<<std::endl;error.clear();};
    constexpr double fs=48000,sourceHz=420;const float sourceMidi=float(69+12*std::log2(sourceHz/440.));const double targetHz=440*std::exp2((79.-69)/12.);
    juce::AudioBuffer<float> source(1,48000);for(int i=0;i<48000;++i)source.setSample(0,i,float(.04*std::sin(2*juce::MathConstants<double>::pi*sourceHz*i/fs)));
    backend::Mld5RenderRequest request;request.input=&source;request.sampleRate=fs;request.framePeriodMs=5;request.sourceMidi.assign(201,sourceMidi);request.targetMidi.assign(201,79);request.timeMap={{0,0},{1,1}};
    for(int frame=90;frame<=110;++frame)request.sourceMidi[std::size_t(frame)]=request.targetMidi[std::size_t(frame)]=0;
    backend::Mld5Renderer renderer;const auto legacy=renderer.render(request,&error);check("legacy_false_UV_control_renders_negative_reference",legacy.getNumSamples()==48000);
    if(juce::SystemStats::getEnvironmentVariable("HACHI_MLD5_TEST_STRICT_UV",{})=="1")
    {
        bool exact=legacy.getNumSamples()==48000;
        // 550–555 ms is the last UV frame. The old gate admits the
        // transposed carrier here, before measured voicing at 555 ms.
        if(exact)for(int i=26401;i<26639;++i)exact&=std::abs(legacy.getSample(0,i)-source.getSample(0,i))<1.e-6f;
        check("strict_uv_pre_onset_preserves_raw_samples",exact);
    }
    request.sourceMidiHint.assign(201,sourceMidi);request.targetMidiIntent.assign(201,79);int recovered=0;request.sourceRecoveryObserver=[&](int count){recovered=count;};
    const auto corrected=renderer.render(request,&error);check("known_target_intent_recovers_missing_vowel_from_actual_PCM",corrected.getNumSamples()==48000&&recovered>=20);
    std::vector<unsigned char> periodic;
    const auto observe=[&](std::span<const unsigned char> frames){periodic.assign(frames.begin(),frames.end());};
    auto inspected=request;inspected.periodicFrameObserver=observe;
    const auto inspectedPcm=renderer.render(inspected,&error);
    check("periodic_observer_reports_pcm_recovered_frame_without_changing_audio",periodic.size()>111&&periodic[100]==1
        &&inspectedPcm.getNumSamples()==48000&&corrected.getNumSamples()==48000
        &&std::memcmp(inspectedPcm.getReadPointer(0),corrected.getReadPointer(0),48000*sizeof(float))==0);
    inspected.sourceMidiHint.clear();inspected.targetMidiIntent.clear();
    (void)renderer.render(inspected,&error);
    check("periodic_observer_excludes_uv_and_keeps_synthesised_flanks",periodic.size()>111&&periodic[89]==1&&periodic[100]==0&&periodic[111]==1);
    auto identity=inspected;identity.sourceMidi.assign(201,sourceMidi);identity.targetMidi=identity.sourceMidi;identity.mld5UseNativeGrid=true;
    (void)renderer.render(identity,&error);
    check("periodic_observer_does_not_admit_voiced_identity_passthrough",!periodic.empty()&&std::none_of(periodic.begin(),periodic.end(),[](auto x){return x!=0;}));
    const auto frequency=[](const juce::AudioBuffer<float>& pcm,int first,int last){if(pcm.getNumSamples()<last)return 0.;std::vector<double> positions;for(int i=first+1;i<last;++i){const auto a=pcm.getSample(0,i-1),b=pcm.getSample(0,i);if(a<=0&&b>0)positions.push_back(i-1+double(-a)/(b-a));}return positions.size()>5?48000.*double(positions.size()-1)/(positions.back()-positions.front()):0.;};
    const auto beforeHz=frequency(legacy,23040,24960),afterHz=frequency(corrected,23040,24960);
    log+="before_gap_hz="+juce::String(beforeHz,9)+"; after_gap_hz="+juce::String(afterHz,9)+"; intended_hz="+juce::String(targetHz,9)+"; recovered_frames="+juce::String(recovered)+"\n";
    check("negative_reference_really_falls_to_original_420Hz",std::abs(beforeHz-sourceHz)<.2);
    check("corrected_actual_audio_stays_at_authored_target_not_source_pitch",afterHz>0&&std::abs(1200*std::log2(afterHz/targetHz))<5.);
    check("original_request_masks_are_not_edited",request.sourceMidi[100]==0&&request.targetMidi[100]==0);
    // A caller-declared unpitched source does not gain permission from a hint-free
    // acoustic sine. The generic detector must never invent a target note.
    auto unpitched=request;unpitched.sourceMidi.assign(201,0);unpitched.targetMidi.assign(201,0);unpitched.sourceMidiHint.clear();unpitched.targetMidiIntent.clear();unpitched.sourceRecoveryObserver={};
    const auto dry=renderer.render(unpitched,&error);bool identical=dry.getNumSamples()==source.getNumSamples();if(identical)for(int i=0;i<48000;++i)identical&=dry.getSample(0,i)==source.getSample(0,i);
    check("explicit_unpitched_without_intent_stays_original_PCM",identical);
    // A8: a genuine unpitched excitation under a non-identity clock is
    // sensitive to timing, but must ignore different intended note centres.
    // Noise seed and filter are fixed so this fixture is repeatable.
    juce::AudioBuffer<float> sibilant(1,48000);std::uint32_t rng=0x243f6a88u;float previous=0;
    for(int i=0;i<sibilant.getNumSamples();++i){rng=rng*1664525u+1013904223u;const auto x=float(rng>>8)*(1.f/8388608.f)-1.f;sibilant.setSample(0,i,.08f*(x-previous));previous=x;}
    unpitched.input=&sibilant;unpitched.targetSamples=72000;
    unpitched.timeMap={{0,0},{.31,.17},{.85,.66},{1.5,1.}};
    for(bool native:{false,true})
    {
        unpitched.mld5UseNativeGrid=native;
        auto neutral=unpitched;neutral.sourceMidi.assign(301,0);neutral.targetMidi.assign(301,0);
        // Intention is not measured voicing. A typed fricative supplies no source hint.
        auto low=neutral,high=neutral;low.targetMidiIntent.assign(301,53.f);high.targetMidiIntent.assign(301,67.f);
        const auto zero=renderer.render(neutral,&error),down=renderer.render(low,&error),up=renderer.render(high,&error);
        const bool same=zero.getNumChannels()==1&&down.getNumChannels()==1&&up.getNumChannels()==1&&zero.getNumSamples()==72000&&down.getNumSamples()==72000&&up.getNumSamples()==72000
            &&std::memcmp(zero.getReadPointer(0),down.getReadPointer(0),72000*sizeof(float))==0
            &&std::memcmp(zero.getReadPointer(0),up.getReadPointer(0),72000*sizeof(float))==0;
        check(native?"A8_native_sibilant_centres_bit_exact_under_warp":"A8_legacy_sibilant_centres_bit_exact_under_warp",same);
        check(native?"A8_native_warped_sibilant_audible":"A8_legacy_warped_sibilant_audible",same&&zero.getRMSLevel(0,3000,65000)>.01f);
    }
    // A true noise-to-vowel transition in an otherwise voiced render. Test
    // both identical grids and legacy 48k -> 44.1k conversion.
    const bool strict=juce::SystemStats::getEnvironmentVariable("HACHI_MLD5_TEST_STRICT_UV",{})=="1";
    for(const int rate:{48000,44100})
    {
        juce::AudioBuffer<float> mixed(1,rate);
        const int onset=rate/2;
        for(int i=0;i<rate;++i)mixed.setSample(0,i,i<onset?sibilant.getSample(0,i)
            :float(.06*std::sin((i-onset)*2*juce::MathConstants<double>::pi*sourceHz/rate)));
        auto probe=unpitched;
        probe.input=&mixed;probe.targetSamples=rate;probe.sampleRate=rate;probe.timeMap={{0,0},{1,1}};
        probe.mld5UseNativeGrid=false;probe.sourceMidi.assign(201,sourceMidi);probe.targetMidi.assign(201,79.f);
        std::fill_n(probe.sourceMidi.begin(),100,0.f);std::fill_n(probe.targetMidi.begin(),100,0.f);
        const auto actual=renderer.render(probe,&error);
        double peak=0.;
        if(actual.getNumSamples()==rate)
            for(int i=onset-rate/200;i<onset;++i)peak=std::max(peak,double(std::abs(actual.getSample(0,i)-mixed.getSample(0,i))));
        log<<"noise_to_vowel_pre_onset_delta_"<<rate<<"="<<juce::String(peak,9)<<"\n";
        check(rate==48000?"noise_to_vowel_same_grid_uv_control":"noise_to_vowel_converted_grid_uv_control",
            actual.getNumSamples()==rate&&(strict?peak<1.e-6:peak>.001));
    }
    return out.getChildFile("verification.txt").replaceWithText(log)&&ok;
}
}
