#pragma once

#include <vector>

namespace more::dsp {

    struct BandSpectrumJob {
        const float *signal = nullptr;
        int sampleCount = 0;
        const int *sampleCenters = nullptr;
        int queryCount = 0;
        const float *frequencies = nullptr;
        const float *bandwidths = nullptr;
        int bandCount = 0;
        float **out1 = nullptr;
        float **outMetric1 = nullptr;
        float **out3 = nullptr;
        float **outMetric2 = nullptr;
        const float *nuttall98 = nullptr;
        const float *hanning = nullptr;
        const float *queryX = nullptr;
    };

    void bandSpectrumWorker(const BandSpectrumJob &job);

    const float *nuttall98Coefficients();
    const float *hanningCoefficients();

    struct WindowCoefficients {
        float values[4];
    };

    WindowCoefficients windowTypeFromName(const char *name);

    struct BandSpectrumFrameOutputs {
        std::vector<std::vector<float>> out1;
        std::vector<std::vector<float>> metric1;
        std::vector<std::vector<float>> out3;
        std::vector<std::vector<float>> metric2;
    };

    BandSpectrumFrameOutputs bandSpectrumDispatch(const float *signal, int sampleCount,
                                                  const std::vector<int> &sampleCenters,
                                                  const std::vector<float> &frequencies,
                                                  const std::vector<float> &bandwidths,
                                                  const char *windowA = "nuttall98",
                                                  const char *windowB = "hanning");

}
