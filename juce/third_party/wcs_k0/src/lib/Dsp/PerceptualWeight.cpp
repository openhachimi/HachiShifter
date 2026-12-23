#include <more/Dsp/PerceptualWeight.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <cstring>

#include <more/Dsp/BandFilter.h>
#include <more/Dsp/FastLog.h>
#include <more/Dsp/FastSine.h>
#include <more/Dsp/FreqAxis.h>
#include <more/Dsp/DesignerBlock.h>
#include <more/Dsp/TableLerp.h>

namespace more::dsp {
    namespace {

        constexpr double kLowerSlope = 11.8;
        constexpr double kLowerOffset = 22.4;
        constexpr double kUpperSlope = 4.8;
        constexpr double kUpperOffset = 1.0;
        constexpr double kPercent = 0.01;
        constexpr double kQuarter = 0.25;
        constexpr double kFeedSlope = 0.11;
        constexpr double kFeedGain = 1.2;
        constexpr double kHalf = 0.5;

        constexpr double kPi = 3.14159265358979323846;
        constexpr double kTwoPiLocal = 6.283185307179586;
        constexpr double kExpFloor = -126.0;
        constexpr double kFixScale = 8388608.0;
        constexpr double kPoly0 = 121.2741;
        constexpr double kPoly1 = 27.72802;
        constexpr double kPoly2 = 4.842525;
        constexpr double kPoly3 = 1.490129;

        constexpr double kLog2e = 1.44269502;
        constexpr double kEps = 1e-9;

        double exp2BitPattern(double v) {
            const double m = std::max(kExpFloor, v);

            const double r = m - std::trunc(m);
            const double scaled = (m + kPoly0 + (kPoly1 / (kPoly2 - r) - r * kPoly3)) * kFixScale;
            const auto bits = static_cast<std::uint32_t>(static_cast<std::int64_t>(scaled));
            float gain = 0.0F;
            std::memcpy(&gain, &bits, sizeof(gain));
            return static_cast<double>(gain);
        }

    }

    ResonatorParams designResonator(float p8, float invF0, float scale) {

        const double value=p8;
            double lower = 1e-6;
            if (value >= 0.21) {
                lower = value >= 2.7 ? 0.323 / value : (value * 4.8 - 1.0) * 0.01;
            }
            double corner;
            double bandwidth;
            if (value >= 2.7) {
                corner = 1.0 - 0.4608294930875576 / value;
                corner += corner;
                bandwidth = 5.96 / (7.96 - corner) + 0.0093552;
                corner = corner * bandwidth - 1.0428;
            } else {
                corner = (11.8 * value + 22.4) * 0.01;
                bandwidth = (corner * 0.25) / ((value * 0.11) / (1.2 * corner + 0.5) - lower);
            }
            bandwidth = 0.5 / bandwidth;

            ResonatorParams params;
            params.invF0 = invF0;
            params.upper = static_cast<float>((corner + 1.0) * bandwidth);
            params.bandwidth = static_cast<float>(bandwidth);
            params.lower = static_cast<float>(lower);
            params.scale = scale;
            return params;
    }

