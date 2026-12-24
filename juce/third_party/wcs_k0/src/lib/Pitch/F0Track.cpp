#include <more/Pitch/F0Track.h>

#include <algorithm>
#include <cmath>
#include <cstddef>

#include <more/Dsp/Viterbi.h>

namespace more::pitch {

    namespace {

        constexpr float kFrequencyBase = 1.6020599603652954F;
        constexpr float kFrequencyStep = 0.011007402092218399F;
        constexpr float kInputFloor = -4.78000021F;
        constexpr float kJumpScale = 5.0F;
    }

    std::vector<float> channelFrequencies(int channelCount) {
        std::vector<float> frequencies(static_cast<std::size_t>(std::max(channelCount, 0)));
        for (int i = 0; i < channelCount; ++i) {

            const float exponent =
                static_cast<float>(static_cast<double>(i) * static_cast<double>(kFrequencyStep) +
                                   static_cast<double>(kFrequencyBase));
            frequencies[static_cast<std::size_t>(i)] =
                static_cast<float>(std::pow(10.0, static_cast<double>(exponent)));
        }
        return frequencies;
    }

    std::vector<float> gaussianTransitionKernel(float sigma, int stateCount) {
        std::vector<float> kernel(static_cast<std::size_t>(std::max(stateCount, 0)), 0.0F);
        if (stateCount <= 0 || !(sigma > 0.0F)) {
            return kernel;
        }
        double total = 0.0;
        for (int d = 0; d < stateCount; ++d) {
            const double scaled = static_cast<double>(d) / static_cast<double>(sigma);
            const double value = std::exp(-0.5 * scaled * scaled);
            kernel[static_cast<std::size_t>(d)] = static_cast<float>(value);
            total += value;
        }
        for (int d = 0; d < stateCount; ++d) {
            kernel[static_cast<std::size_t>(d)] =
                static_cast<float>(static_cast<double>(kernel[static_cast<std::size_t>(d)]) / total);
        }
        return kernel;
    }

    std::vector<int> refinedF0Track(const std::vector<std::vector<float>> &scoreRows, float f0Min,
                                    float f0Max, float mixTime, float arg8) {
        std::vector<int> track;
        if (scoreRows.empty()) {
            return track;
        }
        const std::vector<float> frequencies = channelFrequencies(128);

        int lower = 0;
        while (lower < 128 && frequencies[static_cast<std::size_t>(lower)] < f0Min) {
            ++lower;
        }
        int upper = 0;
        while (upper < 128 && frequencies[static_cast<std::size_t>(upper)] < f0Max) {
            ++upper;
        }
        lower = std::min(lower, 127);
        upper = std::min(std::max(upper, lower + 1), 128);
        const int stateCount = upper - lower;

        const double logRange = std::log10(static_cast<double>(f0Max)) -
                                std::log10(static_cast<double>(f0Min));
        const double sigma = static_cast<double>(mixTime) * 128.0 *
                             static_cast<double>(arg8) / logRange;

        std::vector<std::vector<float>> emission(scoreRows.size());
        for (std::size_t frame = 0; frame < scoreRows.size(); ++frame) {
            emission[frame].resize(static_cast<std::size_t>(stateCount));
            for (int state = 0; state < stateCount; ++state) {
                const float value = scoreRows[frame][static_cast<std::size_t>(lower + state)];

                emission[frame][static_cast<std::size_t>(state)] =
                    static_cast<float>(std::exp(static_cast<double>(value)));
            }
        }
        const int jump = static_cast<int>(kJumpScale * static_cast<float>(sigma));
        const std::vector<int> maxJump(scoreRows.size(), jump);
        const std::vector<float> kernel =
            gaussianTransitionKernel(static_cast<float>(sigma), stateCount);

        track = dsp::viterbiDecode(emission, maxJump, kernel);
        for (int &value : track) {
            value += lower;
        }
        return track;
    }

    std::vector<float> voicedInputFromTrack(const std::vector<std::vector<float>> &scoreRows,
                                            const std::vector<int> &track) {
        const std::size_t frames = std::min(scoreRows.size(), track.size());
        std::vector<float> values(frames, kInputFloor);
        for (std::size_t frame = 0; frame < frames; ++frame) {
            const int channel = track[frame];
            if (channel >= 0 && channel < static_cast<int>(scoreRows[frame].size())) {
                values[frame] = std::max(scoreRows[frame][static_cast<std::size_t>(channel)],
                                         kInputFloor);
            }
        }
        return values;
    }

}
