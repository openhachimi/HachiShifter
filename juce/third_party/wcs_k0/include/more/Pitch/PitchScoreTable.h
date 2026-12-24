#pragma once

namespace more::pitch {

    constexpr int kPitchScoreTableBandFloats = 688;
    constexpr int kPitchScoreTableBandCount = 36;
    constexpr int kPitchScoreTableFloats =
        kPitchScoreTableBandFloats * kPitchScoreTableBandCount;
    constexpr int kPitchScorePriorFloats = 128;

    const float *pitchScoreTable();

    const float *pitchScorePrior();

}
