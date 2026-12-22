#pragma once
#include "ProjectModel.h"
#include <algorithm>
#include <cmath>

namespace hachi
{
// Bounds in note-local seconds, shared by the pointer preview and the model.
// Only notes sharing this source clock can constrain the edited interval.
inline juce::Range<double> nativeTimeHandleRange(const ClipData& clip, const NoteData& note, double from)
{
    constexpr double epsilon = 1.0e-7;
    const auto* owner = &clip;
    if (!clip.parts.empty())
    {
        const auto part = std::find_if(clip.parts.begin(), clip.parts.end(),
            [&](const auto& item) { return item.id == note.clipPartId; });
        if (part == clip.parts.end()) return {};
        owner = &*part;
    }
    const auto onset = note.startSeconds - (owner == &clip ? 0.0 : owner->startSeconds);
    auto left = std::max(0.0, owner->audioStartSeconds - onset);
    auto right = std::min(note.durationSeconds, owner->audioStartSeconds + owner->audioLength() - onset);
    for (const auto& other : clip.notes)
    {
        if (other.id == note.id || (owner != &clip && other.clipPartId != note.clipPartId)) continue;
        const auto start = other.startSeconds - note.startSeconds;
        const auto end = start + other.durationSeconds;
        if (end <= from + epsilon) left = std::max(left, end);
        else if (start >= from - epsilon) right = std::min(right, start);
        else return {};
    }
    for (const auto& point : owner->sourceTimeMap)
    {
        if (!point.userHandle) continue;
        const auto t = point.targetSeconds - onset;
        if (t < from - epsilon) left = std::max(left, t);
        if (t > from + epsilon) right = std::min(right, t);
    }
    return { left, std::max(left, right) };
}

// Shared with the native renderer: manual anchors take precedence; otherwise
// consonant timing and velocity are converted into the same monotonic map.
inline std::vector<SourceTimePoint> nativeSourceTimeMap(const ClipData& clip, double duration, double targetOffset)
{
    std::vector<SourceTimePoint> result;
    const auto sourceDuration = clip.sourceDurationSeconds > 1.0e-9
        ? clip.sourceDurationSeconds : duration;
    std::vector<SourceTimePoint> timeAnchors;
    if (!clip.sourceTimeMap.empty())
    {
        timeAnchors.reserve(clip.sourceTimeMap.size());
        for (const auto& point : clip.sourceTimeMap)
            timeAnchors.push_back({ juce::jlimit(0.0, duration, point.targetSeconds - targetOffset),
                                    juce::jlimit(0.0, sourceDuration, point.sourceSeconds), point.userHandle });
    }
    else
    {
        timeAnchors.push_back({ 0.0, 0.0 });
        for (const auto& note : clip.notes)
        {
            const auto noteTargetStart = juce::jlimit(0.0, duration, note.startSeconds - targetOffset);
            const auto sourceStart = duration > 1.0e-9
                ? noteTargetStart / duration * sourceDuration : 0.0;
            timeAnchors.push_back({ noteTargetStart, sourceStart });
            if (note.consonantSeconds <= 1.0e-6 || note.attackSpeed <= 1.0e-6f) continue;
            const auto targetAttack = juce::jlimit(noteTargetStart, duration,
                noteTargetStart + note.consonantSeconds);
            const auto sourceAttack = juce::jlimit(sourceStart, sourceDuration,
                sourceStart + note.consonantSeconds * static_cast<double>(note.attackSpeed));
            timeAnchors.push_back({ targetAttack, sourceAttack });
        }
    }
    timeAnchors.push_back({ duration, sourceDuration });
    std::stable_sort(timeAnchors.begin(), timeAnchors.end(), [](const auto& left, const auto& right)
    {
        if (std::abs(left.targetSeconds - right.targetSeconds) > 1.0e-9)
            return left.targetSeconds < right.targetSeconds;
        return left.sourceSeconds < right.sourceSeconds;
    });
    for (const auto& anchor : timeAnchors)
    {
        if (result.empty())
        {
            result.push_back(anchor);
            continue;
        }
        auto& previous = result.back();
        if (std::abs(anchor.targetSeconds - previous.targetSeconds) <= 1.0e-7)
        {
            previous.sourceSeconds = std::max(previous.sourceSeconds, anchor.sourceSeconds);
            previous.userHandle |= anchor.userHandle;
            continue;
        }
        if (anchor.sourceSeconds > previous.sourceSeconds + 1.0e-7)
            result.push_back(anchor);
    }
    if (result.empty() || result.back().targetSeconds < duration - 1.0e-7)
        result.push_back({ duration, sourceDuration });
    return result;
}

inline std::vector<SourceTimePoint> nativeSourceTimeMap(const ClipData& clip)
{
    return nativeSourceTimeMap(clip, clip.durationSeconds, 0.);
}

// Map the audible part of padded and linked clips without copying their notes
// or changing the source clock used by synthesis.
inline std::vector<SourceTimePoint> nativeAudioSourceTimeMap(const ClipData& clip)
{
    return nativeSourceTimeMap(clip, clip.audioLength(), clip.audioDurationSeconds >= 0. ? clip.audioStartSeconds : 0.);
}

inline double nativeSourceTimeAt(const std::vector<SourceTimePoint>& map, double target)
{
    if (map.empty()) return target;
    if (target <= map.front().targetSeconds) return map.front().sourceSeconds;
    if (target >= map.back().targetSeconds) return map.back().sourceSeconds;
    const auto next = std::upper_bound(map.begin(), map.end(), target,
        [](double t, const auto& point) { return t < point.targetSeconds; });
    const auto& previous = *(next - 1);
    const auto span = next->targetSeconds - previous.targetSeconds;
    return span <= 1.0e-9 ? next->sourceSeconds
        : previous.sourceSeconds + (next->sourceSeconds - previous.sourceSeconds)
            * (target - previous.targetSeconds) / span;
}

inline double nativeTargetTimeAt(const std::vector<SourceTimePoint>& map, double source)
{
    if (map.empty()) return source;
    if (source <= map.front().sourceSeconds) return map.front().targetSeconds;
    if (source >= map.back().sourceSeconds) return map.back().targetSeconds;
    const auto next = std::upper_bound(map.begin(), map.end(), source,
        [](double t, const auto& point) { return t < point.sourceSeconds; });
    const auto& previous = *(next - 1);
    const auto span = next->sourceSeconds - previous.sourceSeconds;
    return span <= 1.0e-9 ? next->targetSeconds
        : previous.targetSeconds + (next->targetSeconds - previous.targetSeconds)
            * (source - previous.sourceSeconds) / span;
}

// The renderer removes the empty padding introduced by region edge extension.
// forView merged children also place their audio window inside the parent.
inline ClipData nativeAudioPreviewClip(ClipData clip)
{
    if (clip.audioDurationSeconds >= 0.0)
    {
        const auto offset = clip.audioStartSeconds;
        clip.startSeconds += offset;
        clip.durationSeconds = clip.audioDurationSeconds;
        for (auto& note : clip.notes) note.startSeconds -= offset;
        for (auto& point : clip.sourceTimeMap) point.targetSeconds -= offset;
        clip.audioStartSeconds = 0.0;
        clip.audioDurationSeconds = -1.0;
    }
    return clip;
}
}
