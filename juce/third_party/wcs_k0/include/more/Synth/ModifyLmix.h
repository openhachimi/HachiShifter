#pragma once

#include <vector>

#include <more/SpeechModel/LlsmFile.h>
#include <more/Pitch/ShiftPitchFrame.h>

namespace more::synth {

    llsm::Model resampleFrameTimeline(const llsm::Model &model, const std::vector<float> &positions,
                                      int outputFrames, int hop, float outputTimeStep);

    float blendPhase(float current, float next, double weight);

    void applyBandFloor(llsm::Model &model, const std::vector<float> &targetF0, int sampleRate,
                        float f31, const float* frameStrength=nullptr);

    void shiftPitchRuns(llsm::Model &model, const std::vector<float> &targetF0,
                        const pitch::ShiftPitchParams &params);

}