    void weightingBlockAt(const float block[16], const std::vector<double> &freqHz,
                          std::vector<double> &out, std::vector<double> *phaseOut) {
        out.assign(freqHz.size(), 1.0);
        if (phaseOut != nullptr)
            phaseOut->assign(freqHz.size(), 0.0);

        const double k48 = block[0];
        const double k44 = block[1];
        const double k3c = block[3];
        const double k38 = block[4];
        const double k34 = block[5];
        const double k30 = block[6];
        const double k2c = block[7];
        const double k24 = block[9];
        const double k20 = block[10];

        const double gain = exp2BitPattern(k24 * k44 * kLog2e);

        for (std::size_t i = 0; i < freqHz.size(); ++i) {
            const double f = freqHz[i];
            const double x = -kTwoPiLocal * f;

            const double twiceA = 2.0 * k24 * x;
            const double diff = (k24 * k24 + k38 * k38) - x * x;
            const double den1 = twiceA * twiceA + diff * diff;
            const double re1 = diff * k20 / den1;
            const double im1 = -(twiceA * k20) / den1;

            const double theta = x * k44;
            const double cosTheta = more::dsp::cosShiftedExt(theta);
            const double sinTheta = more::dsp::sinExt(theta);
            const double cosT = cosTheta * gain;
            const double sinT = sinTheta * gain;

            const double p34x = k34 * x;
            const double m74 = static_cast<float>(k34 * k24 - k30 * k38);
            const double m30 = static_cast<float>(p34x * cosT + m74 * sinT);
            const double m40 = static_cast<float>(cosT * m74 + k38 - sinT * p34x);

            const double base =
                static_cast<float>(static_cast<double>(kTwoPiLocal) * k3c * k2c * f);
            const double reA = k2c * base;
            const double imA = kTwoPiLocal * f * base;

            const double phi = k44 * (-kTwoPiLocal) * f;
            const double cosP = more::dsp::cosShiftedExt(phi);
            const double sinP = more::dsp::sinExt(phi);
            const double den2 = reA * reA + imA * imA;
            const double reB = (reA * sinP - imA * cosP) / den2;
            const double imB = (-imA * sinP - reA * cosP) / den2;

            const double shape = static_cast<float>((1.0 - k3c * k2c) * k2c);

            const double cut = (1.0 - cosTheta) * shape;

            const double tail = sinTheta * shape - base;

            const double re = (m40 * re1 - m30 * im1) + (cut * reB - tail * imB);
            const double im = (m40 * im1 + m30 * re1) + (cut * imB + tail * reB);
            out[i] = std::hypot(re, im);

            if (phaseOut != nullptr)
                (*phaseOut)[i] = std::atan2(im, re);
        }

        for (std::size_t i = 0; i < out.size(); ++i) {
            if (!std::isfinite(out[i]) || !(out[i] > 0.0) || out[i] > 1e6) {
                out[i] = 1.0 / static_cast<double>(i + 1);
            }
        }
    }

    std::vector<float> weightingBlock(float invF0, float upperCorner, float bandwidth,
                                      float lowerCorner, float outputGain, const float *freqGrid,
                                      int pointCount, float *phaseOut) {
        std::vector<float> magnitudes(static_cast<std::size_t>(pointCount > 0 ? pointCount : 0),
                                      0.0F);
        if (pointCount <= 0 || freqGrid == nullptr)
            return magnitudes;

        float block[16] = {0.0F};
        designBlock(block, invF0, upperCorner, bandwidth, lowerCorner, outputGain);

        std::vector<double> freqHz(static_cast<std::size_t>(pointCount));
        for (int i = 0; i < pointCount; ++i) {
            freqHz[static_cast<std::size_t>(i)] = static_cast<double>(freqGrid[i]);
        }
        std::vector<double> curve;
        std::vector<double> angles;
        weightingBlockAt(block, freqHz, curve, phaseOut != nullptr ? &angles : nullptr);
        for (int i = 0; i < pointCount; ++i) {
            magnitudes[static_cast<std::size_t>(i)] =
                static_cast<float>(curve[static_cast<std::size_t>(i)]);
        }
        if (phaseOut != nullptr) {
            for (int i = 0; i < pointCount; ++i)
                phaseOut[i] = static_cast<float>(angles[static_cast<std::size_t>(i)]);
        }
        return magnitudes;
    }

    WeightingCandidateTable buildWeightingCandidateTable(const float *p8Candidates, int rowCount,
                                                         int rowLength) {
        WeightingCandidateTable table;
        table.rowLength = rowLength;
        table.rowCount = rowCount;
        if (rowCount <= 0 || rowLength <= 0)
            return table;

        std::vector<float> freqGrid(static_cast<std::size_t>(rowLength));
        for (int i = 0; i < rowLength; ++i) {
            freqGrid[static_cast<std::size_t>(i)] = (static_cast<float>(i) + 1.0F) * 200.0F;
        }

        table.rows.resize(static_cast<std::size_t>(rowCount));
        table.candidates.resize(static_cast<std::size_t>(rowCount));

        for (int j = 0; j < rowCount; ++j) {
            const float p8 = p8Candidates[j];
            table.candidates[static_cast<std::size_t>(j)] = p8;

            const ResonatorParams params = designResonator(p8, 0.005F, 1.0F);
            const std::vector<float> row =
                weightingBlock(params.invF0, params.upper, params.bandwidth, params.lower,
                               params.scale, freqGrid.data(), rowLength, nullptr);

            std::vector<float> &stored = table.rows[static_cast<std::size_t>(j)];
            stored.resize(static_cast<std::size_t>(rowLength));
            for (int k = 0; k < rowLength; ++k) {
                const float divided =
                    row[static_cast<std::size_t>(k)] / (static_cast<float>(k) + 1.0F);
                stored[static_cast<std::size_t>(k)] = divided * divided;
            }
        }
        return table;
    }

