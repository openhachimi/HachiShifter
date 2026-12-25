#pragma once

#include <span>
#include <vector>

#include <more/SpeechModel/LlsmFile.h>

namespace more::synth {

    struct Wavee {
        std::vector<float> samples;
        std::vector<float> componentA;
        std::vector<float> componentB;
        int length = 0;
        float sampleRate = 0.0f;
        std::vector<int> schedule;
    };

    std::vector<float> grainResynthesize(const Wavee &wave, const llsm::Model &model,
                                         std::span<const float> src, float blend);

    std::vector<float> synthesizeWavee(const Wavee &wave, const llsm::Model &model);

}
