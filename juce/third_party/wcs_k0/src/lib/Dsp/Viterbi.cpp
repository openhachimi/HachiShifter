#include <more/Dsp/Viterbi.h>

#include <cmath>
#include <cstddef>
#include <cstdlib>

namespace more::dsp {

    namespace {

        constexpr float kUnreachable = -3.0e11F;
    }

    std::vector<int> viterbiDecode(const std::vector<std::vector<float>> &emission,
                                   const std::vector<int> &maxJump,
                                   const std::vector<float> &transitionKernel) {
        std::vector<int> path;
        const int frameCount = static_cast<int>(emission.size());
        if (frameCount <= 0 || emission.front().empty()) {
            return path;
        }
        const int stateCount = static_cast<int>(emission.front().size());
        path.assign(static_cast<std::size_t>(frameCount), 0);

        std::vector<float> kernelLog(static_cast<std::size_t>(stateCount), 0.0F);
        for (int d = 0; d < stateCount; ++d) {
            const float value = (d < static_cast<int>(transitionKernel.size()))
                                    ? transitionKernel[static_cast<std::size_t>(d)]
                                    : 1.0F;
            kernelLog[static_cast<std::size_t>(d)] =
                static_cast<float>(value > 0.0F ? std::log(static_cast<double>(value)) : -1.0e30);
        }

        std::vector<std::vector<float>> score(
            static_cast<std::size_t>(frameCount),
            std::vector<float>(static_cast<std::size_t>(stateCount), kUnreachable));
        std::vector<std::vector<int>> back(
            static_cast<std::size_t>(frameCount),
            std::vector<int>(static_cast<std::size_t>(stateCount), 0));

        for (int s = 0; s < stateCount; ++s) {
            score[0][static_cast<std::size_t>(s)] = static_cast<float>(
                std::log(static_cast<double>(emission[0][static_cast<std::size_t>(s)])));
        }

        for (int t = 1; t < frameCount; ++t) {
            const int jump = (t < static_cast<int>(maxJump.size()))
                                 ? maxJump[static_cast<std::size_t>(t)]
                                 : stateCount;
            for (int s = 0; s < stateCount; ++s) {
                double best = static_cast<double>(kUnreachable);
                int bestPrevious = 0;
                for (int p = 0; p < stateCount; ++p) {
                    const int distance = std::abs(s - p);
                    if (distance > jump) {
                        continue;
                    }
                    const double candidate =
                        static_cast<double>(score[static_cast<std::size_t>(t - 1)]
                                                  [static_cast<std::size_t>(p)]) +
                        static_cast<double>(kernelLog[static_cast<std::size_t>(distance)]);
                    if (candidate > best) {
                        best = candidate;
                        bestPrevious = p;
                    }
                }
                score[static_cast<std::size_t>(t)][static_cast<std::size_t>(s)] =
                    static_cast<float>(
                        best + std::log(static_cast<double>(
                                   emission[static_cast<std::size_t>(t)]
                                           [static_cast<std::size_t>(s)])));
                back[static_cast<std::size_t>(t)][static_cast<std::size_t>(s)] = bestPrevious;
            }
        }

        int bestLast = 0;
        double bestScore = static_cast<double>(kUnreachable);
        for (int s = 0; s < stateCount; ++s) {
            const double value = static_cast<double>(
                score[static_cast<std::size_t>(frameCount - 1)][static_cast<std::size_t>(s)]);
            if (value > bestScore) {
                bestScore = value;
                bestLast = s;
            }
        }
        path[static_cast<std::size_t>(frameCount - 1)] = bestLast;
        for (int t = frameCount - 1; t > 0; --t) {
            path[static_cast<std::size_t>(t - 1)] =
                back[static_cast<std::size_t>(t)]
                    [static_cast<std::size_t>(path[static_cast<std::size_t>(t)])];
        }
        return path;
    }

    std::vector<int> voicedStatePath(const std::vector<float> &voicedProbability,
                                     float transitionProbability) {
        std::vector<std::vector<float>> emission(voicedProbability.size());
        for (std::size_t f = 0; f < voicedProbability.size(); ++f) {
            const float p = voicedProbability[f];
            emission[f] = {1.0F - p, p};
        }

        const std::vector<int> maxJump(voicedProbability.size(), 2);

        const std::vector<float> kernel{1.0F - transitionProbability, transitionProbability};
        return viterbiDecode(emission, maxJump, kernel);
    }

}
