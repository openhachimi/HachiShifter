#pragma once

#include "RenderService.h"

namespace hachi::backend
{
// Source waveform on its native clock. All control lanes are on the target
// clock, as in makeRenderRequest. This renderer never quantises pitch to notes.
class PsolaRenderer final
{
public:
    static constexpr auto implementationId = "psola-pulse-ola-v1";
    static juce::AudioBuffer<float> render(const juce::AudioBuffer<float>& source,
        double rate, int samples, Mld5FileRenderRequest& request,
        juce::AudioBuffer<float>* noise, bool preserve, const std::function<bool()>& cancelled);
};
}