    float estimateWeightingParamForFrame(const WeightingCandidateTable &table,
                                         const float *amplitudes, int nhar, float f0,
                                         const float *axis, int axisCount, const float *w3Curve) {
        if (nhar < 1 || !(f0 > 0.0F) || axisCount < 2 || amplitudes == nullptr ||
            w3Curve == nullptr) {
            return 0.0F;
        }

        constexpr float kCapHz = 8000.0F;
        const float cap = kCapHz / f0;
        const float nh = static_cast<float>(nhar);
        const float smaller = (nh <= cap) ? nh : cap;
        int count = table.rowLength;
        if (smaller <= static_cast<float>(table.rowLength)) {
            count = nhar;
            if (cap < nh) {

                count = static_cast<int>(cap);
            }
        }
        if (count < 1)
            return 0.0F;
        if (count > nhar)
            count = nhar;
        const int n = count;

        std::vector<float> freqs(static_cast<std::size_t>(n));
        for (int j = 0; j < n; ++j) {
            freqs[static_cast<std::size_t>(j)] = f0 * (static_cast<float>(j) + 1.0F);
        }
        const float valueHi = 2.0F * axis[axisCount - 1] - axis[axisCount - 2];
        const std::vector<float> warped = more::dsp::warpTableByValue(
            axis[0], valueHi, w3Curve, axisCount, freqs.data(), n);

        constexpr double kClampBelow = 1e-8;
        constexpr double kClamped = static_cast<double>(1e-8F);
        std::vector<double> ratio(static_cast<std::size_t>(n), 0.0);
        double ratioSum = 0.0;
        for (int j = 0; j < n; ++j) {
            const double a = static_cast<double>(amplitudes[j]);
            const double w = static_cast<double>(warped[static_cast<std::size_t>(j)]);
            const double v = w != 0.0 ? (a * a) / w / w : 0.0;
            const double kept =
                (kClampBelow > v) ? kClamped : static_cast<double>(static_cast<float>(v));
            ratio[static_cast<std::size_t>(j)] = kept;
            ratioSum += kept;
        }

        std::vector<float> score(static_cast<std::size_t>(table.rowCount), 0.0F);
        for (int b = 0; b < table.rowCount; ++b) {
            const std::vector<float> &row = table.rows[static_cast<std::size_t>(b)];
            double rowSum = 0.0;
            for (int j = 0; j < n; ++j)
                rowSum += static_cast<double>(row[static_cast<std::size_t>(j)]);
            if (rowSum == 0.0) {
                score[static_cast<std::size_t>(b)] = 1e30F;
                continue;
            }
            const double scale = ratioSum / rowSum;
            double acc = 0.0;
            for (int j = 0; j < n; ++j) {
                const double scaled = scale * static_cast<double>(row[static_cast<std::size_t>(j)]);
                const double v = scaled > 0.0 ? ratio[static_cast<std::size_t>(j)] / scaled : 1e-8;
                acc += (v - more::dsp::fastLn(v)) - 1.0;
            }
            score[static_cast<std::size_t>(b)] =
                static_cast<float>(more::dsp::fastLn(acc / static_cast<double>(n)));
        }

        int best = 0;
        for (int b = 1; b < table.rowCount; ++b) {
            if (score[static_cast<std::size_t>(b)] < score[static_cast<std::size_t>(best)]) {
                best = b;
            }
        }
        float value = table.candidates[static_cast<std::size_t>(best)];
        if (best > 0 && best < table.rowCount - 1) {
            float pos = 0.0F;
            more::dsp::parabolaVertexOffset(score.data(), best, &pos);

            const int base = std::clamp(static_cast<int>(pos), 0, table.rowCount - 2);
            const double frac = static_cast<double>(pos) - static_cast<double>(base);
            const double a0 = static_cast<double>(table.candidates[static_cast<std::size_t>(base)]);
            const double a1 =
                static_cast<double>(table.candidates[static_cast<std::size_t>(base) + 1]);
            value = static_cast<float>(a0 + (a1 - a0) * frac);
        }
        return value;
    }

