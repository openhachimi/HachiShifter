#pragma once

#include <cmath>
#include <cstddef>
#include <utility>
#include <vector>

namespace hachi::backend
{
// Only the resampler transport has this limit. Never simplify the editable
// curve in ProjectData. Keep both endpoints and refine the worst error in
// parameter value at the original timestamps (including negative lead-in).
inline void fitResamplerCurve(std::vector<std::pair<double, double>>& points)
{
    constexpr std::size_t limit = 64;
    if (points.size() <= limit) return;
    std::vector<std::size_t> keep { 0, points.size() - 1 };
    keep.reserve(limit);
    while (keep.size() < limit)
    {
        double worst = 0.0;
        std::size_t split = 0, slot = 0;
        for (std::size_t j = 1; j < keep.size(); ++j)
        {
            const auto [t0, v0] = points[keep[j - 1]];
            const auto [t1, v1] = points[keep[j]];
            for (auto k = keep[j - 1] + 1; k < keep[j]; ++k)
            {
                const auto [t, v] = points[k];
                const auto line = t1 > t0 ? v0 + (v1 - v0) * ((t - t0) / (t1 - t0)) : v1;
                const auto error = std::abs(v - line);
                if (error > worst) { worst = error; split = k; slot = j; }
            }
        }
        if (worst <= 1.0e-8) break;
        keep.insert(keep.begin() + static_cast<std::ptrdiff_t>(slot), split);
    }
    for (std::size_t k = 0; k < keep.size(); ++k) points[k] = points[keep[k]];
    points.resize(keep.size());
}
}
