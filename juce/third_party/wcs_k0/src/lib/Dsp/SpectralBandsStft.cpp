#include <more/Dsp/SpectralBandsStft.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <stdexcept>
#include <string_view>
#include <utility>
#include <vector>

#include <more/Dsp/SpectralBands.h>

#include <more/Dsp/Window.h>

namespace more::dsp {

    namespace {

        void fftRadix2(std::vector<double> *re, std::vector<double> *im, bool inverse) {
            const auto n = static_cast<int>(re->size());
            for (int i = 1, j = 0; i < n; ++i) {
                int bit = n >> 1;
                for (; j & bit; bit >>= 1)
                    j ^= bit;
                j ^= bit;
                if (i < j) {
                    std::swap((*re)[static_cast<std::size_t>(i)],
                              (*re)[static_cast<std::size_t>(j)]);
                    std::swap((*im)[static_cast<std::size_t>(i)],
                              (*im)[static_cast<std::size_t>(j)]);
                }
            }
            for (int len = 2; len <= n; len <<= 1) {
                const double angle = 2.0 * 3.14159265358979323846 / len * (inverse ? 1.0 : -1.0);
                for (int i = 0; i < n; i += len) {
                    for (int k = 0; k < len / 2; ++k) {
                        const double wr = std::cos(angle * k);
                        const double wi = std::sin(angle * k);
                        const int a = i + k;
                        const int b = i + k + len / 2;
                        const double xr = (*re)[static_cast<std::size_t>(b)] * wr -
                                          (*im)[static_cast<std::size_t>(b)] * wi;
                        const double xi = (*re)[static_cast<std::size_t>(b)] * wi +
                                          (*im)[static_cast<std::size_t>(b)] * wr;
                        (*re)[static_cast<std::size_t>(b)] =
                            (*re)[static_cast<std::size_t>(a)] - xr;
                        (*im)[static_cast<std::size_t>(b)] =
                            (*im)[static_cast<std::size_t>(a)] - xi;
                        (*re)[static_cast<std::size_t>(a)] += xr;
                        (*im)[static_cast<std::size_t>(a)] += xi;
                    }
                }
            }
        }

    }

    std::pair<int, int> stftFrameRangeForThread(int frameCount, int threadIndex, int threadCount) {

        if (threadCount <= 0) {
            return {0, 0};
        }
        int chunk = frameCount / threadCount;
        int rem = frameCount % threadCount;
        if (threadIndex < rem) {
            chunk += 1;
            rem = 0;
        }
        const int begin = threadIndex * chunk + rem;
        return {begin, begin + chunk};
    }

    StftFrameExtent stftFrameExtent(const int *frameOffsets, const int *frameSteps, int frame,
                                    int windowLength) {

        StftFrameExtent extent{0, 0};
        if (frameOffsets == nullptr || frameSteps == nullptr) {
            return extent;
        }
        extent.start = frameOffsets[frame];
        const int step = frameSteps[frame];
        extent.count = (windowLength <= step) ? windowLength : step;
        return extent;
    }

    void placeZeroPhaseFrame(const float *segment, int count, int windowLength, float *buffer) {

        if (segment == nullptr || buffer == nullptr || count <= 0 || windowLength <= 0) {
            return;
        }
        const int half = count / 2;
        for (int i = 0; i < half; ++i) {
            buffer[i] = segment[half + i];
            const int tail = windowLength - half + i;
            if (tail >= 0 && tail < windowLength) {
                buffer[tail] = segment[i];
            }
        }
    }

    void stftTransformArbitrary(std::vector<double> *re, std::vector<double> *im) {
        const std::size_t n = re->size();
        if (n == 0 || (n & (n - 1)) == 0) {
            fftRadix2(re, im, false);
            return;
        }

        std::vector<double> outRe(n, 0.0);
        std::vector<double> outIm(n, 0.0);
        for (std::size_t k = 0; k < n; ++k) {
            double sumRe = 0.0;
            double sumIm = 0.0;
            for (std::size_t t = 0; t < n; ++t) {
                const double angle =
                    -6.283185307179586 * static_cast<double>((k * t) % n) / static_cast<double>(n);
                const double c = std::cos(angle);
                const double s = std::sin(angle);
                const double xr = (*re)[t];
                const double xi = (*im)[t];
                sumRe += xr * c - xi * s;
                sumIm += xr * s + xi * c;
            }
            outRe[k] = sumRe;
            outIm[k] = sumIm;
        }
        re->swap(outRe);
        im->swap(outIm);
    }

