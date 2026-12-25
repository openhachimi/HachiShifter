#pragma once

#include <string_view>
#include <vector>

namespace more::dsp {

    float fastCosine(float radians) noexcept;

    void windowCosineCoefficients(std::string_view name, float out[4]);

    std::vector<float> makeWindow(std::string_view name, int length);

}
