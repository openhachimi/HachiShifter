#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace more::llsm {

    struct ResidualBlock {
        std::vector<float> amplitude;
        std::vector<float> phase;
    };

    struct Residual {
        int nnos = 0;
        int nblk = 0;
        std::vector<int> blockLength;
        std::vector<float> env;
        std::vector<float> blockScale;
        std::vector<ResidualBlock> blocks;
    };

    struct SimpleArray {
        std::vector<float> data;
        int n = 0;
        int tag = 0;
        float offset = 0.0f;
    };

    struct Frame {
        float f0 = 0.0f;
        int nhar = 0;
        int ndim = 0;
        float p8 = 0.0f;
        float p12 = 0.0f;

        float sourceF0 = 0.0f;
        std::vector<float> phase;
        std::vector<float> logAmp;

        float p2d = 0.0f;
        float p2b = 0.0f;
        Residual residual;

        std::optional<SimpleArray> opt;
    };

    struct Parameters {
        int nfrm = 0;
        int nhop = 0;
        int nhar = 0;
        int nhare = 0;
        int nnos = 0;
        float p9 = 0.0f;
        float p10 = 0.0f;
        float p11 = 0.0f;
        float timeStep = 0.0f;
        int nbands = 4;
        std::vector<float> bandBoundaries;
    };

    struct Model {
        float version = 0.0f;
        float duration = 0.0f;
        Parameters params;
        std::vector<Frame> frames;
    };

    constexpr std::size_t arr2CellForHarmonic(int harmonicIndex, int ndim) {
        const auto stride = static_cast<std::size_t>(ndim > 0 ? ndim : 1);
        return static_cast<std::size_t>(harmonicIndex) * stride + (stride - 1);
    }

    inline double arr2CellFrequency(int cell, float f0, int ndim) {
        const double stride = static_cast<double>(ndim > 0 ? ndim : 1);
        return (static_cast<double>(cell) + 1.0) * static_cast<double>(f0) / stride;
    }

}