    std::vector<std::vector<float>> stftLogMagnitudeFrames(
        const std::vector<float> &audio, int sampleCount, const std::vector<int> &frameOffsets,
        const std::vector<int> &frameSteps, int firstFrame, int lastFrame, int windowLength,
        std::string_view windowName, std::vector<std::vector<float>> *outPhase,
        bool zeroPhaseRotation, bool rotateHalf, std::vector<float> *outScale) {
        if (windowLength <= 0 || lastFrame <= firstFrame) {
            return {};
        }

        const int available = static_cast<int>(std::min(frameOffsets.size(), frameSteps.size()));
        if (firstFrame < 0) {
            firstFrame = 0;
        }
        if (lastFrame > available) {
            lastFrame = available;
        }
        if (lastFrame <= firstFrame) {
            return {};
        }

        const int bins = windowLength / 2 + 1;
        std::vector<std::vector<float>> out(
            static_cast<std::size_t>(lastFrame - firstFrame),
            std::vector<float>(static_cast<std::size_t>(bins), 0.0F));

        std::vector<std::vector<float>> phase;
        if (outPhase != nullptr) {
            phase.assign(static_cast<std::size_t>(lastFrame - firstFrame),
                         std::vector<float>(static_cast<std::size_t>(bins), 0.0F));
        }

        std::vector<double> re(static_cast<std::size_t>(windowLength), 0.0);
        std::vector<double> im(static_cast<std::size_t>(windowLength), 0.0);

        for (int frame = firstFrame; frame < lastFrame; ++frame) {
            const StftFrameExtent extent =
                stftFrameExtent(frameOffsets.data(), frameSteps.data(), frame, windowLength);

            const std::vector<float> window = stftAnalysisWindow(windowName, extent.count);
            const float factor = stftMagnitudeFactor(window.data(), extent.count);

            std::fill(re.begin(), re.end(), 0.0);
            std::fill(im.begin(), im.end(), 0.0);

            const int scaleShift = 0;
            std::vector<float> segment(static_cast<std::size_t>(extent.count), 0.0F);
            for (int i = 0; i < extent.count; ++i) {
                const int at = zeroPhaseRotation ? extent.start + i - extent.count / 2 - scaleShift
                                                 : extent.start + i - scaleShift;
                segment[static_cast<std::size_t>(i)] =
                    (at >= 0 && at < sampleCount) ? audio[static_cast<std::size_t>(at)] : 0.0F;
            }

            float accumulator = 0.0F;
            for (int i = 0; i < extent.count; ++i) {
                accumulator = accumulator + segment[static_cast<std::size_t>(i)];
            }
            const float mean = accumulator / static_cast<float>(extent.count);
            if (outScale != nullptr) {
                float minimum = segment.empty() ? 0.0F : segment[0];
                for (int i = 1; i < extent.count; ++i) {
                    if (segment[static_cast<std::size_t>(i)] < minimum) {
                        minimum = segment[static_cast<std::size_t>(i)];
                    }
                }
                (*outScale)[static_cast<std::size_t>(frame - firstFrame)] = minimum;
            }
            for (int i = 0; i < extent.count; ++i) {
                segment[static_cast<std::size_t>(i)] =
                    (segment[static_cast<std::size_t>(i)] - mean) *
                    window[static_cast<std::size_t>(i)];
            }

            if (zeroPhaseRotation || rotateHalf) {
                std::vector<float> placed(static_cast<std::size_t>(windowLength), 0.0F);
                placeZeroPhaseFrame(segment.data(), extent.count, windowLength, placed.data());
                for (int i = 0; i < windowLength; ++i) {
                    re[static_cast<std::size_t>(i)] =
                        static_cast<double>(placed[static_cast<std::size_t>(i)]);
                }
            } else {
                for (int i = 0; i < extent.count && i < windowLength; ++i) {
                    re[static_cast<std::size_t>(i)] =
                        static_cast<double>(segment[static_cast<std::size_t>(i)]);
                }
            }

            stftTransformArbitrary(&re, &im);

            const std::size_t row = static_cast<std::size_t>(frame - firstFrame);
            std::vector<float> wrapped;
            if (outPhase != nullptr) {
                wrapped.resize(static_cast<std::size_t>(bins), 0.0F);
            }
            for (int k = 0; k < bins; ++k) {
                const double real = re[static_cast<std::size_t>(k)];
                const double imag = im[static_cast<std::size_t>(k)];
                const float magnitude = static_cast<float>(std::sqrt(real * real + imag * imag));
                out[row][static_cast<std::size_t>(k)] = stftLogBin(factor, magnitude);
                if (outPhase != nullptr) {
                    wrapped[static_cast<std::size_t>(k)] =
                        static_cast<float>(std::atan2(imag, real));
                }
            }
            if (outPhase != nullptr) {

                constexpr double kPi = 3.14159265358979323846;
                constexpr double kTwoPi = 6.28318530717958647692;
                phase[row][0] = wrapped[0];
                for (int k = 1; k < bins; ++k) {
                    const double delta =
                        static_cast<double>(wrapped[static_cast<std::size_t>(k)]) -
                        static_cast<double>(wrapped[static_cast<std::size_t>(k - 1)]);
                    double correction = 0.0;
                    if (!(std::fabs(delta) <= kPi)) {
                        correction = (wrapped[static_cast<std::size_t>(k - 1)] <
                                      wrapped[static_cast<std::size_t>(k)])
                                         ? kTwoPi
                                         : -kTwoPi;
                    }
                    phase[row][static_cast<std::size_t>(k)] = static_cast<float>(
                        static_cast<double>(wrapped[static_cast<std::size_t>(k)]) +
                        static_cast<double>(phase[row][static_cast<std::size_t>(k - 1)]) -
                        (correction +
                         static_cast<double>(wrapped[static_cast<std::size_t>(k - 1)])));
                }
            }
        }

        if (outPhase != nullptr) {
            *outPhase = std::move(phase);
        }
        return out;
    }

