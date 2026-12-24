#pragma once
#include <array>
#include <functional>
#include <vector>

namespace hachi::wcs_k0 {
// Source memory is borrowed only for render(). All curves start at group time zero.
struct Part {
    const float* pcm = nullptr;
    int samples = 0;
    std::vector<float> sourceSeconds, gain;
    std::vector<float> voiced, formantSemitones;
    // g, MO, ME, Mr, NA, MT, MB, Mo, Mt, Mb, Mg, Mc, MG, MC. Last two are host post-FX.
    std::vector<std::array<float, 14>> controls;
    // Optional overrides: group seconds -> source seconds / linear gain.
    std::function<double(double)> sourceAt, gainAt;
    // K1 analysis input. Measured source Hz sampled on the target control clock.
    std::vector<float> sourceHz;
};
struct Request {
    int sampleRate = 0, outputSamples = 0;
    double stepSeconds = 0.005;
    std::vector<float> f0Hz;
    std::vector<Part> parts;
};
// Synchronous worker-side render. Mono float in/out at sampleRate; throws on errors.
std::vector<float> render(const Request& request);
}
