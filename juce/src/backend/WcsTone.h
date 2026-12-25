#pragma once
#include <juce_core/juce_core.h>
#include <array>
#include <algorithm>
#include <cmath>
#include <vector>

namespace hachi::backend
{
// WCS native v4 order. No routing, timing or pitch controls in this vocabulary.
inline constexpr std::array<const char*,14> wcsNames{"g","MO","ME","Mr","NA","MT","MB","Mo","Mt","Mb","Mg","Mc","MG","MC"};
using WcsValues=std::array<float,wcsNames.size()>;
inline float wcsMax(int p){return p==0?50.f:100.f;}
inline float wcsMin(int p){return p>=10?0.f:-wcsMax(p);}
struct WcsLane
{
    int parameter=0;
    float value=0;
    bool enabled=false;
    // Normalised note-local time keeps author points attached across stretching.
    std::vector<std::pair<double,float>> points;
    bool operator==(const WcsLane&)const=default;
    float at(double x)const
    {
        if(!enabled||points.empty())return value;
        auto b=std::upper_bound(points.begin(),points.end(),x,[](double t,const auto& pt){return t<pt.first;});
        if(b==points.begin())return b->second;
        auto a=std::prev(b);if(b==points.end())return a->second;
        return a->second+float((x-a->first)/(b->first-a->first))*(b->second-a->second);
    }
    bool valid()const
    {
        if(parameter<0||parameter>=int(wcsNames.size())||points.size()>4096)return false;
        const auto allowed=[&](float v){return std::isfinite(v)&&v>=wcsMin(parameter)&&v<=wcsMax(parameter);};
        if(!allowed(value))return false;
        double last=-1;
        for(auto [x,y]:points){if(!(x>=0&&x<=1&&x>last&&allowed(y)))return false;last=x;}
        return true;
    }
};
struct WcsTone
{
    std::vector<WcsLane> lanes;
    bool operator==(const WcsTone&)const=default;
    WcsValues at(double time)const
    {
        WcsValues v{};for(const auto& lane:lanes)v.at(lane.parameter)=lane.at(time);return v;
    }
    void set(const WcsLane& lane)
    {
        if(!lane.valid())return;
        auto i=std::lower_bound(lanes.begin(),lanes.end(),lane.parameter,[](const auto& l,int p){return l.parameter<p;});
        const bool found=i!=lanes.end()&&i->parameter==lane.parameter;
        if(lane.value==0&&lane.points.empty()){if(found)lanes.erase(i);}
        else if(found)*i=lane;else lanes.insert(i,lane);
    }
    juce::String encode()const
    {
        juce::Array<juce::var> rows;
        for(const auto& l:lanes){juce::Array<juce::var> row;row.add(wcsNames[l.parameter]);row.add(l.value);row.add(l.enabled);
            for(auto [x,y]:l.points){row.add(x);row.add(y);}rows.add(juce::var(row));}
        return juce::JSON::toString(juce::var(rows),true,17);
    }
    static WcsTone decode(const juce::String& text)
    {
        WcsTone tone;if(text.isEmpty())return tone;
        const auto data=juce::JSON::parse(text);
        if(auto* rows=data.getArray();rows&&rows->size()<=int(wcsNames.size()))for(const auto& r:*rows)
        {
            if(!r.isArray()||r.size()<3||r.size()>8195||r.size()%2==0)continue;
            WcsLane lane;const auto name=r[0].toString();
            while(lane.parameter<int(wcsNames.size())&&name!=wcsNames[lane.parameter])++lane.parameter;
            lane.value=float(r[1]);lane.enabled=bool(r[2]);
            for(int j=3;j<r.size();j+=2)lane.points.emplace_back(double(r[j]),float(r[j+1]));
            tone.set(lane);
        }
        return tone;
    }
};
inline WcsValues sampleTone(const std::vector<WcsValues>& frames,double x)
{
    if(frames.empty())return {};
    x=std::clamp(x,0.,double(frames.size()-1));auto i=size_t(x);auto v=frames[i];
    if(i+1<frames.size())for(size_t p=0;p<v.size();++p)v[p]+=float(x-i)*(frames[i+1][p]-v[p]);
    return v;
}
}