    void stftGatherFrame(const float *audio, int sampleCount, int frameOffset, int count,
                         float *out) {

        if (out == nullptr || count <= 0) {
            return;
        }
        const int half = count / 2;
        for (int k = 0; k < count; ++k) {
            const int index = frameOffset - 1 + k - half;
            if (audio != nullptr && index >= 0 && index < sampleCount) {
                out[k] = audio[index];
            } else {
                out[k] = 0.0F;
            }
        }
    }

    float stftMagnitudeFactor(const float *window, int count) {

        if (window == nullptr || count <= 0) {
            return 0.0F;
        }
        float sum = 0.0F;
        for (int i = 0; i < count; ++i) {
            sum = sum + window[i];
        }
        return 2.0F / sum;
    }

    float stftLogBin(double factor, float magnitude) {

        const double value = static_cast<double>(magnitude) * factor;
        const float logged = static_cast<float>(std::log(value));

        if (std::isnan(logged) || std::isinf(logged)) {
            return -100.0F;
        }
        return logged;
    }

    std::vector<float> stftAnalysisWindow(std::string_view name, int length) {
        if (length <= 0) {
            return {};
        }

        constexpr double kTwoPi = 6.283185307179586;
        constexpr double kFourPi = 12.566370614359172;
        constexpr double kSixPi = 18.84955592153876;
        constexpr double kHanningA0 = 0.5;
        constexpr double kHanningA1 = 0.5;
        constexpr double kHammingA0 = 0.54;
        constexpr double kHammingA1 = 0.46;
        constexpr double kBlackmanA0 = 0.41999998688697815;
        constexpr double kBlackmanA1 = 0.5;
        constexpr double kBlackmanA2 = 0.07999999821186066;
        constexpr double kBH0 = 0.35874998569488525;
        constexpr double kBH1 = 0.488290011882782;
        constexpr double kBH2 = 0.14127999544143677;
        constexpr double kBH3 = 0.011680000461637974;

        const bool hanning = (name == "hanning");
        const bool hamming = (name == "hamming");
        const bool blackman = (name == "blackman");
        const bool harris = (name == "blackman_harris");
        if (!hanning && !hamming && !blackman && !harris) {
            throw std::invalid_argument(
                "stftAnalysisWindow: the worker supports hanning, hamming, blackman and "
                "blackman_harris");
        }

        const bool lengthDenominator = blackman || harris;
        const int divisor = lengthDenominator ? length : (length > 1 ? length - 1 : 1);
        const double denominator = static_cast<double>(divisor);
        std::vector<float> window(static_cast<std::size_t>(length));
        for (int i = 0; i < length; ++i) {
            const double n = static_cast<double>(i);
            const double angle = kTwoPi * n / denominator;
            const double c1 = std::cos(angle);
            double value = 0.0;
            if (hanning) {
                value = kHanningA0 - kHanningA1 * c1;
            } else if (hamming) {
                value = kHammingA0 - kHammingA1 * c1;
            } else if (blackman) {

                value = (kBlackmanA0 - kBlackmanA1 * c1) +
                        kBlackmanA2 * std::cos(kFourPi * n / denominator);
            } else {
                value = ((kBH0 - kBH1 * c1) + kBH2 * std::cos(kFourPi * n / denominator)) -
                        kBH3 * std::cos(kSixPi * n / denominator);
            }
            window[static_cast<std::size_t>(i)] = static_cast<float>(value);
        }
        return window;
    }

