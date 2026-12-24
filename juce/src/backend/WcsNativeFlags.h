#pragma once
#include <juce_core/juce_core.h>
#include <array>
#include <cstdlib>
#include <cmath>
namespace hachi::backend {
// Private native whitelist: does not accept UTAU routing/time/pitch flags.

inline constexpr const char* wcsNativeFlagNames[] = {"g","MO","ME","Mr","NA","MT","MB","Mo","Mt","Mb","Mg","Mc","MG","MC"};
using WcsNativeFlagValues = std::array<float,std::size(wcsNativeFlagNames)>;
inline bool parseWcsNativeFlags(const juce::String& text,WcsNativeFlagValues& values,juce::String* canonical=nullptr)
{
    values={}; WcsNativeFlagValues parsed{}; std::array<bool,std::size(wcsNativeFlagNames)> seen{}; const auto input=text.toStdString();const char* p=input.c_str();
    while(*p){
        while(*p==' '||*p=='\t'||*p==',')++p;if(!*p)break;
        const char* start=p;while((*p>='A'&&*p<='Z')||(*p>='a'&&*p<='z'))++p;
        const std::string name(start,p);int index=-1;
        for(size_t i=0;i<values.size();i++)if(name==wcsNativeFlagNames[i])index=static_cast<int>(i);
        if(index<0||!(*p=='+'||*p=='-'||*p=='.'||(*p>='0'&&*p<='9')))return false;
        char* end=nullptr;const double v=std::strtod(p,&end);
        if(end==p||!std::isfinite(v))return false;
        const bool moDialect=name=="Mo" || name=="Mt" || name=="Mb";
        const bool growl = index>=10;
        if(!growl && !moDialect && std::abs(v)>(index==0?50.:100.))return false;
        if((!moDialect && !growl) || !seen[index])parsed[index]=static_cast<float>(juce::jlimit(growl?0.:-100.,100.,v));
        seen[index]=true;p=end;
    }
    values=parsed;
    if(canonical){canonical->clear();for(size_t i=0;i<values.size();i++)if(values[i]!=0)*canonical+=juce::String(wcsNativeFlagNames[i])+juce::String(values[i],6).trimCharactersAtEnd("0").trimCharactersAtEnd(".");}
    return true;
}
}
