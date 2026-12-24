#pragma once
#include "../NativeUtauIndependentSelector.h"
#include <juce_core/juce_core.h>
#include <iostream>
namespace hachi
{
inline bool runNativeUtauIndependentSmoke(const juce::File& output)
{
    namespace U=native_utau_independent;bool ok=true;juce::String log;
    const auto check=[&](const char* name,bool pass){ok&=pass;log+=juce::String(name)+"="+(pass?"PASS":"FAIL")+"\n";std::cout<<name<<"="<<pass<<std::endl;};
    std::istringstream ini("one.wav=a_C4_100,0,30,-100,10,5\ntwo.wav=a_D4_100,200,30,-100,10,5\nthree.wav=a_C4_200,400,30,-200,10,5\nfour.wav=-a_C4_80,600,30,-80,10,5\nfive.wav=a_C4_100,900,30,-100,10,5\n");
    auto rows=U::readOriginalOto(ini,"bank");U::Selector selector(rows,[](double ms){return U::roundTiesEven(ms);});
    U::Query note;note.label="a";note.tone=60;note.durationTicks=100;
    const auto direct=selector.findBest({"a"},note,0,100);
    check("same_bucket_uses_suffix_pitch_and_linear_duration",direct&&direct->file=="bank/one.wav");
    const auto context=selector.findBest({"-a","a"},note,0,100);
    check("ordered_first_existing_bucket_beats_better_later_score",context&&context->alias=="-a_C4_80");
    check("original_duplicate_alias_resolves_first_loaded_row",selector.firstOto("a_C4_100")&&selector.firstOto("a_C4_100")->offset==0);
    const auto longNote=selector.findBest({"a"},note,0,150);
    check("shortage_is_three_times_excess_linear_penalty",longNote&&longNote->alias=="a_C4_200");
    check("ticks_use_nearest_ties_even",U::roundTiesEven(40.5)==40&&U::roundTiesEven(41.5)==42);
    check("invalid_lowercase_pitch_is_not_a_fabricated_midi",U::pitchToMidi("c4")==-1);
    const auto seq=selector.selectSequence({note});
    check("phrase_start_uses_real_start_bucket",seq.size()==1&&seq[0].main()&&seq[0].main()->alias=="-a_C4_80");
    auto ext=note;ext.label="+";bool refused=false;try{selector.selectSequence({ext});}catch(...){refused=true;}
    check("unsupported_host_extender_is_explicit_not_approximate",refused);
    auto colored=rows;colored[1].colors={"soft"};U::Selector colorSelector(colored,[](double ms){return U::roundTiesEven(ms);});
    note.voiceColors[0]="soft";const auto chosen=colorSelector.findBest({"a"},note,0,100);
    check("voice_color_match_precedes_numerical_score",chosen&&chosen->alias=="a_D4_100");
    output.createDirectory();output.getChildFile("verification.txt").replaceWithText(log);return ok;
}
}
