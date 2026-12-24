#pragma once

#include <string_view>
#include <vector>

namespace more::dsp {

    std::vector<std::vector<float>> stftLogMagnitudeFrames(
        const std::vector<float> &audio, int sampleCount, const std::vector<int> &frameOffsets,
        const std::vector<int> &frameSteps, int firstFrame, int lastFrame, int windowLength,
        std::string_view windowName, std::vector<std::vector<float>> *outPhase,
        bool zeroPhaseRotation, bool rotateHalf, std::vector<float> *outScale);

}
