#pragma once
#include "ProjectModel.h"
#include "NativeSharedEnvelope.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <functional>
#include <iterator>
#include <limits>
#include <memory>

namespace hachi
{
// Diagnostic only (HACHI_NATURAL_WARP_TRACE=<file>): one line per call, so the
// linear scan and the indexed path can be compared on the same fixture. The
// variable is empty in every normal run and then nothing is timed or written.
inline bool nativeSharedWarpTraceEnabled()
{
    static const bool enabled=[]()
    {
        return juce::SystemStats::getEnvironmentVariable("HACHI_NATURAL_WARP_TRACE",{}).isNotEmpty();
    }();
    return enabled;
}
inline void nativeSharedWarpTrace(const juce::String& line)
{
    const auto path=juce::SystemStats::getEnvironmentVariable("HACHI_NATURAL_WARP_TRACE",{});
    if(path.isNotEmpty())juce::File(path).appendText(line+"\n");
}
// Diagnostic only: a stable digest of the produced slices, so the indexed path
// can be compared point for point with the linear scan on the same fixture.
inline juce::uint64 nativeSharedWarpDigest(const std::map<juce::String,std::vector<PitchCurveEditPoint>>& slices)
{
    auto hash=1469598103934665603ull;
    const auto mix=[&hash](juce::uint64 value){hash^=value;hash*=1099511628211ull;};
    const auto mixDouble=[&mix](double value){juce::uint64 bits=0;std::memcpy(&bits,&value,sizeof(bits));mix(bits);};
    const auto mixFloat=[&mix](float value){juce::uint32 bits=0;std::memcpy(&bits,&value,sizeof(bits));mix(bits);};
    mix(static_cast<juce::uint64>(slices.size()));
    for(const auto& entry:slices)
    {
        mix(static_cast<juce::uint64>(entry.first.length()));
        for(int i=0;i<entry.first.length();++i)
            mix(static_cast<juce::uint64>(static_cast<juce::uint32>(entry.first[i])));
        mix(static_cast<juce::uint64>(entry.second.size()));
        for(const auto& point:entry.second)
        {
            mixDouble(point.timeSeconds);mixFloat(point.targetMidi);
            mix(static_cast<juce::uint64>(static_cast<int>(point.shape)));
            mixFloat(point.bezierX1);mixFloat(point.bezierY1);
            mixFloat(point.bezierX2);mixFloat(point.bezierY2);
            mix(point.diffSingerRestoreSupport?1u:0u);mix(point.highPrecisionBezier?1u:0u);
        }
    }
    return hash;
}
inline juce::String nativeSharedWarpDigestText(const std::map<juce::String,std::vector<PitchCurveEditPoint>>& slices)
{
    return juce::String::formatted("%016llx",static_cast<unsigned long long>(nativeSharedWarpDigest(slices)))
        +" entries="+juce::String(static_cast<int>(slices.size()));
}
namespace nativeSharedWarpDetail
{
// Converting project seconds to note-local seconds can put a clock corner
// a few ULPs either side of its control. Move just the cut, never the controls
// (equal-X controls can be the two different sides of a pitch step).
inline double alignedCut(const std::vector<PitchCurveEditPoint>& points,double time)
{
    const auto right=std::lower_bound(points.begin(),points.end(),time,
        [](const auto& point,double t){return point.timeSeconds<t;});
    auto distance=1.e-10,cut=time;
    if(right!=points.end()&&right->timeSeconds-time<=distance)
    {
        distance=right->timeSeconds-time;
        cut=right->timeSeconds;
    }
    if(right!=points.begin()&&time-std::prev(right)->timeSeconds<distance)
        cut=std::prev(right)->timeSeconds;
    return cut;
}
}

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
    {
        if(!std::isfinite(time))return false;
        const auto cut=nativeSharedWarpDetail::alignedCut(original,time);
        if(cut>first&&cut<last)cuts.push_back(cut);
    }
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
        const bool hasPreviousSlice=!result.empty();
        for(auto point:piece)
        {
            // The previous slice already owns every directed equal-X point at
            // this shared boundary. Do not insert its left/right step twice.
            if(hasPreviousSlice&&point.timeSeconds==piece.front().timeSeconds)continue;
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
    if(result.size()!=note.contour.size())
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

namespace nativeSharedWarpDetail
{
inline bool sliceNativePitchCurveWindow(const std::vector<PitchCurveEditPoint>& points,
    double from,double to,std::vector<PitchCurveEditPoint>& result);

// Match SharedPitchLine::midiAt: the NEXT piece start ends this piece, even
// if its last handle overhangs the seam, or is followed by a constant hold.
// The cubic slicer returns times relative to each cut, not to the note.
inline bool appendActiveSlice(const SharedPitchLine& line,std::size_t i,double start,
    double from,double to,std::vector<PitchCurveEditPoint>& output,bool windowed)
{
    const auto& piece=line.pieces[i];
    const auto a=i==0?from:std::max(from,piece.from);
    const auto b=i+1==line.pieces.size()?to:std::min(to,line.pieces[i+1].from);
    if(b<=a+1.e-12)return true;
    const auto lo=alignedCut(piece.points,a),hi=alignedCut(piece.points,b);
    std::vector<PitchCurveEditPoint> sliced;
    const auto slice=windowed?sliceNativePitchCurveWindow:sliceNativePitchCurve;
    if(!slice(piece.points,lo,hi,sliced))return false;
    const auto first=sliced.front().timeSeconds,last=sliced.back().timeSeconds;
    for(auto& point:sliced)
    {
        const auto local=point.timeSeconds;
        point.timeSeconds=local==first?a-start
            :local==last?b-start:(lo-start)+local;
        if(&point==&sliced.front()&&!output.empty()&&output.back().timeSeconds==point.timeSeconds
            &&output.back().targetMidi==point.targetMidi)continue;
        output.push_back(point);
    }
    return true;
}
}

// HACHI_PLAN_NATURAL_INDEX=0 scans every piece with the same ownership rules.
inline bool prepareNativeSharedNaturalWarpLinear(const ClipData& original,const SharedPitchLines& lines,
    std::map<juce::String,std::vector<PitchCurveEditPoint>>& output,bool validateOnly=false)
{
    const auto traceBegin=nativeSharedWarpTraceEnabled()?juce::Time::getMillisecondCounterHiRes():0.;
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
        for(std::size_t i=0;i<member->line->pieces.size();++i)
            if(!nativeSharedWarpDetail::appendActiveSlice(*member->line,i,start,from,to,points,false))return false;
        if(points.empty())return false;
        output.emplace(note.id,std::move(points));
    }
    if(nativeSharedWarpTraceEnabled())nativeSharedWarpTrace("natural-warp mode=linear notes="+juce::String(static_cast<int>(original.notes.size()))
        +" total_ms="+juce::String(juce::Time::getMillisecondCounterHiRes()-traceBegin,3)
        +" digest="+nativeSharedWarpDigestText(output));
    return true;
}

// ---------------------------------------------------------------------------
// Per-line piece index, built once per immutable line. The first piece
// also owns the leading hold, irrespective of its first control time.
namespace nativeSharedWarpDetail
{
struct LineIndex
{
    std::vector<double> froms;
    std::vector<unsigned char> sliceable;
    std::size_t points=0;
    bool anyNatural=false;
    bool indexable=false;
    void candidates(double from,double to,std::size_t pieceCount,std::vector<std::size_t>& out) const
    {
        out.clear();
        if(!indexable||!std::isfinite(from)||!std::isfinite(to))
        {
            out.resize(pieceCount);
            for(std::size_t i=0;i<pieceCount;++i)out[i]=i;
            return;
        }
        if(froms.empty()||to<=from)return;
        const auto next=std::upper_bound(froms.begin()+1,froms.end(),from);
        const auto begin=static_cast<std::size_t>(next-froms.begin()-1);
        const auto end=static_cast<std::size_t>(std::lower_bound(next,froms.end(),to)-froms.begin());
        out.reserve(end-begin);
        for(std::size_t i=begin;i<end;++i)out.push_back(i);
    }
};

inline bool pointsAreSliceable(const std::vector<PitchCurveEditPoint>& points)
{
    // Exactly the validation sliceNativePitchCurve performs before it emits.
    for(std::size_t i=1;i<points.size();++i)
    {
        const auto dx=points[i].timeSeconds-points[i-1].timeSeconds;
        if(!std::isfinite(dx)||dx<0)return false;
    }
    return true;
}

inline void buildLineIndex(const SharedPitchLine& line,LineIndex& index)
{
    index=LineIndex{};
    const auto count=line.pieces.size();
    index.froms.reserve(count);index.sliceable.reserve(count);
    index.indexable=true;
    for(const auto& piece:line.pieces)
    {
        if(!std::isfinite(piece.from)&&!(index.froms.empty()&&piece.from==-std::numeric_limits<double>::infinity()))
            index.indexable=false;
        if(!index.froms.empty()&&piece.from<index.froms.back())index.indexable=false;
        index.froms.push_back(piece.from);
        index.anyNatural=index.anyNatural||nativePitchCurveHasNaturalSegments(piece.points);
        index.sliceable.push_back(pointsAreSliceable(piece.points)?1:0);
        index.points+=piece.points.size();
    }
}

// At most four lines are kept, and never more than ~16 MB of their points: a
// plan walks the notes of one clip, whose shared lines are few, so this is a
// gesture-level reuse and not an unbounded cache. The index itself only holds
// per-piece scalars; the points stay where they already are, inside the line.
struct LineIndexCache
{
    static constexpr std::size_t capacity=4;
    static constexpr std::size_t pointBudget=400000;
    struct Entry
    {
        std::shared_ptr<const SharedPitchLine> line;
        std::shared_ptr<const LineIndex> index;
        juce::uint64 stamp=0;
    };
    std::vector<Entry> entries;
    juce::uint64 stamp=0;
    std::size_t heldPoints=0;
    std::shared_ptr<const LineIndex> get(const std::shared_ptr<const SharedPitchLine>& line,bool& built)
    {
        ++stamp;
        for(auto& entry:entries)
            if(entry.line.get()==line.get()){entry.stamp=stamp;built=false;return entry.index;}
        built=true;
        auto fresh=std::make_shared<LineIndex>();
        buildLineIndex(*line,*fresh);
        while(!entries.empty()&&(entries.size()>=capacity||heldPoints+fresh->points>pointBudget))
        {
            auto oldest=entries.begin();
            for(auto at=std::next(entries.begin());at!=entries.end();++at)
                if(at->stamp<oldest->stamp)oldest=at;
            heldPoints-=oldest->index->points;
            entries.erase(oldest);
        }
        heldPoints+=fresh->points;
        entries.push_back(Entry{line,fresh,stamp});
        return entries.back().index;
    }
};
inline LineIndexCache& lineIndexCache()
{
    // The planner runs on the message thread and on background workers; each
    // thread owns its own small cache, so no lock is needed and no result can
    // cross a thread.
    static thread_local LineIndexCache cache;
    return cache;
}

// The linear scan's ownership test, once per line instead of once per note and
// per map entry: every note the line is shared with must still be in the clip.
inline bool lineMembersArePresent(const SharedPitchLine& line,const SharedPitchLines& lines,
    const std::vector<juce::String>& presentIds)
{
    for(const auto& item:lines.byNote)
        if(item.second.line.get()==&line
            &&!std::binary_search(presentIds.begin(),presentIds.end(),item.first,
                [](const juce::String& a,const juce::String& b){return a.compare(b)<0;}))
            return false;
    return true;
}

// Hand the exact slicer only the run of points that can emit for [from, to].
//
// sliceNativePitchCurve walks the whole piece even when the note covers a few
// samples of it. Everything it derives is local: an interval emits only when it
// touches [from, to]; a cut interval's natural shape reads its own tangent and
// its neighbour's; a tangent reads the two secants around its point. The margin
// below covers that context, and the head/tail flat runs are only dropped when
// the real first/last point cannot take part. The slicer's arithmetic itself is
// not duplicated, approximated or reordered.
inline bool sliceNativePitchCurveWindow(const std::vector<PitchCurveEditPoint>& points,
    double from,double to,std::vector<PitchCurveEditPoint>& result)
{
    constexpr std::size_t margin=3;
    const auto count=points.size();
    if(count<=2*margin+2||!std::isfinite(from)||!std::isfinite(to))
        return sliceNativePitchCurve(points,from,to,result);
    const auto after=std::lower_bound(points.begin(),points.end(),from,
        [](const PitchCurveEditPoint& point,double time){return point.timeSeconds<time;});
    const auto upto=std::upper_bound(points.begin(),points.end(),to,
        [](double time,const PitchCurveEditPoint& point){return time<point.timeSeconds;});
    auto first=static_cast<std::size_t>(after-points.begin());
    auto last=upto==points.begin()?std::size_t(0):static_cast<std::size_t>(upto-points.begin())-1;
    first=first>margin?first-margin:0;
    last=last+margin<count?last+margin:count-1;
    if(from<points.front().timeSeconds)first=0;
    if(to>points.back().timeSeconds)last=count-1;
    if(first==0&&last+1==count)return sliceNativePitchCurve(points,from,to,result);
    const std::vector<PitchCurveEditPoint> window(points.begin()+static_cast<std::ptrdiff_t>(first),
        points.begin()+static_cast<std::ptrdiff_t>(last)+1);
    return sliceNativePitchCurve(window,from,to,result);
}
}

inline bool nativeSharedNaturalIndexEnabled()
{
    static const bool enabled=[]
    {
        const auto value=juce::SystemStats::getEnvironmentVariable("HACHI_PLAN_NATURAL_INDEX",{});
        return !(value=="0"||value.equalsIgnoreCase("false")||value=="off");
    }();
    return enabled;
}

// Freeze the actual shared natural spline, not a note-local reconstruction.
// Materialize every participating note in the transaction, including its full
// nominal domain: the run between its last handle and its neighbour's first is
// part of the same spline. Cross-parent/graph ownership needs a wider transaction
// and is deliberately refused instead of silently changing an untouched reader.
inline bool prepareNativeSharedNaturalWarp(const ClipData& original,const SharedPitchLines& lines,
    std::map<juce::String,std::vector<PitchCurveEditPoint>>& output,bool validateOnly=false)
{
    if(!nativeSharedNaturalIndexEnabled())
        return prepareNativeSharedNaturalWarpLinear(original,lines,output,validateOnly);
    const auto trace=nativeSharedWarpTraceEnabled();
    const auto callBegin=trace?juce::Time::getMillisecondCounterHiRes():0.;
    double indexMs=0,loopMs=0,sliceMs=0;
    std::size_t linesIndexed=0,indexesBuilt=0,indexHits=0,piecesIndexed=0,pointsIndexed=0;
    std::size_t notes=0,candidatesAsked=0,slices=0,naturalNotes=0;
    std::vector<juce::String> presentIds;
    auto presentIdsReady=false;
    struct LineState
    {
        std::shared_ptr<const nativeSharedWarpDetail::LineIndex> index;
        bool membersChecked=false,membersPresent=true;
    };
    std::map<const SharedPitchLine*,LineState> states;
    std::vector<std::size_t> candidates;
    for(const auto& note:original.notes)
    {
        ++notes;
        const auto member=lines.memberFor(note.id);
        if(!member||!member->line||!member->renderSharedCurve)continue;
        auto state=states.find(member->line.get());
        if(state==states.end())
        {
            const auto began=trace?juce::Time::getMillisecondCounterHiRes():0.;
            auto built=false;
            auto index=nativeSharedWarpDetail::lineIndexCache().get(member->line,built);
            if(trace)
            {
                indexMs+=juce::Time::getMillisecondCounterHiRes()-began;++linesIndexed;
                if(built)++indexesBuilt;else ++indexHits;
                piecesIndexed+=member->line->pieces.size();pointsIndexed+=index->points;
            }
            LineState fresh;fresh.index=std::move(index);
            state=states.emplace(member->line.get(),std::move(fresh)).first;
        }
        const auto& index=*state->second.index;
        if(!index.anyNatural)continue;
        if(member->connectionPitchOnly||member->virtualSinglePitch||!member->connectionPitchWindows.empty())return false;
        if(!state->second.membersChecked)
        {
            if(!presentIdsReady)
            {
                presentIds.reserve(original.notes.size());
                for(const auto& other:original.notes)presentIds.push_back(other.id);
                std::sort(presentIds.begin(),presentIds.end(),
                    [](const juce::String& a,const juce::String& b){return a.compare(b)<0;});
                presentIdsReady=true;
            }
            state->second.membersPresent=nativeSharedWarpDetail::lineMembersArePresent(*member->line,lines,presentIds);
            state->second.membersChecked=true;
        }
        if(!state->second.membersPresent)return false;
        if(validateOnly)continue;
        const auto start=original.startSeconds+note.startSeconds;
        const auto own=ownPitchPoints(note);
        const auto from=start+std::min(0.0,own.empty()?0.0:own.front().timeSeconds);
        const auto to=start+std::max(note.durationSeconds,own.empty()?note.durationSeconds:own.back().timeSeconds);
        ++naturalNotes;
        const auto loopBegin=trace?juce::Time::getMillisecondCounterHiRes():0.;
        index.candidates(from,to,member->line->pieces.size(),candidates);
        if(trace)candidatesAsked+=candidates.size();
        std::vector<PitchCurveEditPoint> points;
        for(const auto pieceIndex:candidates)
        {
            if(!index.sliceable[pieceIndex])return false;
            const auto sliceBegin=trace?juce::Time::getMillisecondCounterHiRes():0.;
            if(!nativeSharedWarpDetail::appendActiveSlice(*member->line,pieceIndex,start,from,to,points,true))return false;
            if(trace){sliceMs+=juce::Time::getMillisecondCounterHiRes()-sliceBegin;++slices;}
        }
        if(trace)loopMs+=juce::Time::getMillisecondCounterHiRes()-loopBegin;
        if(points.empty())return false;
        output.emplace(note.id,std::move(points));
    }
    if(trace)nativeSharedWarpTrace("natural-warp mode=index notes="+juce::String(static_cast<int>(notes))
        +" naturalNotes="+juce::String(static_cast<int>(naturalNotes))
        +" lines="+juce::String(static_cast<int>(linesIndexed))
        +" built="+juce::String(static_cast<int>(indexesBuilt))
        +" reused="+juce::String(static_cast<int>(indexHits))
        +" pieces="+juce::String(static_cast<int>(piecesIndexed))
        +" points="+juce::String(static_cast<int>(pointsIndexed))
        +" candidates="+juce::String(static_cast<int>(candidatesAsked))
        +" slices="+juce::String(static_cast<int>(slices))
        +" index_ms="+juce::String(indexMs,3)
        +" slice_ms="+juce::String(sliceMs,3)
        +" loop_ms="+juce::String(loopMs,3)
        +" total_ms="+juce::String(juce::Time::getMillisecondCounterHiRes()-callBegin,3)
        +" digest="+nativeSharedWarpDigestText(output));
    return true;
}
}
