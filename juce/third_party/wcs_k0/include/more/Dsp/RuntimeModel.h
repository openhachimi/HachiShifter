#pragma once

#include <optional>
#include <vector>

#include <more/SpeechModel/LlsmFile.h>

namespace more::dsp {

    struct RuntimeFrame {
        std::vector<float> amplitude;
        std::vector<float> phase;
        llsm::Residual residual;
        std::optional<llsm::SimpleArray> opt;
        float f0 = 0.0f;
    };

    struct RuntimeModel {
        int nfrm = 0;
        int nhop = 0;
        int maxHarmonics = 0;
        int nhare = 0;
        int spectrumLen = 0;
        float warpingCurveParam = 0.0f;
        float paramA = 0.0f;
        float upperFreq = 0.0f;
        float timeStep = 0.0f;
        std::vector<float> bandEdges;
        int bandCount = 0;
        std::vector<RuntimeFrame> frames;
    };

    RuntimeModel lmixToLv0Llsm(const llsm::Model &model);

}
