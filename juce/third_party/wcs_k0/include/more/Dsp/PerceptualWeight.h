#ifndef MORE_DSP_PERCEPTUALWEIGHT_H
#define MORE_DSP_PERCEPTUALWEIGHT_H

#include <cstddef>
#include <vector>

namespace more::dsp {

    struct ResonatorParams {
        float invF0 = 0.0F;
        float upper = 0.0F;
        float bandwidth = 0.0F;
        float lower = 0.0F;
        float scale = 1.0F;
    };

    ResonatorParams designResonator(float p8, float invF0, float scale = 1.0F);

    void weightingBlockAt(const float block[16], const std::vector<double> &freqHz,
                          std::vector<double> &out, std::vector<double> *phaseOut = nullptr);

    std::vector<float> weightingBlock(float invF0, float upperCorner, float bandwidth,
                                      float lowerCorner, float outputGain, const float *freqGrid,
                                      int pointCount, float *phaseOut);

    struct WeightingCandidateTable {
        std::vector<std::vector<float>> rows;
        std::vector<float> candidates;
        int rowLength = 0;
        int rowCount = 0;
    };

    WeightingCandidateTable buildWeightingCandidateTable(const float *p8Candidates, int rowCount,
                                                         int rowLength = 80);

    float estimateWeightingParamForFrame(const WeightingCandidateTable &table,
                                         const float *amplitudes, int nhar, float f0,
                                         const float *axis, int axisCount, const float *w3Curve);

    struct WeightingFrameInput {
        float f0 = 0.0F;
        int nhar = 0;
        const float *amplitudes = nullptr;
    };

    std::vector<float> buildWeightingEstimateCurve(const std::vector<WeightingFrameInput> &frames,
                                                   const WeightingCandidateTable &table,
                                                   const float *axis, int axisCount,
                                                   const float *w3Curve);

    void smoothWeightingEstimates(std::vector<float> &estimates);

}

#endif
