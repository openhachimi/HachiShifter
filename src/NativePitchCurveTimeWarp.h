#pragma once
#include "ProjectModel.h"
#include "NativeSharedEnvelope.h"
#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>

namespace hachi
{
// Exact composition of an authored pitch curve with a monotone piecewise-affine
// TIME warp. Moving only its anchors is wrong when a clock breakpoint lies inside
// a Bezier/natural segment: the old normalized handles then describe another
// pitch trajectory. Split at every real warp corner with the one exact cubic
// slicer, then apply each interval's affine time map. No pitch sampling/flattening
// or arbitrary bell-shaped source warp is used.
inline bool warpNativePitchCurveExact(const std::vector<PitchCurveEditPoint>& original,
    const std::vector<double>& oldTimeCorners,const std::function<double(double)>& newTimeAt,
    std::vector<PitchCurveEditPoint>& output)
{
    if(original.empty()){output.clear();return true;}
    if(!newTimeAt)return false;
    for(std::size_t i=0;i<original.size();++i)
        if(!std::isfinite(original[i].timeSeconds)||!std::isfinite(original[i].targetMidi)
            ||(i&&original[i].timeSeconds<original[i-1].timeSeconds))return false;
    const auto first=original.front().timeSeconds,last=original.back().timeSeconds;
    if(first==last)
    {
        auto result=original;const auto time=newTimeAt(first);if(!std::isfinite(time))return false;
        for(auto& point:result)point.timeSeconds=time;output=std::move(result);return true;
    }
    std::vector<double> cuts{first,last};
    for(const auto time:oldTimeCorners)
    {if(!std::isfinite(time))return false;if(time>first&&time<last)cuts.push_back(time);}
    std::sort(cuts.begin(),cuts.end());cuts.erase(std::unique(cuts.begin(),cuts.end()),cuts.end());
    std::vector<PitchCurveEditPoint> result;
    double previous=-std::numeric_limits<double>::infinity();
    for(std::size_t i=1;i<cuts.size();++i)
    {
        const auto from=cuts[i-1],to=cuts[i],mappedFrom=newTimeAt(from),mappedTo=newTimeAt(to);
        // A zero-width interval carries no geometry. Cut lists legitimately
        // contain one at a curve/clock endpoint (the note end equals the last
        // control), and slicing it used to reject the WHOLE stretch.
        if(to-from<=1.e-9)continue;
        // A zero-length mapped interval is a HOLD (e.g. a consonant span that
        // does not advance the note's own clock). Only reordering is invalid.
        if(!std::isfinite(mappedFrom)||!std::isfinite(mappedTo)||mappedTo<mappedFrom||mappedFrom<previous)return false;
        // Ensure callers really supplied an affine interval. This is a guard,
        // not a curve approximation; an undisclosed clock corner must fail.
        const auto midpoint=newTimeAt((from+to)*.5);
        if(!std::isfinite(midpoint)||std::abs(midpoint-(mappedFrom+mappedTo)*.5)>1.e-8)return false;
        std::vector<PitchCurveEditPoint> piece;
        if(!sliceNativePitchCurve(original,from,to,piece))return false;
        const auto scale=(mappedTo-mappedFrom)/(to-from);
        for(auto point:piece)
        {
            // The previous slice already owns every directed equal-X point at
            // this shared boundary. Do not insert its left/right step twice.
            if(i>1&&point.timeSeconds==piece.front().timeSeconds)continue;
            const auto local=point.timeSeconds;
            // Cubic root subdivision can round its endpoint by one ULP. The
            // clock corner itself is authoritative; retain every equal-X side
            // at that exact coordinate instead of accidentally adding a ramp.
            point.timeSeconds=local==piece.front().timeSeconds?mappedFrom
                :local==piece.back().timeSeconds?mappedTo:mappedFrom+local*scale;
            if(!result.empty()&&point.timeSeconds<result.back().timeSeconds)return false;
            result.push_back(point);
        }
        previous=mappedTo;
    }
    if(result.empty())return false;output=std::move(result);return true;
}

// A sampled source contour is a linear curve too. A real clock corner between
// detector samples must become an interpolated knot BEFORE time is changed.
inline bool warpNativeSourceContourExact(const NoteData& note,const std::vector<double>& corners,
    const std::function<double(double)>& newTimeAt,std::vector<PitchPoint>& output)
{
    auto result=note.contour;
    for(std::size_t i=0;i<result.size();++i)
        if(!std::isfinite(result[i].timeSeconds)||(i&&result[i].timeSeconds<result[i-1].timeSeconds))return false;
    for(const auto time:corners)
    {
        if(!std::isfinite(time))return false;
        const auto right=std::upper_bound(note.contour.begin(),note.contour.end(),time,
            [](double t,const auto& p){return t<p.timeSeconds;});
        if(right==note.contour.begin()||right==note.contour.end())continue;
        const auto& left=*std::prev(right);if(left.timeSeconds==time)continue;
        if(std::any_of(result.begin(),result.end(),[&](const auto& p){return p.timeSeconds==time;}))continue;
        const auto u=(time-left.timeSeconds)/(right->timeSeconds-left.timeSeconds);
        auto point=left;point.timeSeconds=time;
        point.relativeCents=static_cast<float>(left.relativeCents+(right->relativeCents-left.relativeCents)*u);
        point.withoutVibratoCents=static_cast<float>(left.withoutVibratoCents+(right->withoutVibratoCents-left.withoutVibratoCents)*u);
        point.voiced=left.voiced&&right->voiced;
        point.hasManualTarget=left.hasManualTarget||right->hasManualTarget;
        point.manualTargetCents=static_cast<float>(renderedPitchCents(note,left)
            +(renderedPitchCents(note,*right)-renderedPitchCents(note,left))*u);
        result.push_back(point);
    }
    std::stable_sort(result.begin(),result.end(),[](const auto& a,const auto& b){return a.timeSeconds<b.timeSeconds;});
    double previous=-std::numeric_limits<double>::infinity();
    for(auto& point:result){point.timeSeconds=newTimeAt(point.timeSeconds);if(!std::isfinite(point.timeSeconds)||point.timeSeconds<previous)return false;previous=point.timeSeconds;}
    output=std::move(result);return true;
}

inline bool warpNativeAmplitudeEnvelopeExact(std::vector<AmplitudeEnvelopePoint>& points,
    const std::vector<double>& corners,const std::function<double(double)>& newTimeAt)
{
    const auto original=points;auto result=points;
    for(const auto time:corners)
    {
        const auto right=std::upper_bound(original.begin(),original.end(),time,[](double t,const auto& p){return t<p.timeSeconds;});
        if(right==original.begin()||right==original.end()||std::prev(right)->timeSeconds==time)continue;
        if(std::any_of(result.begin(),result.end(),[&](const auto& p){return p.timeSeconds==time;}))continue;
        result.push_back({time,nativeEnvelopeDbAt(original,time),std::prev(right)->linearToNext,true});
    }
    std::stable_sort(result.begin(),result.end(),[](const auto& a,const auto& b){return a.timeSeconds<b.timeSeconds;});
    double previous=-std::numeric_limits<double>::infinity();
    for(auto& point:result){point.timeSeconds=newTimeAt(point.timeSeconds);if(!std::isfinite(point.timeSeconds)||point.timeSeconds<previous)return false;previous=point.timeSeconds;}
    points=std::move(result);return true;
}

inline bool nativePitchCurveHasNaturalSegments(const std::vector<PitchCurveEditPoint>& points)
{
    return points.size()>1&&std::any_of(std::next(points.begin()),points.end(),
        [](const auto& point){return point.shape==PitchCurveShape::natural;});
}

// Freeze the actual shared natural spline, not a note-local reconstruction.
// Materialize every participating note in the transaction, including its full
// nominal domain: the run between its last handle and its neighbour's first is
// part of the same spline. Cross-parent/graph ownership needs a wider transaction
// and is deliberately refused instead of silently changing an untouched reader.
inline bool prepareNativeSharedNaturalWarp(const ClipData& original,const SharedPitchLines& lines,
    std::map<juce::String,std::vector<PitchCurveEditPoint>>& output,bool validateOnly=false)
{
    for(const auto& note:original.notes)
    {
        const auto member=lines.memberFor(note.id);
        if(!member||!member->line||!member->renderSharedCurve)continue;
        bool natural=false;for(const auto& piece:member->line->pieces)natural|=nativePitchCurveHasNaturalSegments(piece.points);
        if(!natural)continue;
        if(member->connectionPitchOnly||member->virtualSinglePitch||!member->connectionPitchWindows.empty())return false;
        // A single per-track line legitimately holds several pieces. Requiring
        // exactly one piece used to reject every stretch on a shared track line;
        // what must still hold is that the line has ONE owner of natural context:
        // the note's own slice. Extra pieces are allowed because the exact slice
        // below is taken from the whole line.
        for(const auto& item:lines.byNote)if(item.second.line==member->line
            &&std::none_of(original.notes.begin(),original.notes.end(),[&](const auto& n){return n.id==item.first;}))return false;
        if(validateOnly)continue;
        const auto start=original.startSeconds+note.startSeconds;
        const auto own=ownPitchPoints(note);
        const auto from=start+std::min(0.0,own.empty()?0.0:own.front().timeSeconds);
        const auto to=start+std::max(note.durationSeconds,own.empty()?note.durationSeconds:own.back().timeSeconds);
        std::vector<PitchCurveEditPoint> points;
        for(const auto& piece:member->line->pieces)
        {
            const auto pieceEnd=piece.from+[&]{double last=0.;for(const auto& p:piece.points)last=std::max(last,p.timeSeconds-piece.from);return last;}();
            const auto a=std::max(from,piece.from),b=std::min(to,pieceEnd);
            if(b<=a)continue;
            std::vector<PitchCurveEditPoint> sliced;
            if(!sliceNativePitchCurve(piece.points,a,b,sliced))return false;
            points.insert(points.end(),sliced.begin(),sliced.end());
        }
        if(points.empty())return false;
        for(auto& point:points)point.timeSeconds+=from-start;
        output.emplace(note.id,std::move(points));
    }
    return true;
}
}
