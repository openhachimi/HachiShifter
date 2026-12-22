#pragma once
#include "ProjectModel.h"
#include "backend/UtauRenderer.h"
#include <map>
#include <memory>

namespace hachi
{
// Immutable authored geometry: anchors first, then the connecting line.
struct UtauPointCurve
{
    std::vector<PitchCurveEditPoint> points;
    std::vector<std::vector<PitchCurveEditPoint>> segments;
    // Automatic handles left after removing the part covered by real controls.
    std::map<juce::String, std::pair<double,double>> implicitSpans;
    float midiAt(double time) const
    {
        const auto right=std::upper_bound(points.begin(),points.end(),time,[](double t,const auto& p){return t<p.timeSeconds;});
        if(right==points.begin())return points.front().targetMidi;
        if(right==points.end())return points.back().targetMidi;
        return evaluatePitchCurve(segments[static_cast<size_t>(right-points.begin()-1)],time);
    }
    void prepare()
    {
        std::stable_sort(points.begin(),points.end(),[](const auto& a,const auto& b){return a.timeSeconds<b.timeSeconds;});
        // Existing monotone interpolation only needs the two adjacent secants.
        for(size_t i=0;i+1<points.size();++i)
            segments.emplace_back(points.begin()+(i?i-1:0),points.begin()+std::min(points.size(),i+3));
    }
};

// UST imports disable automatic transitions, even after the user has
// redrawn the line. Baseline PBS/PBW fields alone do not imply a Mode 2 bend.
inline bool hasEditedUtauCurve(const NoteData& n)
{
    return !n.pitchControlPoints.empty() && (n.pitchSupportAuthored
        || (n.ustSourceSection.isEmpty() && n.ustBaseline.isEmpty())
        || std::any_of(n.contour.begin(), n.contour.end(),
                       [](const auto& point) { return point.hasManualTarget; }));
}

// Sort once for both the point curve and the automatic transitions. An attack
// junction participates only in pitch planning, never in the set of voices.
struct UtauPitchEntry
{
    double start;
    const NoteData* note;
    bool attackOnly = false;
    bool edited = false;
};

struct UtauPitchPlan
{
    std::vector<UtauPitchEntry> timeline;
    std::vector<std::unique_ptr<NoteData>> attacks;

