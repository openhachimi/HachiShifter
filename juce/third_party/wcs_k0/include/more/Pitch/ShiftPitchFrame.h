#pragma once

#include <optional>
#include <vector>

#include <more/SpeechModel/LlsmFile.h>

namespace more::pitch {

    struct ShiftPitchParams {

        float formantKnee = 0.0F;

        float p8Offset = 0.0F;
        float opening = 0.0F;
        struct Voice { float opening, tension, breath; };
        const Voice* voice = nullptr;

        float residualGain = 0.0F;

        float noiseGain = 0.0F;

        float curveScale = 0.0F;

        float formantGain = 0.0F;

        int loudnessPreservation = 1;

    };

    struct ShiftPitchResult {
        int bandCount = 0;
        float loudness = 0.0F;
        float curveGain = 0.0F;
        std::vector<float> bands;
    };

    std::optional<ShiftPitchResult> shiftPitchFrame(llsm::Frame &frame,
                                                   const ShiftPitchParams &params,
                                                   const float *bandEdges, float targetF0,
                                                   const ShiftPitchResult *reference = nullptr);

}
