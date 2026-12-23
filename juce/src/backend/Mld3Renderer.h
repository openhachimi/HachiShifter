#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <vector>

#include "Mld5Renderer.h"   // for TimeMapPoint

namespace hachi::backend
{
enum class Mld3Mode { crisp, smooth };

// Host controls are sampled on target time; the adapter translates them
// onto the supplied periodic renderer's source-indexed tables.

struct Mld3RenderRequest
{
    const juce::AudioBuffer<float>* input = nullptr;
    double sampleRate = 48'000.0;
    double framePeriodMs = 5.0;
    // True only for the offline export mix (see Mld5RenderRequest::exportMix).
    bool exportMix = false;
    std::vector<float> sourceMidi;
    std::vector<float> targetMidi;
    std::vector<float> formantSemitones;
    std::vector<float> noteGain;
    std::vector<TimeMapPoint> timeMap;
    int targetSamples = 0;
    double referencePitchHz = 440.0;
    Mld3Mode mode = Mld3Mode::crisp;
    // A pre-assembled (splice) buffer uses an identity clock; its unvoiced
    // material still needs the grain transport rather than a mapped read.
    bool forceUvClock = false;
};

// Adapter for the supplied Melodyne 3.2 melodic Case 5 / Case 6 kernels.
class Mld3Renderer final
{
public:
    [[nodiscard]] juce::AudioBuffer<float> render(const Mld3RenderRequest& request) const;
};
} // namespace hachi::backend
