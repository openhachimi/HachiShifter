#pragma once
#include "../ProjectModel.h"
#include <algorithm>
#include <cmath>

namespace hachi::backend::gameAnalysis
{
struct Region
{
    double startSeconds = 0.0;
    double endSeconds = 0.0;
    float midi = 60.0f;
    bool rest = false;
};

// Keep a boundary that both overlapping predictions detected, even when its
// timestamp differs by a few frames. This preserves repeated notes of the same
// pitch. In a sustained note or rest there may be no boundary to align.
inline void appendOverlappingChunk(std::vector<Region>& previous, std::vector<Region>& next,
                                   double seam, double context, double frameSeconds)
{
    const auto alike = [](const Region& a, const Region& b)
    {
        return a.rest == b.rest && (a.rest || std::abs(a.midi - b.midi) < .5f);
    };
    const auto startsBefore = [](const Region& region, double t) { return region.startSeconds < t; };
    // Avoid aligning to a boundary at the very edge of a model window.
    const double margin = context * .5, tolerance = 3 * frameSeconds;
    auto left = std::lower_bound(previous.begin(), previous.end(), seam - margin, startsBefore);
    auto leftMatch = previous.end(), rightMatch = next.end();
    double best = margin + tolerance;
    for (; left != previous.end() && left->startSeconds <= seam + margin; ++left)
    {
        if (left == previous.begin()) continue;
        auto right = std::lower_bound(next.begin(), next.end(), left->startSeconds - tolerance, startsBefore);
        for (; right != next.end() && right->startSeconds <= left->startSeconds + tolerance; ++right)
        {
            if (right == next.begin() || !alike(left[-1], right[-1]) || !alike(*left, *right)) continue;
            const auto distance = std::abs(seam - left->startSeconds) + std::abs(left->startSeconds - right->startSeconds);
            if (distance < best) { best = distance; leftMatch = left; rightMatch = right; }
        }
    }
    if (rightMatch != next.end())
    {
        const auto boundary = (leftMatch->startSeconds + rightMatch->startSeconds) * .5;
        // A very short note may be shorter than the timestamp disagreement.
        // Use the retained boundary only if both neighbouring regions keep duration.
        if (boundary > leftMatch[-1].startSeconds && boundary < rightMatch->endSeconds)
        {
            previous.erase(leftMatch, previous.end());
            previous.back().endSeconds = rightMatch->startSeconds = boundary;
            previous.insert(previous.end(), rightMatch, next.end());
            return;
        }
    }
    previous.erase(std::lower_bound(previous.begin(), previous.end(), seam, startsBefore), previous.end());
    auto incoming = std::partition_point(next.begin(), next.end(),
        [seam](const Region& region) { return region.endSeconds <= seam; });
    if (!previous.empty() && previous.back().endSeconds > seam)
    {
        auto& last = previous.back();
        if (incoming != next.end() && incoming->startSeconds < seam && alike(last, *incoming))
            last.endSeconds = (incoming++)->endSeconds;
        else last.endSeconds = seam;
    }
    if (incoming != next.end()) incoming->startSeconds = std::max(incoming->startSeconds, seam);
    previous.insert(previous.end(), incoming, next.end());
}

// Extend a GAME boundary only through the same FCPE voiced run as its edge.
// A disconnected island remains present in the full-file reference.
inline void coverVoicedEdges(std::vector<Region>& notes, const std::vector<NativeSourcePitchPoint>& pitch)
{
    std::vector<juce::Range<double>> runs;
    for (std::size_t i = 0; i < pitch.size();)
    {
        if (!pitch[i].voiced) { ++i; continue; }
        const auto first = i++;
        while (i < pitch.size() && pitch[i].voiced) ++i;
        if (i > first + 1) runs.emplace_back(pitch[first].sourceSeconds, pitch[i - 1].sourceSeconds);
    }
    const auto at = [&](double time) -> const juce::Range<double>*
    {
        const auto it = std::lower_bound(runs.begin(), runs.end(), time,
            [](const auto& run, double t) { return run.getEnd() < t; });
        return it != runs.end() && it->getStart() <= time ? &*it : nullptr;
    };
    const auto initial = notes;
    for (std::size_t i = 0; i < notes.size(); ++i)
    {
        const auto& original = initial[i];
        if (const auto* run = at(original.startSeconds); run && run->getEnd() > original.startSeconds)
            notes[i].startSeconds = i == 0 ? run->getStart() : std::min(original.startSeconds,
                std::max(run->getStart(), initial[i - 1].endSeconds));
        if (const auto* run = at(original.endSeconds); run && run->getStart() < original.endSeconds)
            notes[i].endSeconds = i + 1 == notes.size() ? run->getEnd() : std::max(original.endSeconds,
                std::min(run->getEnd(), initial[i + 1].startSeconds));
        if (i > 0 && initial[i - 1].endSeconds < original.startSeconds
            && notes[i - 1].endSeconds > notes[i].startSeconds)
        {
            // Both claim the same continuously voiced gap. Keep both original
            // note interiors, and assign the gap to the nearest original edge.
            const auto middle = (initial[i - 1].endSeconds + original.startSeconds) * .5;
            notes[i - 1].endSeconds = middle;
            notes[i].startSeconds = middle;
        }
    }
}
}
