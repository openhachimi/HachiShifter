#pragma once

#include <cstddef>
#include <string_view>
#include <utility>
#include <vector>

namespace more::dsp {

    std::vector<float> buildWarpedFrequencyAxis(float freqStart, float freqEnd, int binCount,
                                                float warpScale);

    std::vector<float> reduceSpectrumToBands(const std::vector<float> &spectrum, int fftSize,
                                             int sampleRate, const std::vector<float> &bandFreqs);

    std::pair<int, int> stftFrameRangeForThread(int frameCount, int threadIndex, int threadCount);

    struct StftContext {
        const float *audio;
        int sampleCount;
        const int *frameOffsets;
        int frameCount;
        const int *frameSteps;
        int windowLength;
        const char *windowName;
        float *outMagnitude;
        float *outPhase;
        float *outThird;
        int flag;
    };

    static_assert(sizeof(StftContext) >= 11 * sizeof(int));

    struct StftFrameExtent {
        int start;
        int count;
    };

    StftFrameExtent stftFrameExtent(const int *frameOffsets, const int *frameSteps, int frame,
                                    int windowLength);

    struct ResidualBandSpectrum {
        std::vector<std::vector<float>> magnitudes;
        int windowLength = 0;
    };

    std::vector<ResidualBandSpectrum> analyzeResidualBandSpectra(
        const std::vector<float> &audio, int sampleRate, const std::vector<float> &bandEdges,
        const std::vector<float> &bandF0, const std::vector<int> &frameOffsets,
        const std::vector<int> &frameSteps);

    struct ResidualSettings {
        int nhare = 4;
        int nnos = 96;
        float windowSeconds = 0.04F;
        float fitUpperHz = 12000.0F;
        float axisUpperHz = 24000.0F;
        float warpParam = 15000.0F;
        std::vector<float> bandEdges{3000.0F, 6000.0F, 12000.0F};
        int nhop = 256;
    };

    struct ResidualBlockData {
        std::vector<float> amplitude;
        std::vector<float> phase;
        float scale = 0.0F;
    };

    struct ResidualAnalysis {
        int fftSize = 0;
        int nnos = 0;
        int bandCount = 0;
        std::vector<std::vector<float>> env;
        std::vector<std::vector<ResidualBlockData>> blocks;
    };

    int residualFftSize(float windowSeconds, int sampleRate);

    std::vector<int> residualFrameWindowLengths(const std::vector<float> &f0, int sampleRate,
                                                int nhop);

    ResidualAnalysis analyzeResidual(const float *audio, int sampleCount, int sampleRate,
                                     const std::vector<int> &frameOffsets,
                                     const std::vector<float> &f0,
                                     const ResidualSettings &settings);

    std::vector<float>
        residualReduceSpectrumToBands(const std::vector<std::vector<float>> &spectrum,
                                      int windowLength, int sampleRate,
                                      const std::vector<float> &bandAxis);

    std::vector<float> residualBandEnvelope(const float *audio, int sampleCount,
                                            const float *bandEdges, int bandCount, int band,
                                            float sampleRate);

    int residualDecimationStride(int sampleRate);

    std::vector<float> residualDecimate(const std::vector<float> &envelope, int stride);

    int residualDecimatedWindowLength(int fftSize, int stride);

    int residualDecimatedBandWindowLength(int windowLength, int stride);

    int residualBandWindowLength(float f0, int sampleRate);

    std::vector<std::vector<float>>
        stftLogMagnitudeFrames(const std::vector<float> &audio, int sampleCount,
                               const std::vector<int> &frameOffsets,
                               const std::vector<int> &frameSteps, int firstFrame, int lastFrame,
                               int windowLength, std::string_view windowName,
                               std::vector<std::vector<float>> *outPhase = nullptr,
                               bool zeroPhaseRotation = false, bool rotateHalf = false,
                               std::vector<float> *outScale = nullptr);

    void placeZeroPhaseFrame(const float *segment, int count, int windowLength, float *buffer);

    void stftGatherFrame(const float *audio, int sampleCount, int frameOffset, int count,
                         float *out);

    float stftMagnitudeFactor(const float *window, int count);

    float stftLogBin(double factor, float magnitude);

    std::vector<float> stftAnalysisWindow(std::string_view name, int length);

    std::vector<std::vector<float>> stftLogMagnitude(const std::vector<float> &signal,
                                                     int startFrame, int frameCount, int hop,
                                                     int analysisWindow, int fftSize,
                                                     int sampleRate,
                                                     std::string_view windowName = {});

}
