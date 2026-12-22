#pragma once
#include <set>
#include <map>
#include "NativeSourceTimeMap.h"
#include "ClipParts.h"
#include "NativeSharedEnvelope.h"
#include "SampleSettings.h"
#include "PronunciationTiming.h"
#include <optional>
#include <limits>

namespace hachi
{
inline std::vector<SourceTimePoint> nativeClipClock(const ClipData& clip)
{
    auto map = nativeAudioSourceTimeMap(clip);
    for (auto& point : map) point.targetSeconds += clip.audioStartSeconds;
    return map;
}

// Bind each split to its own source interval. Older splits copied the whole
// syllable's segment metadata into both halves; the shared audio clock is truth.
inline void bindNativeNoteSource(NoteData& note, const ClipData& clip,
                                 const std::vector<SourceTimePoint>* clock = nullptr)
{
    const auto localMap = clock ? std::vector<SourceTimePoint>{} : nativeClipClock(clip);
    const auto& map = clock ? *clock : localMap;
    const auto start = clip.sourceOffsetSeconds + nativeSourceTimeAt(map, note.startSeconds);
    const auto end = clip.sourceOffsetSeconds + nativeSourceTimeAt(map, note.startSeconds + note.durationSeconds);
    const auto oldStart = note.nativeSourceStartSeconds >= 0 ? note.nativeSourceStartSeconds : start;
    std::vector<NativeSegment> segments;
    for (auto segment : note.nativeSegments)
    {
        const auto first = std::max(start, oldStart + segment.sourceStartSeconds);
        const auto last = std::min(end, oldStart + segment.sourceEndSeconds);
        if (last <= first + 1.0e-9) continue;
        segment.sourceStartSeconds = first - start;
        segment.sourceEndSeconds = last - start;
        segment.alignmentSeconds = juce::jlimit(start, end, oldStart + segment.alignmentSeconds) - start;
        segments.push_back(std::move(segment));
    }
    note.nativeSourceStartSeconds = start;
    note.nativeSourceEndSeconds = end;
    note.nativeSegments = std::move(segments);
}

// Project the physical source ownership into the one pronunciation service.
// No source identity or import format participates in this interpretation.
inline SampleRegionSetting nativeNoteSourceTiming(const NoteData& note, const ClipData& clip,
                                                  const std::vector<SourceTimePoint>& clock)
{
    SampleRegionSetting row;
    row.name=note.label;row.pronunciationKind=note.pronunciationKind;row.simplifiedConsonant=note.simplifiedConsonant;
    row.vowelSplitsExplicit=note.vowelSplitsExplicit;
    row.regionStartSeconds=clip.sourceOffsetSeconds+nativeSourceTimeAt(clock,note.startSeconds);
    row.regionEndSeconds=clip.sourceOffsetSeconds+nativeSourceTimeAt(clock,note.startSeconds+note.durationSeconds);
    const auto base=note.nativeSourceStartSeconds>=0?note.nativeSourceStartSeconds:row.regionStartSeconds;
    const auto materialBase=note.materialSourceStartSeconds>=0?note.materialSourceStartSeconds:base;
    row.alignmentSeconds=row.regionStartSeconds;
    if(note.utauPreutteranceOverrideEnabled||std::abs(note.utauPreutteranceSeconds)>1.e-12)
        row.alignmentSeconds=materialBase+note.utauPreutteranceSeconds;
    else if(!note.nativeSegments.empty())
    {
        row.alignmentSeconds=std::numeric_limits<double>::infinity();
        for(const auto& segment:note.nativeSegments)
            row.alignmentSeconds=std::min(row.alignmentSeconds,base+segment.alignmentSeconds);
    }
    row.alignmentSeconds=juce::jlimit(row.regionStartSeconds,row.regionEndSeconds,row.alignmentSeconds);
    auto consonant=clip.sourceOffsetSeconds+nativeSourceTimeAt(clock,
        note.startSeconds+juce::jlimit(0.0,note.durationSeconds,note.consonantSeconds));
    for(auto segment:note.nativeSegments)
    {
        segment.sourceStartSeconds+=base;segment.sourceEndSeconds+=base;segment.alignmentSeconds+=base;
        segment.sourceStartSeconds=std::max(segment.sourceStartSeconds,row.regionStartSeconds);
        segment.sourceEndSeconds=std::min(segment.sourceEndSeconds,row.regionEndSeconds);
        if(segment.sourceEndSeconds>segment.sourceStartSeconds+1.e-9)row.segments.push_back(std::move(segment));
    }
    row.fixedDurationSeconds=juce::jlimit(0.0,std::max(0.0,row.regionEndSeconds-row.regionStartSeconds),consonant-row.regionStartSeconds);
    return row;
}

template <class ClockFor>
inline double nativeNotePreutteranceTarget(const NoteData& note, const ClipData& clip, const ClockFor& clockFor)
{
    if(!clip.parts.empty())
        for(const auto& part:clip.parts)if(part.id==note.clipPartId)
        {
            auto childNote=note;childNote.startSeconds-=part.startSeconds;
            return part.startSeconds+nativeNotePreutteranceTarget(childNote,part,clockFor);
        }
    const auto& clock = clockFor(clip);
    const auto row=nativeNoteSourceTiming(note,clip,clock);
    return nativeTargetTimeAt(clock,row.alignmentSeconds-clip.sourceOffsetSeconds);
}

inline double nativeNotePreutteranceTarget(const NoteData& note, const ClipData& clip)
{
    return nativeNotePreutteranceTarget(note, clip, nativeClipClock);
}

enum class NativeNoteTimeEdit { move, leftEdge, rightEdge, sharedBoundary };

struct NativeNoteMovePlan
{
    ClipData clip;
    double delta = 0;
    bool sharedTrimBoundary = false;
};

// Geometry is also used to constrain a gesture. A constraint query never needs
// owned copies of the notes, contours, gain envelopes or source waveforms.
struct NativeNoteTimeWarp
{
    struct Boundary
    {
        double time, weight;
        Boundary(double t, bool moves) : time(t), weight(moves ? 1.0 : 0.0) {}
        Boundary(double t, double w) : time(t), weight(w) {}
    };
    std::vector<Boundary> edges;
    double delta;
    double operator()(double time) const
    {
        const auto next = std::upper_bound(edges.begin(), edges.end(), time,
            [](double t, const auto& edge) { return t < edge.time; });
        if (next == edges.begin()) return time + edges.front().weight * delta;
        if (next == edges.end()) return time + edges.back().weight * delta;
        const auto& prev = *(next-1);
        const auto amount = (time-prev.time)/(next->time-prev.time);
        return time + delta * (prev.weight*(1-amount) + next->weight*amount);
    }
};

template<typename Selected>
inline NativeNoteTimeWarp nativeNoteTimeWarp(const ClipData& original, const std::vector<juce::String>& ids,
    double requested, NativeNoteTimeEdit edit, Selected selected,
    const std::vector<juce::Range<double>>* sourceWindows = nullptr)
{
    // An edge stretch changes only the edited note's length. Propagate the
    // boundary displacement outwards through touching notes so its neighbors
    // move rigidly instead of losing part of their recording.
    constexpr double edgeTolerance = 1.e-7;
    std::set<double> movingEdges;
    const auto edgeMoves = [&](double time)
    {
        const auto next = movingEdges.lower_bound(time);
        return (next != movingEdges.end() && std::abs(*next - time) < edgeTolerance)
            || (next != movingEdges.begin() && std::abs(*std::prev(next) - time) < edgeTolerance);
    };
    if (edit != NativeNoteTimeEdit::move)
    {
        std::vector<std::pair<double, double>> adjacent;
        std::vector<double> pending;
        for (const auto& note : original.notes)
        {
            const auto start = note.startSeconds, end = start + note.durationSeconds;
            if (selected(note))
            {
                const auto seed = edit == NativeNoteTimeEdit::leftEdge
                    || (edit == NativeNoteTimeEdit::sharedBoundary && note.id == ids[1]) ? start : end;
                if (movingEdges.insert(seed).second) pending.push_back(seed);
            }
            else if (edit != NativeNoteTimeEdit::sharedBoundary)
                adjacent.emplace_back(edit == NativeNoteTimeEdit::leftEdge ? end : start,
                                      edit == NativeNoteTimeEdit::leftEdge ? start : end);
        }
        std::sort(adjacent.begin(), adjacent.end());
        for (std::size_t i = 0; i < pending.size(); ++i)
        {
            const auto edge = pending[i];
            auto next = std::lower_bound(adjacent.begin(), adjacent.end(), edge - edgeTolerance,
                [](const auto& pair, double t) { return pair.first < t; });
            for (; next != adjacent.end() && next->first <= edge + edgeTolerance; ++next)
                if (std::abs(next->first - edge) < edgeTolerance && !edgeMoves(next->second))
                {
                    movingEdges.insert(next->second);
                    pending.push_back(next->second);
                }
        }
    }
    using Boundary = NativeNoteTimeWarp::Boundary;
    std::vector<Boundary> boundaries { {original.audioStartSeconds, false},
        {original.audioStartSeconds + original.audioLength(), false} };
    for (const auto& note : original.notes)
    {
        boundaries.push_back({note.startSeconds, selected(note) && edit != NativeNoteTimeEdit::rightEdge});
        boundaries.push_back({note.startSeconds + note.durationSeconds, selected(note) && edit != NativeNoteTimeEdit::leftEdge});
    }
    if (edit != NativeNoteTimeEdit::move)
        for (auto& boundary : boundaries) boundary.weight = edgeMoves(boundary.time);
    // Analysis normally leaves a short piece of original audio outside the
    // first/last note. Those outer margins travel with their nearest edge;
    // treating them as fixed neighbors locks the whole recording in place.
    const auto first = std::min_element(original.notes.begin(), original.notes.end(),
        [](const auto& a, const auto& b) { return a.startSeconds < b.startSeconds; });
    const auto last = std::max_element(original.notes.begin(), original.notes.end(),
        [](const auto& a, const auto& b)
        { return a.startSeconds + a.durationSeconds < b.startSeconds + b.durationSeconds; });
    if (original.audioStartSeconds <= first->startSeconds + 1.0e-7)
        boundaries[0].weight = edit == NativeNoteTimeEdit::move ? selected(*first) : edgeMoves(first->startSeconds);
    if (original.audioStartSeconds + original.audioLength() >= last->startSeconds + last->durationSeconds - 1.0e-7)
        boundaries[1].weight = edit == NativeNoteTimeEdit::move ? selected(*last)
            : edgeMoves(last->startSeconds + last->durationSeconds);
    std::stable_sort(boundaries.begin(), boundaries.end(),
        [](const auto& a, const auto& b) { return a.time < b.time; });
    std::vector<Boundary> edges;
    for (const auto& edge : boundaries)
        if (!edges.empty() && std::abs(edges.back().time - edge.time) < 1.0e-7)
            edges.back().weight = std::max(edges.back().weight, edge.weight);
        else edges.push_back(edge);
    double low = -std::numeric_limits<double>::infinity(), high = -low;
    for (const auto& edge : edges)
        if (edge.weight) low = std::max(low, -original.startSeconds - edge.time);
    for (std::size_t i = 1; i < edges.size(); ++i)
    {
        const auto slope = int(edges[i].weight) - int(edges[i-1].weight);
        if (slope == 0) continue;
        const auto length = edges[i].time - edges[i-1].time;
        // The 10 ms minimum protects real recording, not an empty interval
        // between linked sources. An empty gap may close completely.
        const auto begin=edges[i-1].time, end=edges[i].time;
        const auto overlaps=[&](double a,double b){return std::min(end,b)>std::max(begin,a)+1.e-9;};
        const auto hasAudio=sourceWindows
            ? std::any_of(sourceWindows->begin(),sourceWindows->end(),[&](const auto& w){return overlaps(w.getStart(),w.getEnd());})
            : overlaps(original.audioStartSeconds,original.audioStartSeconds+original.audioLength());
        const auto hasNote=!hasAudio && std::any_of(original.notes.begin(),original.notes.end(),[&](const auto& n)
            {return overlaps(n.startSeconds,n.startSeconds+n.durationSeconds);});
        const auto minimum = hasAudio||hasNote ? std::min(.01, length) : 0.0;
        if (slope > 0) low = std::max(low, minimum - length);
        if (slope < 0) high = std::min(high, length - minimum);
    }
    const auto delta = juce::jlimit(low, high, requested);
    return {std::move(edges), delta};
}

struct NativeSelectionScale
{
    double anchor, handleSpan, factor, delta;
    double map(double absoluteTime) const { return anchor + (absoluteTime - anchor) * factor; }
};

// Each selected endpoint receives its share of the dragged handle's displacement.
// A contiguous run of unselected notes travels rigidly with its shared source
// seam. Isolated neighbours stay at their original absolute times.
template<typename Selected>
inline NativeNoteTimeWarp nativeSelectionTimeWarp(const ClipData& clip, const NativeSelectionScale& scale,
                                                   double requested, Selected selected)
{
    using Edge = NativeNoteTimeWarp::Boundary;
    constexpr double tolerance = 1.e-8;
    std::vector<Edge> moving, edges;
    std::vector<juce::Range<double>> fixed;
    std::vector<juce::Range<double>> chosen;
    for (const auto& note : clip.notes)
    {
        const auto start = note.startSeconds, end = start + note.durationSeconds;
        if (!selected(note)) { fixed.emplace_back(start, end); continue; }
        chosen.emplace_back(start, end);
        for (auto time : { start, end })
            moving.emplace_back(time, (clip.startSeconds + time - scale.anchor) / scale.handleSpan);
    }
    const auto byTime = [](const Edge& a, const Edge& b) { return a.time < b.time; };
    const auto byStart = [](const auto& a, const auto& b) { return a.getStart() < b.getStart(); };
    std::sort(moving.begin(), moving.end(), byTime);
    std::sort(chosen.begin(), chosen.end(), byStart);
    std::sort(fixed.begin(), fixed.end(), byStart);
    edges = moving;
    for (std::size_t i = 0, j = 0; i < fixed.size();)
    {
        const auto start = fixed[i].getStart();
        auto end = fixed[i++].getEnd();
        while (i < fixed.size() && fixed[i].getStart() <= end + tolerance)
            end = std::max(end, fixed[i++].getEnd());
        while (j < chosen.size() && chosen[j].getEnd() <= start + tolerance) ++j;
        if (j < chosen.size() && chosen[j].getStart() < end - tolerance)
            requested = 0; // independently overlapping notes on a single source clock
        double weight = 0;
        for (auto t : {start, end})
        {
            auto next = std::lower_bound(moving.begin(), moving.end(), t - tolerance,
                [](const Edge& edge, double v) { return edge.time < v; });
            if (next != moving.end() && std::abs(next->time - t) <= tolerance) weight = next->weight;
        }
        edges.emplace_back(start, weight);
        edges.emplace_back(end, weight);
    }
    std::sort(edges.begin(), edges.end(), byTime);
    std::size_t count = 0;
    for (const auto edge : edges)
    {
        if (count && std::abs(edge.time - edges[count-1].time) < tolerance)
        {
            if (std::abs(edge.weight - edges[count-1].weight) * scale.handleSpan > tolerance)
                requested = 0; // two different displacements demanded at one source sample
        }
        else edges[count++] = edge;
    }
    edges.erase(edges.begin() + count, edges.end());
    if (edges.empty()) return {{}, 0};
    auto low = -std::numeric_limits<double>::infinity(), high = -low;
    if (edges.front().weight > 0)
        low = std::max(low, -clip.startSeconds / edges.front().weight);
    for (std::size_t i = 1; i < edges.size(); ++i)
    {
        const auto distance = edges[i].time - edges[i-1].time;
        const auto slope = edges[i].weight - edges[i-1].weight;
        if (std::abs(slope * scale.handleSpan - distance) < tolerance)
            continue; // the group-wide minimum note duration already protects this affine span
        const auto available = distance - std::min(distance, 1.e-6);
        if (slope > 0) low = std::max(low, -available / slope);
        if (slope < 0) high = std::min(high, -available / slope);
    }
    return {std::move(edges), juce::jlimit(low, high, requested)};
}

template<class Warp>
inline void scaleNativeClipFades(ClipData& result, const ClipData& original, const Warp& warp)
{
    const auto end = original.durationSeconds;
    result.fadeInSeconds = warp(original.fadeInSeconds) - warp(0);
    result.fadeOutSeconds = warp(end) - warp(end - original.fadeOutSeconds);
    result.crossfadeInSeconds = warp(original.crossfadeInSeconds) - warp(0);
    result.crossfadeOutSeconds = warp(end) - warp(end - original.crossfadeOutSeconds);
}

// Restore 0.25's proportional audio-clock warp and rigid neighbour ripple.
// Native timeline stretching is not phoneme-duration prediction: consonant-only
// and unannotated material must remain stretchable too.
inline std::optional<NativeNoteMovePlan> planNativeNoteMove(
    const ClipData& original, const std::vector<juce::String>& ids,
    double requested, float pitch, NativeNoteTimeEdit edit = NativeNoteTimeEdit::move,
    const std::vector<juce::Range<double>>* sourceWindows = nullptr, const NativeSelectionScale* scale = nullptr)
{
    if (!std::isfinite(requested) || !std::isfinite(pitch)) return {};
    if (edit == NativeNoteTimeEdit::sharedBoundary && ids.size() != 2) return {};
    const auto selected = [&](const NoteData& note)
    {
        // Group scaling supplies its sorted selection once for all source children.
        return scale ? std::binary_search(ids.begin(), ids.end(), note.id)
                     : std::find(ids.begin(), ids.end(), note.id) != ids.end();
    };
    if (std::none_of(original.notes.begin(), original.notes.end(), selected)) return {};
    const auto transpose = [pitch](NoteData& note)
    {
        note.midiNote = juce::jlimit(0.f, 127.f, note.midiNote + pitch);
        for (auto& point : note.pitchControlPoints)
            point.targetMidi = juce::jlimit(0.f, 127.f, point.targetMidi + pitch);
    };
    if (std::abs(requested) < 1.e-9)
    {
        auto result = original;
        if (std::abs(pitch) >= 1.e-6f)
            for (auto& note : result.notes) if (selected(note)) transpose(note);
        return NativeNoteMovePlan {std::move(result), 0};
    }
    if (!original.parts.empty() && original.nativeAudioLinked)
    {
        // An identity clock describes the common editor time axis. Its warped
        // result maps NEW time back to OLD time, independently of source files.
        auto proxy=original;proxy.parts.clear();proxy.nativeAudioLinked=false;
        proxy.audioStartSeconds=0;proxy.audioDurationSeconds=-1;
        proxy.sourceOffsetSeconds=0;proxy.sourceDurationSeconds=proxy.durationSeconds;
        proxy.sourceTimeMap={{0,0},{proxy.durationSeconds,proxy.durationSeconds}};
        std::vector<juce::Range<double>> windows;
        for(const auto& part:original.parts)
            windows.emplace_back(part.startSeconds+part.audioStartSeconds,
                part.startSeconds+part.audioStartSeconds+part.audioLength());
        auto plan=planNativeNoteMove(proxy,ids,requested,pitch,edit,&windows,scale);if(!plan)return {};
        const auto commonClock=plan->clip.sourceTimeMap;
        const auto warp=[&](double t){return nativeTargetTimeAt(commonClock,t);};
        auto result=std::move(plan->clip);result.nativeAudioLinked=true;
        result.sourceOffsetSeconds=original.sourceOffsetSeconds;result.sourceDurationSeconds=original.sourceDurationSeconds;
        result.sourceTimeMap=original.sourceTimeMap;result.parts=original.parts;
        for(auto& part:result.parts)
        {
            const auto old=std::find_if(original.parts.begin(),original.parts.end(),[&](const auto& p){return p.id==part.id;});
            auto source=*old;
            // The proxy warps notes in place, without reordering them. Keep
            // the original local order to bind each source exactly once.
            auto localIndex = source.notes.size();
            for (const auto& note : original.notes) if (note.clipPartId == part.id)
            {
                source.notes.push_back(note);
                source.notes.back().startSeconds -= old->startSeconds;
            }
            const auto clock=nativeClipClock(source);const auto offset=old->startSeconds;
            const auto newStart=warp(offset);
            part.startSeconds=newStart;part.durationSeconds=warp(offset+old->durationSeconds)-newStart;
            part.audioStartSeconds=warp(offset+old->audioStartSeconds)-newStart;
            part.audioDurationSeconds=warp(offset+old->audioStartSeconds+old->audioLength())-newStart-part.audioStartSeconds;
            if (scale) scaleNativeClipFades(part, *old, [&](double t) { return warp(offset + t); });
            if (scale && old->sourceDurationSeconds <= 1.e-9) part.sourceDurationSeconds = old->audioLength();
            auto anchors=clock;
            // Include every common warp breakpoint inside this child's audio.
            for(const auto& point:commonClock)
                if(point.sourceSeconds>offset+old->audioStartSeconds && point.sourceSeconds<offset+old->audioStartSeconds+old->audioLength())
                    anchors.push_back({point.sourceSeconds-offset,nativeSourceTimeAt(clock,point.sourceSeconds-offset)});
            std::stable_sort(anchors.begin(),anchors.end(),[](const auto& a,const auto& b){return a.targetSeconds<b.targetSeconds;});
            part.sourceTimeMap.clear();
            part.nativeTrimClock=old->nativeTrimClock;
            for(auto& point:part.nativeTrimClock)
            {
                auto right=std::upper_bound(commonClock.begin(),commonClock.end(),offset+point.targetSeconds,
                    [](double t,const auto& p){return t<p.sourceSeconds;});
                if(right==commonClock.begin())++right;if(right==commonClock.end())--right;
                const auto& a=*std::prev(right);const auto& b=*right;
                const auto span=b.sourceSeconds-a.sourceSeconds;
                point.targetSeconds=a.targetSeconds+(b.targetSeconds-a.targetSeconds)
                    *(offset+point.targetSeconds-a.sourceSeconds)/std::max(1.e-12,span)-newStart;
            }
            for(auto point:anchors)
            {
                point.targetSeconds=warp(offset+point.targetSeconds)-newStart;
                if(part.sourceTimeMap.empty()||point.targetSeconds>part.sourceTimeMap.back().targetSeconds+1.e-7)
                    part.sourceTimeMap.push_back(point);
            }
            const auto gains=[&](auto& curve){for(auto& point:curve)point.timeSeconds=warp(offset+point.timeSeconds)-newStart;};
            gains(part.gainEnvelope);for(auto& layer:part.inheritedGainEnvelopes)gains(layer);
            for (auto& note : result.notes) if (note.clipPartId == part.id)
            {
                auto& originalNote = source.notes[localIndex++];
                jassert(originalNote.id == note.id);
                if (scale && !selected(note)) continue;
                bindNativeNoteSource(originalNote,source,&clock);
                note.nativeSourceStartSeconds=originalNote.nativeSourceStartSeconds;
                note.nativeSourceEndSeconds=originalNote.nativeSourceEndSeconds;note.nativeSegments=std::move(originalNote.nativeSegments);
            }
        }
        return NativeNoteMovePlan{std::move(result),plan->delta};
    }
    // Merged regions keep independent recordings and clocks. Edit each owned
    // source child, then put its notes back into the flat parent editor.
    if (!original.parts.empty())
    {
        auto result = original;
        std::vector<NativeNoteMovePlan> plans;
        double delta = requested;
        const auto children = expandedClipParts(original);
        if (!scale) // a selection scale has already been constrained across every physical source
            for (const auto& child : children)
                if (auto plan = planNativeNoteMove(child, ids, delta, pitch, edit))
                    delta = requested < 0 ? std::max(delta, plan->delta) : std::min(delta, plan->delta);
        double start = original.startSeconds, end = original.startSeconds + original.durationSeconds;
        double oldFirst = std::numeric_limits<double>::infinity(), oldLast = -oldFirst;
        double newFirst = oldFirst, newLast = oldLast;
        for (const auto& child : children)
        {
            auto first = child.startSeconds, last = first + child.durationSeconds;
            oldFirst = std::min(oldFirst, first); oldLast = std::max(oldLast, last);
            if (auto plan = planNativeNoteMove(child, ids, delta, pitch, edit, nullptr, scale))
            {
                if (scale && std::abs(plan->delta - delta) > 1.e-7) return {};
                first = plan->clip.startSeconds; last = first + plan->clip.durationSeconds;
                start = std::min(start, first); end = std::max(end, last);
                plans.push_back(std::move(*plan));
            }
            newFirst = std::min(newFirst, first); newLast = std::max(newLast, last);
        }
        if (scale)
        {
            // Keep the parent's padding around the edited children, even when
            // its entire audible range contracts or moves on the global clock.
            start = std::max(0.0, newFirst - std::max(0.0, oldFirst - original.startSeconds));
            end = newLast + std::max(0.0, original.startSeconds + original.durationSeconds - oldLast);
        }
        const auto shift = original.startSeconds - start;
        result.startSeconds = start; result.durationSeconds = end - start;
        for (auto& note : result.notes) note.startSeconds += shift;
        for (auto& part : result.parts) part.startSeconds += shift;
        if (scale && std::all_of(original.notes.begin(), original.notes.end(), selected))
        {
            const auto parentWarp = nativeSelectionTimeWarp(original, *scale, delta, selected);
            const auto retime = [&](auto& curve)
            { for (auto& point : curve) point.timeSeconds = parentWarp(point.timeSeconds) + shift; };
            retime(result.gainEnvelope);
            for (auto& layer : result.inheritedGainEnvelopes) retime(layer);
            scaleNativeClipFades(result, original, parentWarp);
        }
        else shiftClipGainEnvelopes(result, shift);
        for (auto& plan : plans)
        {
            const auto part = std::find_if(result.parts.begin(), result.parts.end(),
                [&](const auto& child) { return original.id + ":" + child.id == plan.clip.id; });
            if (part == result.parts.end()) return {};
            const auto id = part->id;
            const auto offset = plan.clip.startSeconds - start;
            for (auto note : plan.clip.notes)
            {
                note.startSeconds += offset;
                const auto target = std::find_if(result.notes.begin(), result.notes.end(),
                    [&](const auto& value) { return value.id == note.id; });
                if (target != result.notes.end()) *target = std::move(note);
            }
            plan.clip.id = id; plan.clip.startSeconds = offset; plan.clip.notes.clear();
            // Parent gain layers are inherited during expansion, not stored
            // a second time in the source child.
            if (scale) plan.clip.inheritedGainEnvelopes.resize(part->inheritedGainEnvelopes.size());
            else plan.clip.inheritedGainEnvelopes = part->inheritedGainEnvelopes;
            plan.clip.gain = part->gain; plan.clip.muted = part->muted;
            if (!scale || part->fadeInSeconds == 0) plan.clip.fadeInSeconds = part->fadeInSeconds;
            if (!scale || part->fadeOutSeconds == 0) plan.clip.fadeOutSeconds = part->fadeOutSeconds;
            *part = std::move(plan.clip);
        }
        return NativeNoteMovePlan { std::move(result), delta };
    }

    const auto warp = scale ? nativeSelectionTimeWarp(original, *scale, requested, selected)
                            : nativeNoteTimeWarp(original, ids, requested, edit, selected, sourceWindows);
    const auto& edges = warp.edges;
    const auto delta = warp.delta;
    auto result = original;
    const auto audioStart = warp(original.audioStartSeconds);
    const auto audioEnd = warp(original.audioStartSeconds + original.audioLength());
    const auto rigid = std::all_of(edges.begin(), edges.end(), [](const auto& edge) { return edge.weight; });
    const auto origin = scale ? warp(0) : rigid ? delta : std::min(0.0, audioStart);
    result.startSeconds += origin;
    result.audioStartSeconds = audioStart - origin;
    result.audioDurationSeconds = audioEnd - audioStart;
    result.durationSeconds = std::max(.01, warp(original.durationSeconds) - origin);
    if (scale)
        scaleNativeClipFades(result, original, warp);
    if (scale && original.sourceDurationSeconds <= 1.e-9)
        result.sourceDurationSeconds = original.audioLength();
    const auto clock = nativeClipClock(original);
    auto map = clock;
    for (const auto& edge : edges)
        if (edge.time >= original.audioStartSeconds - 1.0e-7
            && edge.time <= original.audioStartSeconds + original.audioLength() + 1.0e-7)
            map.push_back({edge.time, nativeSourceTimeAt(clock, edge.time)});
    std::stable_sort(map.begin(), map.end(), [](const auto& a, const auto& b) { return a.targetSeconds < b.targetSeconds; });
    result.sourceTimeMap.clear();
    for (auto point : map)
    {
        point.targetSeconds = warp(point.targetSeconds) - origin;
        // The linked-source proxy is an old-to-new editor warp, never rendered.
        // Keep both sides of a closed gap at the same new time so its inverse
        // does not stretch the next source across the vanished gap.
        if (sourceWindows || result.sourceTimeMap.empty() || point.targetSeconds > result.sourceTimeMap.back().targetSeconds + 1.0e-7)
            result.sourceTimeMap.push_back(point);
    }
    const bool uniformNotes = scale && std::all_of(original.notes.begin(), original.notes.end(), selected);
    NativeSharedEnvelopes sharedEnvelopes;
    const auto commonBase = original.notes.front().amplitudeEnvelopeBasePercent;
    if (!uniformNotes && std::any_of(original.notes.begin(), original.notes.end(), [commonBase](const NoteData& note)
        { return !note.amplitudeEnvelope.empty() || note.amplitudeEnvelopeBasePercent != commonBase; }))
    {
        TrackData envelopeTrack;
        envelopeTrack.pitchAlgorithm = PitchAlgorithm::world;
        envelopeTrack.clips.push_back(original);
        sharedEnvelopes = nativeSharedEnvelopes(envelopeTrack);
    }
    for (auto& note : result.notes)
    {
        if (scale && !selected(note))
        {
            note.startSeconds = warp(note.startSeconds) - origin;
            continue; // fixed or rigidly translated with its shared source seam
        }
        // Fragment endpoints may only be storage cuts in one shared fade.
        // Materialize what was actually heard before warping the local slice.
        const auto shared=sharedEnvelopes.find(note.id);
        const auto defaultLevel=scaledEnvelopeGainDb(0,note.amplitudeEnvelopeBasePercent/100.0);
        if(shared!=sharedEnvelopes.end() && (!note.amplitudeEnvelope.empty()
            ||std::any_of(shared->second.points->begin(),shared->second.points->end(),
                [&](const auto& p){return std::abs(p.gainDb-defaultLevel)>1.e-6;})))
            materializeNativeSharedEnvelope(note,sharedEnvelopes);
        bindNativeNoteSource(note, original, &clock);
        const auto start = warp(note.startSeconds);
        const auto duration = warp(note.startSeconds + note.durationSeconds) - start;
        const auto ratio = duration / note.durationSeconds;
        // Shared pitch/envelope handles can live outside this fragment. They
        // follow the recording's common clock, not this note's length ratio:
        // a handle in a rigidly moving neighbour must not be stretched twice.
        const auto local = [&](double t) { return uniformNotes ? t * ratio : warp(note.startSeconds + t) - start; };
        for (auto& point : note.contour) point.timeSeconds = local(point.timeSeconds);
        for (auto& point : note.pitchControlPoints) point.timeSeconds = local(point.timeSeconds);
        for (auto& point : note.diffSingerPitchReference) point.timeSeconds = local(point.timeSeconds);
        for (auto& point : note.diffSingerPitchOffset) point.timeSeconds = local(point.timeSeconds);
        for (auto& curve : note.utauFlagCurves) for (auto& point : curve.points) point.timeSeconds = local(point.timeSeconds);
        // A linear envelope may cross a change in warp slope without having a
        // handle there. Split that run before warping, retaining its level on
        // both sides instead of spreading the fade across the wrong material.
        const auto envelope = note.amplitudeEnvelope;
        if (!uniformNotes && envelope.size() > 1 && edges.size() > 2)
        {
            const auto first = std::lower_bound(edges.begin() + 1, edges.end() - 1,
                note.startSeconds + envelope.front().timeSeconds - 1.e-7,
                [](const auto& edge, double t) { return edge.time < t; });
            for (auto edge = first; edge != edges.end()-1
                 && edge->time <= note.startSeconds + envelope.back().timeSeconds + 1.e-7; ++edge)
            {
                const auto i = static_cast<std::size_t>(edge - edges.begin());
                const auto slope = [&](std::size_t a,std::size_t b)
                { return (warp(edges[b].time)-warp(edges[a].time))/(edges[b].time-edges[a].time); };
                if(std::abs(slope(i-1,i)-slope(i,i+1))<1.e-9)continue;
                const auto t=edges[i].time-note.startSeconds;
                const auto right=std::upper_bound(envelope.begin(),envelope.end(),t,
                    [](double time,const auto& p){return time<p.timeSeconds;});
                const auto existing=std::find_if(note.amplitudeEnvelope.begin(),note.amplitudeEnvelope.end(),
                    [&](const auto& p){return std::abs(p.timeSeconds-t)<1.e-7;});
                if(existing!=note.amplitudeEnvelope.end()){existing->nativeSeamAnchor=true;continue;}
                if(right==envelope.begin()||right==envelope.end())continue;
                note.amplitudeEnvelope.push_back({t,nativeEnvelopeDbAt(envelope,t),std::prev(right)->linearToNext,true});
            }
        }
        std::stable_sort(note.amplitudeEnvelope.begin(),note.amplitudeEnvelope.end(),
            [](const auto& a,const auto& b){return a.timeSeconds<b.timeSeconds;});
        for (auto& point : note.amplitudeEnvelope) point.timeSeconds = local(point.timeSeconds);
        for (auto& marker : note.sibilantMarkers) marker = local(marker);
        note.vibratoReferenceDurationSeconds *= ratio;
        note.vibratoTimeOffsetSeconds *= ratio;
        note.consonantSeconds *= ratio;
        note.startSeconds = start - origin; note.durationSeconds = duration;
        if (!scale && selected(note)) transpose(note);
        result.durationSeconds = std::max(result.durationSeconds, note.startSeconds + note.durationSeconds);
    }
    const auto gainTime = [&](auto& points) { for (auto& point : points) point.timeSeconds = warp(point.timeSeconds) - origin; };
    for(auto& point:result.nativeTrimClock)point.targetSeconds=warp(point.targetSeconds)-origin;
    gainTime(result.gainEnvelope);
    for (auto& layer : result.inheritedGainEnvelopes) gainTime(layer);
    return NativeNoteMovePlan { std::move(result), delta };
}

// Local to one preview or commit. A compound clip needs its full source
// warp to resolve limits and collisions. Reuse that exact plan only while
// the requested delta is unchanged, before making any edits to the track.
struct NativeMovePass
{
    const std::vector<juce::String>& ids;
    const NativeNoteTimeEdit edit;
    NativeMovePass(const std::vector<juce::String>& selected, NativeNoteTimeEdit mode)
        : ids(selected), edit(mode) {}

