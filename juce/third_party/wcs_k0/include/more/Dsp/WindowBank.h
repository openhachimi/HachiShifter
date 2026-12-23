#pragma once

#include <vector>

namespace more::dsp {

    struct WindowBank {
        float center = 0.0F;
        int length = 0;
        std::vector<float> real;
        std::vector<float> imag;
        std::vector<float> dReal;
        std::vector<float> dImag;
    };

    WindowBank allocWindowBank(float center, float bandwidth);

    double windowBankMetric(const WindowBank &bank, const float *signal, int offset);

}
