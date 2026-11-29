#pragma once
#include "pitch_cache.hpp" // existing linked host mode-1 smoother; no second DSP implementation
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <string>
#include <vector>

namespace hachi::nativeMld5Pitch
{
// New source-derived notes only. The reference default (no drift re-anchor)
// disagrees with clean 03 §3.4-3.6 at note boundaries. The non-unit external
// vectors in NativeMld5PitchCacheNumerics pin the reference-default choice.
// Work in offsets from the target centre: only the corrections are resampled
// back to the host knots. The exact source deviation is never round-tripped.
template<class Points>
void apply(const Points& points, double centreMidi, double modulation, double drift,
           std::vector<float>& cents)
{
    const auto n=points.size();
    if (cents.size()!=n || !std::isfinite(centreMidi) || !std::isfinite(modulation) || !std::isfinite(drift)) return;
    const auto m=static_cast<float>(std::clamp(modulation,0.,2.)-1.);
    const auto d=static_cast<float>(std::clamp(drift,0.,2.)-1.);
    const double low=(69.+12.*std::log2(2.08/440.)-centreMidi)*100.;
    const double high=(69.+12.*std::log2(2079./440.)-centreMidi)*100.;
    const auto eligible=[&](std::size_t k) {return points[k].voiced && std::isfinite(points[k].timeSeconds) && std::isfinite(points[k].relativeCents);};
    std::vector<float> raw, fast, slow;
    std::string error;
    for(std::size_t first=0;first<n;)
    {
        if(!eligible(first)){++first;continue;}
        auto end=first+1;
        while(end<n && eligible(end) && points[end].timeSeconds>points[end-1].timeSeconds) ++end;
        const auto t0=points[first].timeSeconds, t1=points[end-1].timeSeconds, span=t1-t0;
        if (!std::isfinite(span)) { first=end; continue; }
        // Irregular host knots are samples of a piecewise-linear source. Use a
        // regular grid per voiced run, never bridge UV or equal-time corners.
        // For a huge sparse span bound scratch space to one million controls;
        // this is a host extension, not reference parity on non-441-Hz input.
        const auto steps=span>0.?static_cast<std::size_t>(std::clamp(std::round(span*441.),1.,999999.)):0u;
        const double rate=steps && span>0. ? std::min(441.,steps/span) : 441.;
        raw.resize(steps+1);
        std::size_t right=first;
        for(std::size_t j=0;j<=steps;++j)
        {
            const auto t=j==steps?t1:t0+span*(double(j)/steps);
            while(right+1<end && points[right].timeSeconds<t) ++right;
            if(right==first || points[right].timeSeconds==t) raw[j]=points[right].relativeCents;
            else {
                const auto& a=points[right-1];const auto& b=points[right];
                const auto u=(t-a.timeSeconds)/(b.timeSeconds-a.timeSeconds);
                raw[j]=static_cast<float>(a.relativeCents+u*(b.relativeCents-a.relativeCents));
            }
        }
        // The existing linked smoother supplies the bidirectional padded-end
        // response. Fast first; taper ONLY the input to the slow reference.
        const auto smooth=[&](std::vector<float>& values, double framesAt441){
            const auto c=static_cast<float>(std::exp(-2.5/(framesAt441*rate/441.)));
            return c==0.f || melodyne_re::smooth_pitch_cache_mode1(values,c,error);
        };
        fast=raw;
        if(!smooth(fast,4.)){first=end;continue;}
        slow.resize(steps+1);
        const auto taper=std::min(steps/2,static_cast<std::size_t>(std::min(.1,span*.5)*rate));
        for(std::size_t j=0;j<=steps;++j)
        {
            const auto edge=std::min(j,steps-j);
            const auto w=edge<taper?static_cast<float>(edge)/static_cast<float>(taper):1.f;
            slow[j]=(raw[j]+m*fast[j])*w;
        }
        if(!smooth(slow,150.)){first=end;continue;}
        for(std::size_t i=first;i<end;++i) if(!points[i].hasManualTarget)
        {
            const auto pos=steps?std::clamp((points[i].timeSeconds-t0)/span*steps,0.,double(steps)):0.;
            const auto j=static_cast<std::size_t>(pos), next=std::min(steps,j+1);
            const auto a=m*fast[j]+d*slow[j], b=m*fast[next]+d*slow[next];
            cents[i]=static_cast<float>(std::clamp(points[i].relativeCents+a+(pos-j)*(b-a),low,high));
        }
        first=end;
    }
}
}
