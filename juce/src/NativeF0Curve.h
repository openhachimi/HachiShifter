#pragma once
#include <algorithm>
#include <cmath>
#include <memory>
#include <vector>

namespace hachi
{
enum class NativeF0Mode { original, weak, gaps, manual, forced };

// Normalised note time, absolute MIDI. Zero marks unvoiced audio. Original
// mode has no allocated curve and leaves the detector and target untouched.
struct NativeF0Curve
{
    struct Knot { double x; float midi; };
    NativeF0Mode mode = NativeF0Mode::original;
    bool wasUnpitched = false;
    std::vector<Knot> points;

    bool valid() const
    {
        if (mode < NativeF0Mode::weak || mode > NativeF0Mode::forced || points.size()<2
            || points.size()>120002 || points.front().x!=0 || points.back().x!=1) return false;
        double previous=-1;
        for (auto p:points)
        {
            if (!std::isfinite(p.x) || p.x<=previous || !std::isfinite(p.midi)
                || p.midi<0 || p.midi>127) return false;
            previous=p.x;
        }
        return true;
    }

    float at(double x) const
    {
        if (points.empty() || !std::isfinite(x)) return 0;
        auto b=std::lower_bound(points.begin(),points.end(),x,[](Knot p,double t){return p.x<t;});
        if (b==points.end()) return points.back().midi;
        if (b==points.begin() || x==b->x) return b->midi;
        const auto& a=*std::prev(b);
        if (!a.midi || !b->midi) return 0;
        return a.midi+(b->midi-a.midi)*float((x-a.x)/(b->x-a.x));
    }

    template<class Map>
    static bool warp(std::shared_ptr<const NativeF0Curve>& ptr,double duration,
                     const std::vector<double>& cuts, Map map)
    {
        if (!ptr) return true;
        const double start=map(0.), span=map(duration)-start;
        if (!(span>0 && duration>0)) return false;
        auto next=*ptr;
        for (auto t:cuts) if (t>0 && t<duration) next.points.push_back({t/duration,ptr->at(t/duration)});
        std::sort(next.points.begin(),next.points.end(),[](Knot a,Knot b){return a.x<b.x;});
        for (auto& k:next.points) k.x=std::clamp((map(k.x*duration)-start)/span,0.,1.);
        next.points.erase(std::unique(next.points.begin(),next.points.end(),
            [](Knot a,Knot b){return a.x==b.x;}),next.points.end());
        if (!next.valid()) return false;
        ptr=std::make_shared<const NativeF0Curve>(std::move(next));
        return true;
    }

    std::shared_ptr<const NativeF0Curve> slice(double a,double b) const
    {
        NativeF0Curve out{mode,wasUnpitched,{{0.,at(a)}}};
        for (auto k:points) if (k.x>a && k.x<b) out.points.push_back({(k.x-a)/(b-a),k.midi});
        out.points.push_back({1.,at(b)});
        return std::make_shared<const NativeF0Curve>(std::move(out));
    }
};
}
