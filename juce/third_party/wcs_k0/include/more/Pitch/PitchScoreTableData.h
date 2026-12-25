#pragma once

#include <cstdint>
#include <span>

namespace more::pitch {

    std::span<const std::uint32_t> pitchScoreTableWords();

    std::span<const std::uint32_t> pitchScorePriorWords();

}
