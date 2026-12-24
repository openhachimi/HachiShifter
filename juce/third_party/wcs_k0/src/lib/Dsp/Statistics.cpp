#include <more/Dsp/Statistics.h>

#include <algorithm>
#include <vector>

namespace more::dsp {

    SortedValues sortValuesWithIndex(const float *values, std::size_t count) {
        SortedValues out;
        if (values == nullptr || count == 0) {
            return out;
        }
        std::vector<std::size_t> order(count);
        for (std::size_t i = 0; i < count; ++i) {
            order[i] = i;
        }

        std::stable_sort(order.begin(), order.end(), [values](std::size_t a, std::size_t b) {
            return values[a] < values[b];
        });

        out.values.resize(count);
        out.indices.resize(count);
        for (std::size_t i = 0; i < count; ++i) {
            out.values[i] = values[order[i]];
            out.indices[i] = static_cast<int>(order[i]);
        }
        return out;
    }

    float median(const float *values, int count) {
        if (values == nullptr || count <= 0) {
            return 0.0F;
        }

        std::vector<float> copy(values, values + count);
        const int middle = count / 2;
        if (count % 2 == 1) {

            std::nth_element(copy.begin(), copy.begin() + middle, copy.end());
            return copy[static_cast<std::size_t>(middle)];
        }

        const int lower = middle - 1;
        std::nth_element(copy.begin(), copy.begin() + lower, copy.end());
        const float low = copy[static_cast<std::size_t>(lower)];
        std::nth_element(copy.begin() + lower + 1, copy.begin() + middle, copy.end());
        const float high = copy[static_cast<std::size_t>(middle)];
        return (low + high) * 0.5F;
    }

    std::vector<float> windowedSelectionFilter(const float *values, int count, int mode) {
        std::vector<float> out;
        if (values == nullptr || count <= 0 || mode <= 0) {
            return out;
        }
        out.assign(static_cast<std::size_t>(count), 0.0F);
        const int half = mode / 2;

        for (int i = 0; i < half && i < count; ++i) {
            out[static_cast<std::size_t>(i)] = median(values, i + 1);
        }

        for (int i = half; i < count - half; ++i) {
            out[static_cast<std::size_t>(i)] = median(values + i - half, mode);
        }

        for (int i = count - half; i < count; ++i) {
            if (i < 0) {
                continue;
            }
            out[static_cast<std::size_t>(i)] = median(values + i, count - i);
        }
        return out;
    }

}