    std::vector<float> buildWeightingEstimateCurve(const std::vector<WeightingFrameInput> &frames,
                                                   const WeightingCandidateTable &table,
                                                   const float *axis, int axisCount,
                                                   const float *w3Curve) {

        std::vector<float> curve(frames.size(), 0.0F);
        for (std::size_t i = 0; i < frames.size(); ++i) {
            const WeightingFrameInput &fr = frames[i];

            if (!(fr.f0 > 0.0F) || fr.nhar < 1 || fr.amplitudes == nullptr)
                continue;
            curve[i] = estimateWeightingParamForFrame(table, fr.amplitudes, fr.nhar, fr.f0, axis,
                                                      axisCount, w3Curve);
        }
        smoothWeightingEstimates(curve);
        return curve;
    }

    void smoothWeightingEstimates(std::vector<float> &estimates) {
        const int n = static_cast<int>(estimates.size());
        if (n <= 0)
            return;

        std::vector<float> knotX(static_cast<std::size_t>(n) + 2, 0.0F);
        std::vector<float> knotY(static_cast<std::size_t>(n) + 2, 0.0F);
        std::vector<float> queryX(static_cast<std::size_t>(n) + 1, 0.0F);

        knotX[0] = 0.0F;
        int k = 1;
        for (int i = 0; i < n; ++i) {
            queryX[static_cast<std::size_t>(i)] = static_cast<float>(i);
            if (estimates[static_cast<std::size_t>(i)] > 0.0F) {
                knotX[static_cast<std::size_t>(k)] = static_cast<float>(i);
                knotY[static_cast<std::size_t>(k)] = estimates[static_cast<std::size_t>(i)];
                ++k;
            }
        }

        knotY[0] = knotY[1];
        knotX[static_cast<std::size_t>(k)] = static_cast<float>(n - 1);
        knotY[static_cast<std::size_t>(k)] = knotY[static_cast<std::size_t>(k - 1)];

        const std::vector<float> filled =
            more::dsp::lerpTable(knotX.data(), knotY.data(), k + 1, queryX.data(), n);

        float taps[5];
        for (float &tap : taps)
            tap = 1.0F / 5.0F;
        const std::vector<float> forward =
            more::dsp::iirFilter(taps, 5, nullptr, 1, filled.data(), n);
        std::vector<float> reversed(static_cast<std::size_t>(n), 0.0F);
        for (int i = 0; i < n; ++i) {
            reversed[static_cast<std::size_t>(i)] = forward[static_cast<std::size_t>(n - 1 - i)];
        }
        const std::vector<float> backward =
            more::dsp::iirFilter(taps, 5, nullptr, 1, reversed.data(), n);
        std::vector<float> smoothed(static_cast<std::size_t>(n), 0.0F);
        for (int i = 0; i < n; ++i) {
            smoothed[static_cast<std::size_t>(i)] = backward[static_cast<std::size_t>(n - 1 - i)];
        }

        if (n >= 6) {
            for (int i = 0; i < 5; ++i) {
                smoothed[static_cast<std::size_t>(i)] = smoothed[5];
                smoothed[static_cast<std::size_t>(n - 1 - i)] =
                    smoothed[static_cast<std::size_t>(n - 6)];
            }
        }

        for (int i = 0; i < n; ++i) {
            if (estimates[static_cast<std::size_t>(i)] > 0.0F) {
                estimates[static_cast<std::size_t>(i)] = smoothed[static_cast<std::size_t>(i)];
            }
        }
    }

}
