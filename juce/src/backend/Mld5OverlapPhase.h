#pragma once

#include <algorithm>
#include <cmath>
#include <limits>
#include <span>
#include <vector>

namespace hachi::backend
{
// Prepare a small trajectory offline on the absolute 48 kHz audition grid.
// This is not a source clock: the caller may use the offsets only to read
// the already generated periodic component, inside admitted support.
struct Mld5OverlapPhasePlan
{
    struct Knot { int sample = 0; int lag = 0; };
    std::vector<Knot> knots;
};

[[nodiscard]] inline Mld5OverlapPhasePlan planMld5OverlapPhase(
    std::span<const float> left, std::span<const float> right,
    std::span<const unsigned char> leftPeriodic, std::span<const unsigned char> rightPeriodic,
    std::span<const float> leftGain, std::span<const float> rightGain)
{
    const auto count = left.size();
    if (count < 900 || count > 4800 || right.size() != count || leftPeriodic.size() != count
        || rightPeriodic.size() != count || leftGain.size() != count || rightGain.size() != count) return {};
    if (std::none_of(leftPeriodic.begin(), leftPeriodic.end(), [](auto x) { return x != 0; })
        || std::none_of(rightPeriodic.begin(), rightPeriodic.end(), [](auto x) { return x != 0; })) return {};
    constexpr int hop = 96, stride = 4, radius = 144, analysis = 192;
    constexpr int centre = radius / stride, states = 2 * centre + 1;
    const auto correlate = [](auto a, auto b, int i, int lag, int half)
    {
        double xx = 0, yy = 0, xy = 0, xs = 0, ys = 0;
        for (int j = i-half; j < i+half; ++j)
        {
            const double x = a[std::size_t(j)], y = b[std::size_t(j+lag)];
            xx += x*x; yy += y*y; xy += x*y; xs += x; ys += y;
        }
        const double n = 2*half;
        xx -= xs*xs/n; yy -= ys*ys/n; xy -= xs*ys/n;
        return std::min(xx, yy) > .0003 ? xy/std::sqrt(xx*yy) : 0.;
    };
    const auto smooth = [](double x) { x=std::clamp(x,0.,1.); return x*x*(3-2*x); };
    const auto periodicAt = [&](int a,int b) {
        if(a<0||b>=int(count))return false;
        for(int i=a;i<=b;++i)if(!leftPeriodic[std::size_t(i)]||!rightPeriodic[std::size_t(i)])return false;
        return true;
    };
    struct Step { int sample; std::vector<int> prev; };
    std::vector<Step> trace;
    const auto impossible = -std::numeric_limits<double>::infinity();
    std::vector<double> scores(states,impossible);
    scores[centre]=0.;
    for(int i=hop;i+hop<int(count);i+=hop)
    {
        const auto period = [&](auto data) {
            double best=0.;
            for(int lag=100;lag<=300;lag+=4)best=std::max(best,correlate(data,data,i,lag,96));
            return best;
        };
        const bool voiced=periodicAt(i-analysis-radius,i+396)&&period(left)>.89&&period(right)>.89;
        const double a=leftGain[std::size_t(i)],b=rightGain[std::size_t(i)];
        const double w=voiced&&a>.02&&b>.02?smooth((std::min(a,b)/std::max(a,b)-.15)/.45):0.;
        std::vector<double> next(states,impossible);
        Step event{i,std::vector<int>(states,centre)};
        for(int k=0;k<states;++k)
        {
            const auto lag=(k-centre)*stride;
            // No nonzero phase at a dry/unknown destination. The path can
            // select zero throughout if it cannot return there smoothly.
            if(lag!=0&&!periodicAt(i-radius-hop,i+radius+hop))continue;
            const auto value=(w>0?w*correlate(left,right,i,lag,analysis):0.)-.035*std::pow(lag/double(radius),2);
            for(int p=std::max(0,k-3);p<=std::min(states-1,k+3);++p)
            {
                const auto candidate=scores[p]+value-.020*std::pow((p-k)/3.,2);
                if(candidate>next[k]){next[k]=candidate;event.prev[k]=p;}
            }
        }
        trace.push_back(std::move(event));
        scores.swap(next);
    }
    // Require a zero landing at the last planned frame. This also makes the
    // outer interval and trailing unsupported samples bit-exact by construction.
    if(trace.empty()||!std::isfinite(scores[centre]))return {};
    Mld5OverlapPhasePlan result;
    result.knots.resize(trace.size()+2);
    result.knots.front()={0,0};result.knots.back()={int(count)-1,0};
    int k=centre;bool changes=false;
    for(int i=int(trace.size())-1;i>=0;--i)
    {
        const auto lag=(k-centre)*stride;
        result.knots[std::size_t(i+1)]={trace[std::size_t(i)].sample,lag};
        changes|=lag!=0;
        k=trace[std::size_t(i)].prev[std::size_t(k)];
    }
    return changes?result:Mld5OverlapPhasePlan{};
}
}
