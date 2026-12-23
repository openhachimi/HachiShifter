#pragma once

#include <cstddef>
#include <vector>

namespace more::dsp {

    struct SortedValues {
        std::vector<float> values;
        std::vector<int> indices;
    };

    SortedValues sortValuesWithIndex(const float *values, std::size_t count);

    float median(const float *values, int count);

    std::vector<float> windowedSelectionFilter(const float *values, int count, int mode);

}
