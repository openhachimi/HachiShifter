#pragma once

#include <vector>

namespace more::wave_analysis {

    void lv1EnvelopeResidual(float *env, const float *ratio, int nhar, float f0,
                             const float *freqAxis, int axisCount);

    float lv1FastLn(float value);

    struct Lv1FrameInput {
        float f0 = 0.0F;
        int nhar = 0;
        const float *amplitudes = nullptr;
        const float *phases = nullptr;
        const float *bandEnvelope = nullptr;
    };

    struct Lv1Settings {
        int fftSize = 2048;
        int sampleRate = 44100;
        int nnos = 96;
        float warpParam = 15000.0F;
        float upperFreq = 24000.0F;
    };

    struct Lv1Result {
        std::vector<float> axis;
        float axisMax = 0.0F;
        std::vector<std::vector<float>> row0;
        std::vector<std::vector<float>> row1;
        std::vector<std::vector<float>> row2;
    };

    Lv1Result lv1Analyze(const std::vector<Lv1FrameInput> &frames, const std::vector<float> &p8,
                         const Lv1Settings &settings);

}
