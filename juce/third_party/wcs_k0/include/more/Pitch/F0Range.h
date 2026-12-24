#pragma once

#include <vector>

#include <more/Pitch/F0Refine.h>

namespace more::pitch {

    std::vector<float> estimateF0Range(const pitch::PitchRange &range, const float *samples,
                                       int sampleCount, int sampleRate, int *frameCountOut);

}
