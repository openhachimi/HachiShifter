#pragma once
#include "NativeTrimSource.h"
#include <algorithm>
#include <cmath>
#include <limits>

namespace hachi
{
// One deterministic target-policy authority, used both by prepare and cold
// verification. All source coordinates below are full-file seconds. No IO/NN,
// source edits, slow-baseline subtraction, or material-quality rejection.
namespace nativeBodyPitch
{
struct Policy
{
    bool calibrated = false;
    double centre = -1, correctionCents = 0, reliableSeconds = 0;
    juce::String issue;
};
inline double weightedMedian(std::vector<std::pair<double,double>> values)
{
    std::sort(values.begin(),values.end());
    double total=0, sum=0;for(const auto& v:values)total+=v.second;
    for(const auto& v:values){sum+=v.second;if(sum>=total*.5)return v.first;}
    return values.empty()?0:values.back().first;
}
inline Policy measure(const NoteData& note,const ClipData& owner,double ownerNoteStart)
{
    Policy result;
    const auto unavailable=[&](const char* text){result.issue=text;return result;};
    if(note.pronunciationKind!=PronunciationKind::normal||note.materialAudioId.isEmpty()||note.materialRegionId.isEmpty())
        return unavailable("No bound ordinary material V support; retained full source trend");
    if(!note.sourcePitchMeasured||!owner.nativeSourcePitchComplete||owner.nativeSourcePitchPending
        ||owner.materialSourceAnalysisPending||!owner.nativeSourcePitch||owner.nativeSourcePitch->size()<2||note.sourceMidiCenter<0)
        return unavailable("Complete measured source unavailable; calibration deferred, full source trend retained");
    const auto clock=nativeClipClock(owner);
    if(clock.size()<2)return unavailable("Missing actual source clock; retained full source trend");
    for(size_t i=0;i<clock.size();++i)if(!std::isfinite(clock[i].sourceSeconds)||!std::isfinite(clock[i].targetSeconds)
        ||(i&&(clock[i].sourceSeconds<=clock[i-1].sourceSeconds||clock[i].targetSeconds<=clock[i-1].targetSeconds)))
        return unavailable("Nonmonotone source clock; retained full source trend");
    const auto from=owner.sourceOffsetSeconds+nativeSourceTimeAt(clock,ownerNoteStart);
    const auto to=owner.sourceOffsetSeconds+nativeSourceTimeAt(clock,ownerNoteStart+note.durationSeconds);
    struct Run {double from=0,to=0;std::vector<std::pair<double,double>> values;};
    std::vector<Run> runs;const auto& raw=*owner.nativeSourcePitch;
    for(const auto& segment:note.nativeSegments)if(segment.role==NativeSegmentRole::vowel)
    {
        // Bound segments are pronunciation-local, not full-file nor target time.
        const auto v0=note.nativeSourceStartSeconds+segment.sourceStartSeconds;
        const auto v1=note.nativeSourceStartSeconds+segment.sourceEndSeconds;
        if(!std::isfinite(v0)||!std::isfinite(v1)||v1<=v0)continue;
        // Exclude onset and release, then bound the central window to 1s. This
        // geometry does not require a flat slope: slow rise/U/vibrato survive.
        auto begin=std::max(from,v0+std::min(.040,(v1-v0)*.25));
        auto end=std::min(to,v1-std::min(.020,(v1-v0)*.10));
        if(end-begin>1.){const auto mid=(begin+end)*.5;begin=mid-.5;end=mid+.5;}
        Run run;
        const auto flush=[&](){if(!run.values.empty())runs.push_back(std::move(run));run={};};
        auto first=std::lower_bound(raw.begin(),raw.end(),begin,[](const auto& p,double s){return p.sourceSeconds<s;});
        if(first!=raw.begin())--first;
        for(auto it=first;it!=raw.end()&&std::next(it)!=raw.end()&&it->sourceSeconds<end;++it)
        {
            const auto& a=*it;const auto& b=*std::next(it);
            const auto l=std::max(begin,a.sourceSeconds),r=std::min(end,b.sourceSeconds);
            if(r<=l)continue;
            if(!a.voiced||!b.voiced||b.sourceSeconds-a.sourceSeconds>.0300001||!std::isfinite(a.midi)||!std::isfinite(b.midi)
                ||a.midi<0||b.midi<0){flush();continue;}
            if(run.values.empty())run.from=l;
            run.to=r;
            const auto u=((l+r)*.5-a.sourceSeconds)/(b.sourceSeconds-a.sourceSeconds);
            run.values.push_back({a.midi+(b.midi-a.midi)*u,r-l});
        }
        flush();
    }
    std::sort(runs.begin(),runs.end(),[](const auto& a,const auto& b){return b.to-b.from<a.to-a.from;});
    if(runs.empty())return unavailable("No voiced V body (UV/onset/short excluded); retained full source trend");
    // A short syllable may simply not contain 60 ms of contiguous voiced vowel.
    // Refusing there kept the WHOLE source trend, so a short note carried the
    // recorded dip uncorrected (measured on the delivery: notes without a 60 ms
    // body stayed ~46 cents flat while calibrated ones were corrected by up to
    // 261 cents). Accept the shorter run when that is all the note has, but
    // demand at least 30 ms so the centre is measured over several pitch periods.
    const auto available=runs.front().to-runs.front().from;
    if(available<.030-1.e-9)
        return unavailable("No contiguous >=60ms voiced V body (UV/onset/short excluded); retained full source trend");
    const auto& run=runs.front();const auto median=weightedMedian(run.values);
    if(runs.size()>1&&runs[1].to-runs[1].from>=(run.to-run.from)*.8
        &&std::abs(weightedMedian(runs[1].values)-median)>1.)
        return unavailable("Ambiguous competing contiguous V bodies; retained full source trend");
    auto deviations=run.values;for(auto& v:deviations)v.first=std::abs(v.first-median);
    const auto radius=std::max(.35,3*weightedMedian(deviations));
    std::vector<std::pair<double,double>> robust;
    for(const auto& v:run.values)if(std::abs(v.first-median)<=radius){robust.push_back(v);result.reliableSeconds+=v.second;}
    if(result.reliableSeconds<std::min(.060,available*.5)-1.e-9)return unavailable("Insufficient robust voiced V duration; retained full source trend");
    result.centre=weightedMedian(std::move(robust));
    // NOTE: this centres the recording on the pitch the material IS
    // (sourceMidiCenter), which the calibration contract and its smoke test
    // require. Centring on midiNote instead was tried and rejected: it broke 7
    // existing assertions (slow_rise / U_expression / vibrato calibrated, and the
    // prepared render request) and would silently redefine the field's meaning.
    // The remaining "note sings the recording's pitch" cases are therefore a
    // target-selection question, not a correction-formula question.
    result.correctionCents=(double(note.sourceMidiCenter)-result.centre)*100;
    result.calibrated=true;return result;
}
// Dense actual projected raw contour, all original knots and clock corners.
// The 1ms lattice is bounded; the exact raw knots prevent corner smoothing.
inline bool projected(const NoteData& note,const ClipData& owner,double ownerNoteStart,
    std::vector<PitchCurveEditPoint>& points,juce::String& error)
{
    points.clear();const auto clock=nativeClipClock(owner);
    if(!owner.nativeSourcePitch||owner.nativeSourcePitch->empty()||clock.size()<2||note.sourceMidiCenter<0)return true;
    double begin=0,end=note.durationSeconds;
    for(const auto& p:note.contour){begin=std::min(begin,p.timeSeconds);end=std::max(end,p.timeSeconds);}
    if(!std::isfinite(begin)||!std::isfinite(end)||end<=begin||end-begin>3600){error="Invalid bounded body-centred projection support";return false;}
    std::vector<double> times{begin,end,0,note.durationSeconds};
    const auto steps=size_t(std::ceil((end-begin)/.001));
    for(size_t i=0;i<=steps;++i)times.push_back(begin+(end-begin)*i/std::max(size_t(1),steps));
    for(const auto& p:note.contour)times.push_back(p.timeSeconds);
    for(const auto& p:clock){const auto t=p.targetSeconds-ownerNoteStart;if(t>=begin&&t<=end)times.push_back(t);}
    const auto sourceBegin=owner.sourceOffsetSeconds+nativeSourceTimeAt(clock,ownerNoteStart+begin);
    const auto sourceEnd=owner.sourceOffsetSeconds+nativeSourceTimeAt(clock,ownerNoteStart+end);
    const auto& raw=*owner.nativeSourcePitch;
    auto first=std::lower_bound(raw.begin(),raw.end(),sourceBegin-1.e-7,[](const auto& p,double s){return p.sourceSeconds<s;});
    for(auto it=first;it!=raw.end()&&it->sourceSeconds<=sourceEnd+1.e-7;++it)
    {
        // nativeReferencePitchAt has a 1e-8 exact-knot tolerance. Preserve its
        // one-sided boundaries too, rather than spreading a step across 1ms.
        for(const auto source:{it->sourceSeconds-1.e-8,it->sourceSeconds,it->sourceSeconds+1.e-8})
        {
            const auto t=nativeTargetTimeAt(clock,source-owner.sourceOffsetSeconds)-ownerNoteStart;
            if(t<begin||t>end)continue;
            times.push_back(t);times.push_back(std::nextafter(t,-std::numeric_limits<double>::infinity()));
            times.push_back(std::nextafter(t,std::numeric_limits<double>::infinity()));
        }
    }
    std::sort(times.begin(),times.end());times.erase(std::unique(times.begin(),times.end()),times.end());
    if(times.size()>4000000){error="Body-centred projection point budget exceeded";return false;}
    for(const auto t:times)
    {
        const auto source=owner.sourceOffsetSeconds+nativeSourceTimeAt(clock,ownerNoteStart+t);
        const auto ref=nativeReferencePitchAt(owner,source);
        // UV has NO acoustic F0. Its numeric TARGET carrier is the score, not
        // a guessed source pitch and never a voiced observation. In particular,
        // do not read old PCs/manual targets or derived UV contour payload here:
        // refreshNativeTrimPitch may legitimately change those unused payloads,
        // which formerly changed the reconstructed UV-adjacent target ramp.
        // Raw UV and the render mask remain untouched; voiced source shape is
        // sampled solely from the actual raw+clock authority above.
        const auto midi=ref&&ref->voiced?note.midiNote+ref->midi-note.sourceMidiCenter:note.midiNote;
        if(!std::isfinite(midi)){error="Nonfinite projected raw source target";return false;}
        points.push_back({t,midi,PitchCurveShape::linear});
    }
    return true;
}
}
}