    const std::optional<NativeNoteMovePlan>& partPlan(const ClipData& clip, double requested)
    {
        auto& entry = parts[&clip];
        if (entry.request != requested)
        {
            entry.request = requested;
            entry.plan = planNativeNoteMove(clip, ids, requested, 0, edit);
        }
        return entry.plan;
    }

    std::optional<double> limit(const ClipData& clip, double requested)
    {
        const auto selected = [&](const NoteData& note)
            { return std::find(ids.begin(), ids.end(), note.id) != ids.end(); };
        if (!std::isfinite(requested) || (edit == NativeNoteTimeEdit::sharedBoundary && ids.size() != 2)
            || std::none_of(clip.notes.begin(), clip.notes.end(), selected)) return {};
        if (std::abs(requested) < 1.e-9) return 0.0;
        if (clip.parts.empty()) return nativeNoteTimeWarp(clip, ids, requested, edit, selected).delta;
        if (const auto& plan = partPlan(clip, requested)) return plan->delta;
        return {};
    }

    std::optional<NativeNoteMovePlan> finish(const ClipData& clip, double delta, float pitch)
    {
        if (pitch == 0 && !clip.parts.empty())
        {
            auto entry = parts.extract(&clip);
            if (!entry.empty() && entry.mapped().request == delta)
                return std::move(entry.mapped().plan);
        }
        return planNativeNoteMove(clip, ids, delta, pitch, edit);
    }

private:
    struct Entry
    {
        double request = std::numeric_limits<double>::quiet_NaN();
        std::optional<NativeNoteMovePlan> plan;
    };
    std::map<const ClipData*, Entry> parts;
};

struct NativeBoundaryStretchPlan
{
    std::vector<NativeNoteMovePlan> clips;
    double delta = 0;
};

std::optional<NativeSelectionScale> nativeSelectionScale(const TrackData&, const std::vector<juce::String>& ids,
                                                          const juce::String& draggedId, double deltaSeconds);
std::optional<NativeBoundaryStretchPlan> planNativeSelectionScale(const TrackData&, const std::vector<juce::String>& ids,
                                                                   const juce::String& draggedId, double deltaSeconds);

// The pair owns one moving seam. All other breakpoints stay fixed; reuse the
// normal source-clock/curve warp so GUI preview and audio commit agree.
inline std::optional<double> nativeBoundaryStretchDelta(
    const TrackData& track, const juce::String& leftId, const juce::String& rightId, double requested)
{
    if (!trackShowsAllNativeRegions(track) || leftId == rightId || !std::isfinite(requested)) return {};
    const NoteData* left=nullptr;const NoteData* right=nullptr;
    double start=0,seam=0,rightStart=0,end=0;int found=0;
    for(const auto& c:track.clips)for(const auto& n:c.notes)
    {
        if(n.id==leftId){left=&n;start=c.startSeconds+n.startSeconds;seam=start+n.durationSeconds;++found;}
        if(n.id==rightId){right=&n;rightStart=c.startSeconds+n.startSeconds;end=rightStart+n.durationSeconds;++found;}
    }
    if(found!=2||!left||!right||std::abs(seam-rightStart)>1.e-7||end<=seam||seam<=start)return {};
    // A shared source clock must not stretch an unselected overlapping voice.
    for(const auto& c:track.clips)for(const auto& n:c.notes)if(n.id!=leftId&&n.id!=rightId)
        if(std::min(end,c.startSeconds+n.startSeconds+n.durationSeconds)
            >std::max(start,c.startSeconds+n.startSeconds)+1.e-7)return {};
    const std::vector<juce::String> ids{leftId,rightId};
    auto delta=juce::jlimit(-left->durationSeconds+std::min(.01,left->durationSeconds),
        right->durationSeconds-std::min(.01,right->durationSeconds),requested);
    NativeMovePass pass(ids, NativeNoteTimeEdit::sharedBoundary);
    for(const auto& c:track.clips)
        if(const auto limit=pass.limit(c,delta))
            delta=delta<0?std::max(delta,*limit):std::min(delta,*limit);
    return delta;
}

inline std::optional<NativeBoundaryStretchPlan> planNativeBoundaryStretch(
    const TrackData& track, const juce::String& leftId, const juce::String& rightId, double requested)
{
    const auto limit = nativeBoundaryStretchDelta(track, leftId, rightId, requested);
    if (!limit) return {};
    const auto delta = *limit;
    const std::vector<juce::String> ids { leftId, rightId };
    NativeBoundaryStretchPlan result;result.delta=delta;
    for(const auto& c:track.clips)
        if(auto plan=planNativeNoteMove(c,ids,delta,0,NativeNoteTimeEdit::sharedBoundary))
        {
            if(std::abs(plan->delta-delta)>1.e-7)return {};
            result.clips.push_back(std::move(*plan));
        }
    return result;
}
}
