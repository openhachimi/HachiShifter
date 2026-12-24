#include <more/Pitch/PitchScoreTable.h>

#include <array>
#include <bit>
#include <cstdint>
#include <span>

#include <more/Pitch/PitchScoreTableData.h>

namespace more::pitch {

    namespace {

        template <std::size_t N>
        std::array<float, N> decode(std::span<const std::uint32_t> words) {
            std::array<float, N> out{};
            for (std::size_t i = 0; i < N; ++i)
                out[i] = std::bit_cast<float>(words[i]);
            return out;
        }

    }

    const float *pitchScoreTable() {
        static const std::array<float, kPitchScoreTableFloats> table =
            decode<kPitchScoreTableFloats>(pitchScoreTableWords());
        return table.data();
    }

    const float *pitchScorePrior() {
        static const std::array<float, kPitchScorePriorFloats> prior =
            decode<kPitchScorePriorFloats>(pitchScorePriorWords());
        return prior.data();
    }

}
