#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <span>
#include <vector>

namespace hachi::backend
{
// Owner-local pitch grids for a previously validated continuous source plan.
// This object decides neither source compatibility nor clock: it permits a
// renderer to sample the existing F0 controls without a second uniform grid.
struct Mld5PitchSection
{
    double start = 0.; // seconds relative to the continuous render start
    double end = 0.;   // first owner whose half-open support contains time wins
    double step = .005;
    std::vector<float> source, target;
};

struct Mld5PiecewisePitch
{
    struct Value { float source=0.f, target=0.f; };
    std::vector<Mld5PitchSection> sections;

    [[nodiscard]] bool valid() const noexcept
    {
        if(sections.empty()||sections.front().start!=0.)return false;
        double lastStart=-1.,lastEnd=0.;
        for(const auto& s:sections)
        {
            if(!std::isfinite(s.start)||!std::isfinite(s.end)||!std::isfinite(s.step)
                ||s.step<=0.||s.start<=lastStart||s.start-lastEnd>1.e-9||s.end<=lastEnd||s.end<=s.start)return false;
            for(const auto* v:{&s.source,&s.target})
                if(std::any_of(v->begin(),v->end(),[](float x){return !std::isfinite(x);}))return false;
            lastStart=s.start;lastEnd=s.end;
        }
        return true;
    }

    [[nodiscard]] Value at(double seconds) const noexcept
    {
        if(sections.empty()||!std::isfinite(seconds))return {};
        auto it=std::upper_bound(sections.begin(),sections.end(),seconds,
            [](double t,const auto& section){return t<section.end;});
        if(it==sections.end())it=std::prev(it);
        const auto position=std::max(0.,(seconds-it->start)/it->step);
        const auto read=[&](std::span<const float> values,float fallback)
        {
            if(values.empty())return fallback;
            auto p=std::min(position,double(values.size()-1));
            const auto frame=std::round(p);
            if(std::abs(p-frame)<=1.e-10)p=frame;
            const auto a=std::size_t(p),b=std::min(a+1,values.size()-1);
            if(values[a]<=0.f||values[b]<=0.f)return values[a];
            return values[a]+float(p-double(a))*(values[b]-values[a]);
        };
        const auto source=read(it->source,0.f);
        return {source,read(it->target,source)};
    }
};
}
