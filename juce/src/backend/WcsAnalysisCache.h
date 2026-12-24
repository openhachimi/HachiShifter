#pragma once
#include "NativeAnalysisCache.h"
#include <cmath>

// Binary source-model fields only. Neither C structs (pointers/padding) nor
// host objects are persisted. Use the same schema and checks in both directions.
namespace hachi::wcs_cache {
struct Load {
    static constexpr bool reading = true;
    acache::Reader& input;
    template<class T> bool scalar(T& v) { return input.get(v); }
    bool raw(float* p, size_t n) { return input.raw(p, n * sizeof(float)); }
};
struct Store {
    static constexpr bool reading = false;
    acache::Writer& output;
    template<class T> bool scalar(T& v) { output.put(v); return true; }
    bool raw(float* p, size_t n) { output.raw(p, n * sizeof(float)); return true; }
};

template<class IO>
bool number(IO io, float& v, float low, float high) {
    return io.scalar(v) && std::isfinite(v) && v >= low && v <= high;
}

template<class IO>
bool array(IO io, float* p, int n, float limit = 1.e8f) {
    if (n == 0) return true;
    if (n < 0 || !p || !io.raw(p, size_t(n))) return false;
    for (int i = 0; i < n; ++i)
        if (!std::isfinite(p[i]) || std::abs(p[i]) > limit) return false;
    return true;
}

template<class IO>
bool array(IO io, std::vector<float>& v, int n, float limit = 1.e8f) {
    if (n < 0) return false;
    if constexpr (IO::reading) v.resize(size_t(n));
    return v.size() == size_t(n) && array(io, v.data(), n, limit);
}
}