    UtauPitchPlan(const TrackData& track, bool utau)
    {
        for (const auto& clip : track.clips)
            for (const auto& note : clip.notes)
            {
                const auto start = clip.startSeconds + note.startSeconds;
                if (utau && note.utauPitchAttackOffset && note.durationSeconds > 1.e-9)
                {
                    // Retain the original two short transitions at the same beat.
                    // There is no recording, envelope or render request for this junction.
                    auto& attack = *attacks.emplace_back(std::make_unique<NoteData>());
                    attack.durationSeconds = 0.;
                    attack.midiNote = note.midiNote + *note.utauPitchAttackOffset;
                    attack.label = note.label;
                    attack.contour = {{0., 0.f, 0.f, true}, {0., 0.f, 0.f, true}};
                    timeline.push_back({start, &attack, true});
                }
                timeline.push_back({start, &note, false, utau && hasEditedUtauCurve(note)});
            }
        std::stable_sort(timeline.begin(), timeline.end(), [](const auto& a, const auto& b)
        {
            if (std::abs(a.start - b.start) > 1.e-9) return a.start < b.start;
            return a.start + a.note->durationSeconds < b.start + b.note->durationSeconds;
        });
    }
};

inline void trimImplicitUtauPoints(std::vector<PitchCurveEditPoint>& points, double from, double to)
{
    if (from >= to) { points.clear(); return; }
    if (points.size() < 2) return;
    // Keep interior contour detail only outside authored bends.
    const auto head = points.front(), tail = points.back();
    std::erase_if(points, [&](const auto& p){return p.timeSeconds <= from || p.timeSeconds >= to;});
    points.insert(points.begin(),head);
    points.front().timeSeconds = from;
    points.front().shape = PitchCurveShape::natural;
    points.push_back(tail);
    points.back().timeSeconds = to;
}

using UtauPointLines = std::map<const NoteData*,std::shared_ptr<const UtauPointCurve>>;

inline UtauPointLines utauPointCurves(const std::vector<UtauPitchEntry>& entries)
{
    const auto touching=[](const UtauPitchEntry& a,const UtauPitchEntry& b)
    {
        if (a.note->nativeUnpitched || b.note->nativeUnpitched
            || a.note->label.trim().isEmpty() || b.note->label.trim().isEmpty()
            || backend::isRestLyric(a.note->label) || backend::isRestLyric(b.note->label)
            || std::abs(a.start + a.note->durationSeconds - b.start) >= .002) return false;
        return true;
    };
    // A hand-drawn tail may span several untouched notes. Their generated
    // endpoints must never change the line between the user's handles.
    std::vector<bool> join(entries.size(), false);
    double end = -std::numeric_limits<double>::infinity();
    for (size_t i = 1; i < entries.size(); ++i)
    {
        const auto& a = entries[i - 1];
        const auto& b = entries[i];
        if (!touching(a,b)) { end = -std::numeric_limits<double>::infinity(); continue; }
        if (!a.note->pitchControlPoints.empty())
            end = a.edited ? a.start + a.note->pitchControlPoints.back().timeSeconds
                           : -std::numeric_limits<double>::infinity();
        // Moving just the last handle leaves a span to the next visible
        // head. Imported notes need not be clicked to make that head real.
        const auto head = b.start + (b.note->pitchControlPoints.empty() ? 0.
                                   : b.note->pitchControlPoints.front().timeSeconds);
        join[i] = (a.edited && end < head - 1.e-9)
               || ((a.edited || a.note->utauAutoPitchTransition)
                   && (b.edited || b.note->utauAutoPitchTransition))
               || (b.note->pitchControlPoints.empty() && end >= b.start - 1.e-9)
               || (b.edited && a.note->pitchControlPoints.empty()
                   && b.note->pitchControlPoints.front().timeSeconds <= 1.e-9);
    }
    const auto inset=[](double a,double b){return std::max(.002,std::min({.020,std::max(.01,a)*.2,std::max(.01,b)*.2}));};
    UtauPointLines result;
    for(size_t first=0;first<entries.size();)
    {
        auto last=first+1;while(last<entries.size()&&join[last])++last;
        const auto authored=std::any_of(entries.begin()+first,entries.begin()+last,[](const auto& e){return !e.note->pitchControlPoints.empty();});
        if(last-first>1&&authored)
        {
            auto line=std::make_shared<UtauPointCurve>();
            auto coveredUntil = -std::numeric_limits<double>::infinity();
            for(auto i=first;i<last;++i)
            {
                const auto& e=entries[i];auto points=ownPitchPoints(*e.note);
                if (!e.note->pitchControlPoints.empty())
                    coveredUntil = e.start + points.back().timeSeconds;
                else if (points.size() >= 2)
                {
                    double from = 0, to = e.note->durationSeconds;
                    if (i > first)
                    {
                        const auto& prev = entries[i-1];
                        // A non-automatic boundary already has its head at
                        // zero. Preserve that time and the full onset contour
                        // when the edited tail has left room for the bend.
                        const bool automatic = prev.note->utauAutoPitchTransition && e.note->utauAutoPitchTransition;
                        if (!prev.edited || automatic || coveredUntil >= e.start - 1.e-9)
                            from = std::max(0., coveredUntil - e.start)
                                 + inset(prev.note->durationSeconds, e.note->durationSeconds);
                    }
                    if (i + 1 < last)
                    {
                        const auto& next = entries[i + 1];
                        if (!next.note->pitchControlPoints.empty())
                            to = std::min(to, next.start - e.start + next.note->pitchControlPoints.front().timeSeconds);
                        to -= inset(e.note->durationSeconds, next.note->durationSeconds);
                    }
                    line->implicitSpans[e.note->id] = {from, to};
                    trimImplicitUtauPoints(points, from, to);
                }
                for(auto p:points){p.timeSeconds+=e.start;line->points.push_back(p);}
                result[e.note]=line;
            }
            line->prepare();
        }
        first=last;
    }
    return result;
}

// A hand-drawn attack can join a vowel that still uses automatic handles.
// Capture only its exposed span, without adding points from adjacent notes.
inline void mergeUtauPitch(const TrackData& track, const NoteData& prefix, NoteData& body)
{
    if (!prefix.pitchControlPoints.empty())
    {
        auto& points = body.pitchControlPoints;
        if (points.empty())
        {
            const UtauPitchPlan plan(track, true);
            const auto lines = utauPointCurves(plan.timeline);
            if (const auto it = lines.find(&body); it != lines.end())
            {
                const auto& spans = it->second->implicitSpans;
                if (const auto span = spans.find(body.id); span != spans.end())
                {
                    points = ownPitchPoints(body);
                    trimImplicitUtauPoints(points, span->second.first, span->second.second);
                }
            }
        }
        // Retain equal-time bends and Bezier handles. The two placeholder
        // samples in a default consonant contour are never pitch controls.
        points.insert(points.begin(), prefix.pitchControlPoints.begin(), prefix.pitchControlPoints.end());
        std::stable_sort(points.begin(), points.end(),
            [](const auto& a, const auto& b){ return a.timeSeconds < b.timeSeconds; });
        body.pitchSupportAuthored = true;
    }
    if (prefix.utauAutoPitchTransition)
        body.utauPitchAttackOffset = prefix.midiNote - body.midiNote;
}
}
