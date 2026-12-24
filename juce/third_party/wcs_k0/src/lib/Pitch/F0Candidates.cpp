#include <more/Pitch/F0Candidates.h>

#include <algorithm>
#include <cstdlib>
#include <cstdio>
#include <string>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>

#include <more/Dsp/BandFilter.h>
#include <more/Dsp/BandSpectrumWorker.h>
#include <more/Dsp/FastLog.h>
#include <more/Dsp/FirFilter.h>
#include <more/Dsp/FreqAxis.h>
#include <more/Dsp/FastSine.h>
#include <more/Dsp/MovingAverage.h>
#include <more/Dsp/MsvcRand.h>
#include <more/Dsp/Viterbi.h>
#include <more/Dsp/VoicingModel.h>

#include <more/Pitch/F0Track.h>
#include <more/Pitch/PitchScoreTable.h>
#include <more/Pitch/PitchScoreWorker.h>

namespace more::pitch {

    F0CandidateResult estimateF0CandidatesFrom8kSignal(const float *signal8k, int count8k,
                                                       const F0CandidateOptions &options) {
        F0CandidateResult out;
        if (signal8k == nullptr || count8k <= 0 || !(options.mixTime > 0.0F)) {
            return out;
        }

        constexpr float kInv8000 = 0.000125000006F;

        const int frameCount = static_cast<int>(static_cast<double>(count8k) *
                                                static_cast<double>(kInv8000) /
                                                static_cast<double>(options.mixTime));
        if (frameCount <= 0)
            return out;

        std::vector<int> centers(static_cast<std::size_t>(frameCount));
        const double centerStep = static_cast<double>(options.mixTime) * 8000.0;
        for (int f = 0; f < frameCount; ++f) {
            centers[static_cast<std::size_t>(f)] =
                static_cast<int>(static_cast<double>(f) * centerStep);
        }

        std::vector<float> bandFrequencies(36);
        for (int band = 0; band < 36; ++band) {
            const float exponent = static_cast<float>(band) * 0.0399411432F + 1.60205996F;

            bandFrequencies[static_cast<std::size_t>(band)] = static_cast<float>(
                std::pow(10.0, static_cast<double>(exponent)) * (1.0 / 8000.0));
        }

        dsp::BandSpectrumFrameOutputs bands =
            dsp::bandSpectrumDispatch(signal8k, count8k, centers, bandFrequencies, bandFrequencies);
        if (static_cast<int>(bands.out1.size()) != frameCount)
            return out;

        const auto toDecibels = [](std::vector<std::vector<float>> &rows) {
            for (auto &row : rows) {
                for (float &value : row) {
                    if (value < static_cast<float>(1e-10))
                        value = static_cast<float>(1e-10);
                    value = static_cast<float>(8.685889988860346 *
                                               static_cast<double>(fastLnScore(value)));
                }
            }
        };
        toDecibels(bands.out1);
        toDecibels(bands.out3);

        std::vector<PitchScoreBandModel> models(static_cast<std::size_t>(kPitchScoreTableBandCount));
        for (int band = 0; band < kPitchScoreTableBandCount; ++band) {
            models[static_cast<std::size_t>(band)] =
                buildPitchScoreBandModel(pitchScoreTable(), kPitchScoreTableBandCount, band);
        }

        const std::vector<float> channelFreqs = channelFrequencies(128);

        out.scoreRows.assign(static_cast<std::size_t>(frameCount),
                             std::vector<float>(128, 0.0F));
        out.frequencies = channelFreqs;

        std::vector<const float *> out1Rows(static_cast<std::size_t>(frameCount));
        std::vector<const float *> metric1Rows(static_cast<std::size_t>(frameCount));
        std::vector<const float *> out3Rows(static_cast<std::size_t>(frameCount));
        std::vector<const float *> metric2Rows(static_cast<std::size_t>(frameCount));
        std::vector<float *> scoreRowPointers(static_cast<std::size_t>(frameCount));
        for (int f = 0; f < frameCount; ++f) {
            out1Rows[static_cast<std::size_t>(f)] = bands.out1[static_cast<std::size_t>(f)].data();
            metric1Rows[static_cast<std::size_t>(f)] =
                bands.metric1[static_cast<std::size_t>(f)].data();
            out3Rows[static_cast<std::size_t>(f)] = bands.out3[static_cast<std::size_t>(f)].data();
            metric2Rows[static_cast<std::size_t>(f)] =
                bands.metric2[static_cast<std::size_t>(f)].data();
            scoreRowPointers[static_cast<std::size_t>(f)] =
                out.scoreRows[static_cast<std::size_t>(f)].data();
        }

        PitchScoreJob job;
        job.frequencyAxis = channelFreqs.data();
        job.channelCount = 128;
        job.out1 = out1Rows.data();
        job.metric1 = metric1Rows.data();
        job.out3 = out3Rows.data();
        job.metric2 = metric2Rows.data();
        job.frameCount = frameCount;
        job.bandCount = kPitchScoreTableBandCount;
        job.bands = models.data();
        job.prior = pitchScorePrior();
        job.scoreRows = scoreRowPointers.data();
        pitchScoreWorker(job);

        if (options.subharmonicWeight > 0.0F) {
            std::vector<float> exponential(static_cast<std::size_t>(frameCount));
            const float timeScale = 2.0F / options.mixTime;
            for (int channel = 0; channel < 128; ++channel) {
                const float radius =
                    (options.subharmonicWeight / channelFreqs[static_cast<std::size_t>(channel)]) *
                    timeScale;

                const int halfSpan = static_cast<int>(radius);
                for (int f = 0; f < frameCount; ++f) {
                    exponential[static_cast<std::size_t>(f)] = dsp::fastExpFromLog2(
                        out.scoreRows[static_cast<std::size_t>(f)][static_cast<std::size_t>(channel)] *
                        1.44269502F);
                }
                const std::vector<float> smoothed = dsp::movingAverage(exponential, radius * 0.5F);

                if (halfSpan < frameCount - halfSpan) {
                    for (int f = halfSpan; f < frameCount - halfSpan; ++f) {
                        out.scoreRows[static_cast<std::size_t>(f)][static_cast<std::size_t>(channel)] =
                            fastLnScore(smoothed[static_cast<std::size_t>(f)]);
                    }
                }
            }
        }

        const std::vector<int> track =
            refinedF0Track(out.scoreRows, options.f0Min, options.f0Max, options.mixTime,
                           options.transitionWidth);
        if (static_cast<int>(track.size()) != frameCount)
            return out;

        std::vector<float> trackFrequency(static_cast<std::size_t>(frameCount), 0.0F);

        for (int f = 0; f < frameCount; ++f) {
            const int channel = track[static_cast<std::size_t>(f)];
            float position = static_cast<float>(channel);
            if (channel != 127 && channel > 0) {
                dsp::parabolaVertexOffset(out.scoreRows[static_cast<std::size_t>(f)].data(), channel,
                                     &position);
            }

            const int base = static_cast<int>(std::floor(position));
            if (base != 127) {
                trackFrequency[static_cast<std::size_t>(f)] =
                    channelFreqs[static_cast<std::size_t>(base)] +
                    (channelFreqs[static_cast<std::size_t>(base + 1)] -
                     channelFreqs[static_cast<std::size_t>(base)]) *
                        (position - static_cast<float>(base));
            } else {
                trackFrequency[static_cast<std::size_t>(f)] = channelFreqs[127];
            }
        }

        const std::vector<float> voicedInput = voicedInputFromTrack(out.scoreRows, track);

        if (options.suppressSubharmonics != 0) {

            out.f0 = trackFrequency;
        } else {
            std::vector<float> voicedProbabilities(static_cast<std::size_t>(frameCount), 0.0F);

            const float transitionProbability = options.mixTime / options.transitionScale;

            float kernelProbability = transitionProbability;
            if (options.biasedMode != 0) {
                voicedProbabilities = dsp::voicedProbabilityTrack(voicedInput, transitionProbability, 5,
                                                             -2.0F, 1.0F, &kernelProbability);

                if (options.initialMean != 0.0F || options.initialVariance != 0.0F)
                    return out;
            } else {

                std::vector<float> entropy(static_cast<std::size_t>(frameCount), 0.0F);
                for (int f = 0; f < frameCount; ++f) {
                    entropy[static_cast<std::size_t>(f)] = dsp::frameEntropyDeficit(
                        out.scoreRows[static_cast<std::size_t>(f)].data(), 128);
                }
                for (int f = 0; f < frameCount; ++f) {
                    voicedProbabilities[static_cast<std::size_t>(f)] = dsp::voicedProbability(
                        entropy[static_cast<std::size_t>(f)], options.initialMean,
                        options.initialVariance, false);
                }
            }

            const std::vector<int> state = dsp::voicedStatePath(voicedProbabilities, kernelProbability);
            out.f0.resize(static_cast<std::size_t>(frameCount), 0.0F);
            for (int f = 0; f < frameCount; ++f) {
                out.f0[static_cast<std::size_t>(f)] =
                    static_cast<float>(state[static_cast<std::size_t>(f)]) *
                    trackFrequency[static_cast<std::size_t>(f)];
            }
        }

        out.entropyDeficit.resize(static_cast<std::size_t>(frameCount), 0.0F);
        for (int f = 0; f < frameCount; ++f) {
            out.entropyDeficit[static_cast<std::size_t>(f)] = dsp::frameEntropyDeficit(
                out.scoreRows[static_cast<std::size_t>(f)].data(), 128);
        }

        return out;
    }

    F0CandidateResult estimateF0Candidates(const float *samples, int sampleCount, int sampleRate,
                                           const F0CandidateOptions &options,
                                           unsigned int *rngState) {
        F0CandidateResult out;
        if (samples == nullptr || sampleCount <= 0 || sampleRate <= 0 ||
            !(options.mixTime > 0.0F)) {
            return out;
        }

        int count8k = sampleCount;
        const std::vector<float> signal8k = dsp::designLowpassWindowed(
            samples, sampleCount, 8000.0F / static_cast<float>(sampleRate), &count8k);
        if (count8k <= 0 || static_cast<int>(signal8k.size()) < count8k)
            return out;

        const PeriodicityFrontEnd front = periodicityFrontEnd(
            signal8k.data(), count8k, options.f0Min, options.noiseThreshold, 0U, rngState);
        if (static_cast<int>(front.signal.size()) < count8k)
            return out;

        return estimateF0CandidatesFrom8kSignal(front.signal.data(), count8k, options);
    }

}
