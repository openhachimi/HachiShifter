#pragma once

#include <cstddef>
#include <vector>

namespace more::dsp {

    struct Partial {
        float frequency = 0.0f;
        float amplitude = 0.0f;
        float phase = 0.0f;
    };

    std::vector<float> additiveSynth(const Partial *partials, std::size_t count, int sampleRate,
                                     std::size_t outLen);

    std::vector<float> additiveSynth(const float *frequency, const float *amplitude,
                                     const float *phase, std::size_t count, int sampleRate,
                                     std::size_t outLen);

    std::vector<float> additiveSynth(const float *frequency, const float *amplitude,
                                     const float *amplitudeEnd, const float *phase,
                                     std::size_t count, int sampleRate, std::size_t outLen);

}
