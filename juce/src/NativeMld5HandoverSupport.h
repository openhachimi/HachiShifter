#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <span>

namespace hachi
{
// Bounded offline preparation for a three-owner MLD5 handover. These are
// rendered, unweighted owner lanes at 48 kHz, already aligned to the first
// output sample at the handover. Silence is a PCM observation, never a UV test.
// No clock, pitch, PCM or geometry is modified by this planner.
struct NativeMld5HandoverSupport
{
    int endSample=0; // exclusive; unity baseline at and after this frame
    [[nodiscard]] float outgoingShare(int offset) const noexcept
    {
        if(offset<=0||offset>=endSample)return 0.f;
        const auto ramp=[](float t){t=std::clamp(t,0.f,1.f);return t*t*(3.f-2.f*t);};
        return .28f*ramp(offset/480.f)*ramp((endSample-offset)/480.f);
    }
};

[[nodiscard]] inline NativeMld5HandoverSupport planNativeMld5HandoverSupport(
    std::span<const float> outgoing,std::span<const float> bridge,std::span<const float> incoming) noexcept
{
    constexpr int block=240, horizon=12*block, probe=144;
    if(std::min({outgoing.size(),bridge.size(),incoming.size()})<horizon)return {};
    for(const auto lane:{outgoing,bridge,incoming})
        for(float x:lane.first(horizon))if(!std::isfinite(x))return {};
    const auto power=[](std::span<const float> x){double e=0.;for(float v:x)e+=double(v)*v;return e/x.size();};
    if(std::max(power(bridge.first(probe)),power(incoming.first(probe)))>.025*.025)return {};
    bool gap=false;
    for(int i=0;i<horizon;i+=block)
    {
        if(power(incoming.subspan(i,block))>.01*.01)
            return gap&&i>=5*block?NativeMld5HandoverSupport{i-48}:NativeMld5HandoverSupport{};
        if(i>=8*block||power(outgoing.subspan(i,block))<=.04*.04)continue;
        double upper=0.;
        for(int j=i;j<i+block;++j)upper+=std::max(double(bridge[j])*bridge[j],double(incoming[j])*incoming[j]);
        gap=gap||upper<block*.003*.003;
    }
    return {}; // Never keep an outgoing note across an unknown attack / silence.
}
}
