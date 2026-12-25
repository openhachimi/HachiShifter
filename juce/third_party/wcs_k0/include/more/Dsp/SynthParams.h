#pragma once

#include <vector>

namespace more::dsp {

    struct SynthParams {
        int hop = 0;
        int maxHarmonics = 0;
        int noiseBandCount = 0;
        int unknown0C = 0;
        int unknown10 = 0;
        int unknown14 = 0;
        int unknown18 = 0;
        int unknown1C = 0;
        float unknown20 = 0.0f;
        float warpingCurveParam = 0.0f;
        float windowLengthSec = 0.0f;
        float maxHarmonicHz = 0.0f;
        float unsetSentinel = 0.0f;
        std::vector<float> bandEdges;
        int bandCount = 0;
        int sampleRate = 0;
        int unknown40 = 0;
        int unknown44 = 0;
        int unknown48 = 0;
        int unknown4C = 0;
    };

    void initSynthParams(SynthParams &params, int bandCount);

}
