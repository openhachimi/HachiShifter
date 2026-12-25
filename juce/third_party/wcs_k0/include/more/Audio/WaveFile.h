#pragma once

#include <cstdint>
#include <vector>

namespace more::audio {

    struct WaveData {
        int sampleRate = 0;
        int channels = 0;
        std::vector<float> samples;
    };

}