    std::vector<std::vector<float>> stftLogMagnitude(const std::vector<float> &signal,
                                                     int startFrame, int frameCount, int hop,
                                                     int analysisWindow, int fftSize,
                                                     int sampleRate, std::string_view windowName) {
        (void) sampleRate;
        constexpr double kTwoPi = 6.283185307179586;
        constexpr float kHalf = 0.5f;

        if (frameCount <= 0 || analysisWindow <= 0 || fftSize < analysisWindow) {
            return {};
        }
        std::vector<float> window;
        if (windowName.empty()) {

            window.resize(static_cast<std::size_t>(analysisWindow));
            for (int i = 0; i < analysisWindow; ++i) {
                const double t = kTwoPi * static_cast<double>(i) /
                                 static_cast<double>(analysisWindow > 1 ? analysisWindow - 1 : 1);
                window[static_cast<std::size_t>(i)] =
                    static_cast<float>((1.0 - std::cos(t)) * kHalf);
            }
        } else {

            window = makeWindow(windowName, analysisWindow);
        }
        double windowSum = 0.0;
        for (float coefficient : window) {
            windowSum += static_cast<double>(coefficient);
        }

        const double scale = windowSum / 2.0;

        const int bins = fftSize / 2 + 1;
        std::vector<std::vector<float>> out(
            static_cast<std::size_t>(frameCount),
            std::vector<float>(static_cast<std::size_t>(bins), 0.0f));

        std::vector<double> re(static_cast<std::size_t>(fftSize), 0.0);
        std::vector<double> im(static_cast<std::size_t>(fftSize), 0.0);
        const auto total = static_cast<long>(signal.size());
        for (int f = 0; f < frameCount; ++f) {
            const long centre = static_cast<long>(startFrame + f) * hop;
            const long start = centre - analysisWindow / 2;
            std::fill(re.begin(), re.end(), 0.0);
            std::fill(im.begin(), im.end(), 0.0);
            for (int i = 0; i < analysisWindow; ++i) {
                const long at = start + i;
                if (at >= 0 && at < total) {
                    re[static_cast<std::size_t>(i)] =
                        static_cast<double>(signal[static_cast<std::size_t>(at)]) *
                        window[static_cast<std::size_t>(i)];
                }
            }
            fftRadix2(&re, &im, false);

            for (int k = 0; k < bins; ++k) {
                const double mag =
                    std::sqrt(re[static_cast<std::size_t>(k)] * re[static_cast<std::size_t>(k)] +
                              im[static_cast<std::size_t>(k)] * im[static_cast<std::size_t>(k)]);
                const double value = scale * mag;
                out[static_cast<std::size_t>(f)][static_cast<std::size_t>(k)] =
                    static_cast<float>(std::log(value > 1e-30 ? value : 1e-30));
            }
        }
        return out;
    }

}
