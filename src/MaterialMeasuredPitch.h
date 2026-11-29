#pragma once
#include "MaterialSourceAnalysisCache.h"
#include "OttoMaterialIO.h"
#include <juce_cryptography/juce_cryptography.h>
#include <algorithm>
#include <cmath>
#include <memory>
#include <optional>
#include <vector>

namespace hachi
{
// Registered measured pitch of ONE source recording, read only from the
// verified GAME/FCPE facts cached in its OTTO manifest (full-source SHA).
// Shared by every registration view (UTAU-style manager note view and the
// piano-roll wrench mode) so both show the same pitch. Never inferred from
// alias names or the scalar relativePitchCents, and never runs analysis.
struct MaterialMeasuredPitchPoint { double seconds = 0; float midi = 0; bool voiced = false; };
using MaterialMeasuredPitch = std::vector<MaterialMeasuredPitchPoint>;

// Blocking (full-file hash + cache decode): call off the message thread.
// Returns null when no verified voiced facts exist for these exact bytes.
inline std::shared_ptr<const MaterialMeasuredPitch> loadRegisteredMeasuredPitch(
    const juce::File& audio, const juce::File& manifest)
{
    if (!audio.existsAsFile() || !manifest.existsAsFile()) return {};
    juce::String error;
    const auto document = OttoMaterialIO::sharedDocument(manifest, error);
    if (!document) return {};
    backend::AnalysisResult facts;
    const auto sha = juce::SHA256(audio).toHexString();
    if (!MaterialSourceAnalysisCache::lookup(*document, manifest, audio, sha, {}, facts, error)) return {};
    auto points = std::make_shared<MaterialMeasuredPitch>();
    for (const auto& n : facts.sourcePitchNotes)
    {
        const auto centre = n.sourceMidiCenter >= 0 ? n.sourceMidiCenter : n.midiNote;
        for (const auto& p : n.contour)
            points->push_back({n.startSeconds + p.timeSeconds, centre + p.relativeCents / 100.f, p.voiced && centre > 0});
    }
    std::stable_sort(points->begin(), points->end(), [](const auto& a, const auto& b) { return a.seconds < b.seconds; });
    if (std::none_of(points->begin(), points->end(), [](const auto& p) { return p.voiced; })) return {};
    return points;
}

// The cache reader sorts the samples once. Bound row and viewport work to
// their source interval while retaining every voiced and unvoiced sample.
inline auto measuredPitchRange(const MaterialMeasuredPitch& points, double from, double to)
{
    const auto first = std::lower_bound(points.begin(), points.end(), from,
        [](const auto& point, double time) { return point.seconds < time; });
    const auto last = std::upper_bound(first, points.end(), to,
        [](double time, const auto& point) { return time < point.seconds; });
    return std::pair{first, last};
}

// Median voiced pitch inside [from, to]; needs >= 3 voiced frames of evidence.
inline std::optional<float> medianMeasuredPitch(const MaterialMeasuredPitch& points, double from, double to)
{
    std::vector<float> voiced;
    const auto [first, last] = measuredPitchRange(points, from, to);
    for (auto p = first; p != last; ++p)
        if (p->voiced && std::isfinite(p->midi) && p->midi > 0) voiced.push_back(p->midi);
    if (voiced.size() < 3) return std::nullopt;
    std::nth_element(voiced.begin(), voiced.begin() + long(voiced.size() / 2), voiced.end());
    return voiced[voiced.size() / 2];
}
}
