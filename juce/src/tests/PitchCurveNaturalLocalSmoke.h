#pragma once
#include "../ProjectModel.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <iostream>
#include <limits>

namespace hachi
{
inline bool runPitchCurveNaturalLocalSmoke(const juce::File& output)
{
    if(output.createDirectory().failed())return false;
    bool ok=true;juce::String log;std::uint64_t samples=0;double maximumError=0;
    const auto check=[&](const char* name,bool pass){ok&=pass;log+=juce::String(name)+"="+(pass?"PASS":"FAIL")+"\n";std::cout<<name<<"="<<pass<<std::endl;};
    // Independent literal pre-optimization natural evaluator, including interval
    // clamping, float rounding, last-repeated-X selection and zero end tangents.
    const auto legacy=[](const std::vector<PitchCurveEditPoint>& points,double time)->float
    {
        if(points.empty())return 60.f;if(points.size()==1)return points.front().targetMidi;
        const auto right=std::upper_bound(points.begin(),points.end(),time,[](double t,const auto& p){return t<p.timeSeconds;});
        if(right==points.begin())return points.front().targetMidi;if(right==points.end())return points.back().targetMidi;
        const auto r=std::size_t(right-points.begin()),l=r-1;const auto& a=points[l];const auto& b=points[r];const auto span=b.timeSeconds-a.timeSeconds;
        if(time==a.timeSeconds)return a.targetMidi;if(span<=1.e-9)return b.targetMidi;
        if(b.shape!=PitchCurveShape::natural)return evaluatePitchCurve(points,time);
        const auto u=float(juce::jlimit(0.,1.,(time-a.timeSeconds)/span));
        std::vector<double> intervals(points.size()-1);std::vector<float> secants(points.size()-1);
        for(std::size_t i=0;i+1<points.size();++i){intervals[i]=std::max(1.e-9,points[i+1].timeSeconds-points[i].timeSeconds);secants[i]=(points[i+1].targetMidi-points[i].targetMidi)/float(intervals[i]);}
        std::vector<float> tangents(points.size(),0.f);
        for(std::size_t i=1;i+1<points.size();++i){const auto before=secants[i-1],after=secants[i];if(before==0.f||after==0.f||std::signbit(before)!=std::signbit(after))continue;const auto first=2.*intervals[i]+intervals[i-1],second=intervals[i]+2.*intervals[i-1];tangents[i]=float((first+second)/(first/before+second/after));}
        const auto h00=2.f*u*u*u-3.f*u*u+1.f,h10=u*u*u-2.f*u*u+u,h01=-2.f*u*u*u+3.f*u*u,h11=u*u*u-u*u;
        return h00*a.targetMidi+h10*float(span)*tangents[l]+h01*b.targetMidi+h11*float(span)*tangents[r];
    };
    std::vector<std::vector<PitchCurveEditPoint>> cases{
        {},{{0,60}},{{0,60},{1,64}},{{0,60},{.01,63},{.5,62},{1,66}},
        {{0,60},{.2,60},{.4,61},{.7,61},{1,60}},
        {{-.2,64},{0,60},{.3,62},{.3,67},{.6,63},{1.2,62}},
        {{1.e8,60},{1.e8+.0001,64},{1.e8+.005,61},{1.e8+.2,66}},
        {{0,60},{.2,64},{.2+5.e-10,61},{.4,65},{1,59}}
    };
    std::vector<PitchCurveEditPoint> dense;for(int i=0;i<8192;++i)dense.push_back({i*.005,float(60.+.001*i+std::sin(i*.031)),PitchCurveShape::natural});cases.push_back(dense);
    bool exact=true;
    for(const auto& curve:cases)
    {
        std::vector<double> times{-1.,0.,1.};
        if(!curve.empty()){
            const auto first=curve.front().timeSeconds,last=curve.back().timeSeconds;
            for(int i=0;i<=512;++i)times.push_back(first+(last-first)*i/512.);
            const auto stride=std::max<std::size_t>(1,curve.size()/128);
            for(std::size_t i=0;i<curve.size();i+=stride){times.push_back(curve[i].timeSeconds);times.push_back(std::nextafter(curve[i].timeSeconds,-std::numeric_limits<double>::infinity()));times.push_back(std::nextafter(curve[i].timeSeconds,std::numeric_limits<double>::infinity()));}
        }
        for(const auto time:times){const auto a=legacy(curve,time),b=evaluatePitchCurve(curve,time);++samples;maximumError=std::max(maximumError,double(std::abs(a-b)));exact&=std::memcmp(&a,&b,sizeof(float))==0;}
    }
    check("natural_local_matches_legacy_float_bits",exact);
    check("same_X_jump_and_ULP_neighbours_keep_exact_values",evaluatePitchCurve(cases[5],.3)==67.f&&evaluatePitchCurve(cases[5],std::nextafter(.3,0.))<63.f);
    std::vector<float> oldValues,newValues;oldValues.reserve(2048);newValues.reserve(2048);
    auto started=juce::Time::getMillisecondCounterHiRes();for(int i=0;i<2048;++i)oldValues.push_back(legacy(dense,(i+.37)*dense.back().timeSeconds/2048.));const auto oldMs=juce::Time::getMillisecondCounterHiRes()-started;
    started=juce::Time::getMillisecondCounterHiRes();for(int i=0;i<2048;++i)newValues.push_back(evaluatePitchCurve(dense,(i+.37)*dense.back().timeSeconds/2048.));const auto newMs=juce::Time::getMillisecondCounterHiRes()-started;
    check("dense_curve_benchmark_outputs_are_identical",oldValues==newValues);
    log+="samples="+juce::String(juce::int64(samples))+" maximum_midi_error="+juce::String(maximumError,12)+" old_ms="+juce::String(oldMs,6)+" local_ms="+juce::String(newMs,6)+"\n";
    std::cout<<"natural samples="<<samples<<" max_error="<<maximumError<<" old_ms="<<oldMs<<" local_ms="<<newMs<<std::endl;
    return output.getChildFile("natural-local-verification.txt").replaceWithText(log)&&ok;
}
}
