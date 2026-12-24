#pragma once

#include <more/Dsp/RuntimeModel.h>

#include <more/Synth/GrainResynth.h>

namespace more::synth {

    Wavee buildExcitation(int sampleRate, int phaseMode, int loopMode, int trimStart, int trimEnd,
                         const dsp::RuntimeModel &model);

}
