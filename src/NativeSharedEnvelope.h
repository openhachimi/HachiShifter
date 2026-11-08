#pragma once
#include "ClipParts.h"
#include "backend/AmplitudeEnvelopeCurve.h"

namespace hachi
{
inline float nativeEnvelopeDbAt(const std::vector<AmplitudeEnvelopePoint>& points, double time)
{
    if (points.empty()) return 0;
    const auto right = std::upper_bound(points.begin(), points.end(), time,
        [](double t, const auto& p) { return t < p.timeSeconds; });
    if (right == points.begin()) return right->gainDb;
    if (right == points.end()) return points.back().gainDb;
    const auto& left = *std::prev(right);
    const auto span = right->timeSeconds - left.timeSeconds;
    const auto fraction = span > 1.e-9 ? static_cast<float>((time - left.timeSeconds) / span) : 0.f;
    return backend::envelopeDbBetween(left.gainDb, right->gainDb, fraction, left.linearToNext);
}

struct NativeSharedEnvelopeMember
{
    double noteStart = 0, noteEnd = 0;
    std::shared_ptr<const std::vector<AmplitudeEnvelopePoint>> points; // absolute time, base included
    std::vector<AmplitudeEnvelopePoint> relativePoints() const
    {
        auto result = *points;
        for (auto& point : result) point.timeSeconds -= noteStart;
        return result;
    }
};
using NativeSharedEnvelopes = std::map<juce::String, NativeSharedEnvelopeMember>;

inline std::vector<AmplitudeEnvelopePoint> nativeAmplitudeEnvelopeWithEdgeFades(
    std::vector<AmplitudeEnvelopePoint> envelope, double from, double to,
    double fadeInSeconds, double fadeOutSeconds)
{
    if (envelope.empty()) envelope = {{from, 0.0f}, {to, 0.0f}};
    const auto total = std::max(0.0, to - from);
    auto fadeIn = juce::jlimit(0.0, total, fadeInSeconds);
    auto fadeOut = juce::jlimit(0.0, total, fadeOutSeconds);
    if (fadeIn + fadeOut > total && fadeIn + fadeOut > 1.e-9)
    {
        const auto scale = total / (fadeIn + fadeOut);
        fadeIn *= scale;
        fadeOut *= scale;
    }
    const auto replaceSpan = [&](double from, double to, float firstGain, float lastGain)
    {
        std::erase_if(envelope, [&](const auto& point)
            { return point.timeSeconds >= from - 1.e-8 && point.timeSeconds <= to + 1.e-8; });
        envelope.push_back({from, firstGain, true, false});
        envelope.push_back({to, lastGain, true, false});
    };
    const auto riseEnd = from + fadeIn, fallStart = to - fadeOut;
    const auto riseGain = nativeEnvelopeDbAt(envelope, riseEnd);
    const auto fallGain = nativeEnvelopeDbAt(envelope, fallStart);
    if (fadeIn > 1.e-6)
    {
        replaceSpan(from, riseEnd, -60.0f, riseGain);
    }
    if (fadeOut > 1.e-6)
    {
        replaceSpan(fallStart, to, fallGain, -60.0f);
    }
    std::stable_sort(envelope.begin(), envelope.end(), [](const auto& a, const auto& b)
        { return a.timeSeconds < b.timeSeconds; });
    std::vector<AmplitudeEnvelopePoint> unique;
    for (const auto& point : envelope)
        if (!unique.empty() && std::abs(unique.back().timeSeconds - point.timeSeconds) < 1.e-8)
            unique.back() = point;
        else unique.push_back(point);
    return unique;
}

// Use exactly the pitch-line membership rules: same recording splits and
// explicit linked material, with independent overlapping voices excluded.
inline NativeSharedEnvelopes nativeSharedEnvelopes(const TrackData& track)
{
    if (!trackShowsAllNativeRegions(track)) return {};
    // Pitch independence must not cut the shared gain curve or change levels.
    const auto lines = sharedPitchLines(track, {}, nullptr, true);
    struct Entry { NoteData note; double start, end; };
    std::map<const SharedPitchLine*, std::vector<Entry>> groups;
    for (const auto& parent : track.clips)
        for (const auto& clip : expandedClipParts(parent))
            for (const auto& note : clip.notes)
                if (const auto* member = lines.memberFor(note.id); member && member->nativeSharedCurve)
                    groups[member->line.get()].push_back({note, clip.startSeconds + note.startSeconds,
                        clip.startSeconds + note.startSeconds + note.durationSeconds});
    NativeSharedEnvelopes result;
    for (auto& [key, notes] : groups)
    {
        juce::ignoreUnused(key);
        std::stable_sort(notes.begin(), notes.end(), [](const auto& a, const auto& b) { return a.start < b.start; });
        const auto addRun = [&](std::size_t first, std::size_t last)
        {
            if (first == last) return;
            auto curve = std::make_shared<std::vector<AmplitudeEnvelopePoint>>();
            for (auto i = first; i < last; ++i)
            {
                const auto& entry = notes[i];
                auto own = entry.note.nativeAmplitudeEnvelopeIndependent && entry.note.nativeFadeSourceCaptured
                    ? entry.note.nativeFadeSourceEnvelope : entry.note.amplitudeEnvelope;
                if (own.empty()) own = {{0, 0, true}, {entry.note.durationSeconds, 0, true}};
                own = scaledAmplitudeEnvelope(own, entry.note.amplitudeEnvelopeBasePercent);
                for (auto point : own)
                {
                    // Nominal cut endpoints are not independent attacks/releases.
                    // A deliberately inserted control point on a seam is retained.
                    if (!point.nativeSeamAnchor && ((i > first && std::abs(point.timeSeconds) < 1.e-7)
                        || (i + 1 < last && std::abs(point.timeSeconds - entry.note.durationSeconds) < 1.e-7))) continue;
                    point.timeSeconds += entry.start; curve->push_back(point);
                }
            }
            std::stable_sort(curve->begin(), curve->end(), [](const auto& a, const auto& b) { return a.timeSeconds < b.timeSeconds; });
            std::vector<AmplitudeEnvelopePoint> unique;
            for (const auto& point : *curve)
                if (!unique.empty() && std::abs(unique.back().timeSeconds - point.timeSeconds) < 1.e-7)
                    unique.back() = point;
                else unique.push_back(point);
            *curve = std::move(unique);
            if (curve->size() < 2) return;
            for (auto i = first; i < last; ++i)
            {
                const auto& entry = notes[i];
                if (entry.note.nativeAmplitudeEnvelopeIndependent)
                {
                    auto own = std::make_shared<std::vector<AmplitudeEnvelopePoint>>(
                        scaledAmplitudeEnvelope(entry.note.amplitudeEnvelope, entry.note.amplitudeEnvelopeBasePercent));
                    for (auto& point : *own) point.timeSeconds += entry.start;
                    result[entry.note.id] = {entry.start, entry.end, std::move(own)};
                }
                else result[entry.note.id] = {entry.start, entry.end, curve};
            }
        };
        addRun(0, notes.size());
    }
    return result;
}

// Store the portion heard by each fragment, so disconnect/copy/reopen can
// preserve its level. Synthesized cut endpoints are not new group handles.
inline std::vector<AmplitudeEnvelopePoint> sliceNativeSharedEnvelope(
    const std::vector<AmplitudeEnvelopePoint>& absolute, double start, double end)
{
    const auto boundary = [&](double time)
    {
        for (auto point : absolute)
            if (std::abs(point.timeSeconds - time) < 1.e-7)
            { point.timeSeconds = time - start; point.nativeSeamAnchor = true; return point; }
        const auto right = std::upper_bound(absolute.begin(), absolute.end(), time,
            [](double t, const auto& p) { return t < p.timeSeconds; });
        const auto linear = right != absolute.begin() && std::prev(right)->linearToNext;
        return AmplitudeEnvelopePoint {time - start, nativeEnvelopeDbAt(absolute, time), linear, false};
    };
    std::vector<AmplitudeEnvelopePoint> result {boundary(start)};
    for (auto point : absolute)
        if (point.timeSeconds > start + 1.e-7 && point.timeSeconds < end - 1.e-7)
        { point.timeSeconds -= start; result.push_back(point); }
    result.push_back(boundary(end));
    return result;
}

inline void materializeNativeSharedEnvelope(NoteData& note, const NativeSharedEnvelopes& groups)
{
    const auto found = groups.find(note.id);
    if (found == groups.end()) return;
    const auto& member = found->second;
    note.amplitudeEnvelope = unscaledAmplitudeEnvelope(
        sliceNativeSharedEnvelope(*member.points, member.noteStart, member.noteEnd), note.amplitudeEnvelopeBasePercent);
}
}
