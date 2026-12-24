#include <more/WaveAnalysis/WaveAnalyzerSpectrumWeighting.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include <more/Dsp/DesignerBlock.h>

#include <more/Dsp/PerceptualWeight.h>
#include <more/Dsp/SpectralBands.h>
#include <more/Dsp/TableLerp.h>

#include <more/WaveAnalysis/Lv1Analysis.h>

namespace more::wave_analysis {
    void estimateWeightingAndLv1(llsm::Model &model,
                                 const std::vector<std::vector<double>> &rawAmplitudes, int rate,
                                 int win, int frameCount, 
                                 const AnalyzeOptions &options) {

        {
            constexpr int kAxisCount = 1025;
            constexpr int kRows = 80;
            constexpr int kCandidates = 75;
            constexpr double kCapHz = 8000.0;

            const auto w3 = [](double hz) {
                constexpr double kRate = 3.74482219e-05;
                constexpr double kC = 1.44101238;
                constexpr double kDen = 2.07651668654;
                constexpr double kPi = 3.14159265358979323846;
                const double x = (hz + hz) * kPi * kRate;
                const double re = kC * kC * x / (x * x + kDen);
                const double im = -kC * x * x / (x * x + kDen);
                return std::sqrt(re * re + im * im);
            };

            std::vector<double> axis(static_cast<std::size_t>(kAxisCount));
            std::vector<double> w3curve(static_cast<std::size_t>(kAxisCount));
            for (int i = 0; i < kAxisCount; ++i) {

                axis[static_cast<std::size_t>(i)] =
                    static_cast<double>(i) * static_cast<double>(rate) / 2048.0;
                w3curve[static_cast<std::size_t>(i)] = w3(axis[static_cast<std::size_t>(i)]);
            }

            std::vector<double> freqHz(static_cast<std::size_t>(kRows));
            for (int j = 0; j < kRows; ++j) {
                freqHz[static_cast<std::size_t>(j)] = (static_cast<double>(j) + 1.0) * 200.0;
            }
            std::vector<std::vector<double>> table(static_cast<std::size_t>(kCandidates));
            std::vector<double> axisValues(static_cast<std::size_t>(kCandidates));
            for (int b = 0; b < kCandidates; ++b) {
                const float a = 0.02f + 0.04f * static_cast<float>(b);
                axisValues[static_cast<std::size_t>(b)] = static_cast<double>(a);
                const auto params = dsp::designResonator(a, 0.005f, 1.0f);
                float block[16] = {0.0F};
                dsp::designBlock(block, 0.005f, params.upper, params.bandwidth, params.lower,
                                        params.scale);
                std::vector<double> row;
                dsp::weightingBlockAt(block, freqHz, row);
                auto &dst = table[static_cast<std::size_t>(b)];
                dst.assign(static_cast<std::size_t>(kRows), 0.0);
                for (int j = 0; j < kRows && j < static_cast<int>(row.size()); ++j) {
                    const double v =
                        row[static_cast<std::size_t>(j)] / (static_cast<double>(j) + 1.0);
                    dst[static_cast<std::size_t>(j)] = v * v;
                }
            }

            const auto lerpAt = [](const std::vector<double> &xs, const std::vector<double> &ys,
                                   double x) {
                const int n = static_cast<int>(xs.size());
                int seg = 0;
                while (seg + 1 < n && xs[static_cast<std::size_t>(seg + 1)] < x)
                    ++seg;
                if (seg >= n - 1 || x <= xs[0])
                    return ys[static_cast<std::size_t>(seg)];
                const double d =
                    xs[static_cast<std::size_t>(seg + 1)] - xs[static_cast<std::size_t>(seg)];
                if (d == 0.0)
                    return ys[static_cast<std::size_t>(seg)];
                const double y0 = ys[static_cast<std::size_t>(seg)];
                return y0 + (x - xs[static_cast<std::size_t>(seg)]) *
                                (ys[static_cast<std::size_t>(seg + 1)] - y0) / d;
            };

            const std::size_t nfrm = model.frames.size();
            std::vector<double> raw(nfrm, 0.0);
            for (std::size_t fi = 0; fi < nfrm; ++fi) {
                llsm::Frame &fr = model.frames[fi];

                if (!(fr.f0 > 0.0f) || fr.nhar <= 0)
                    continue;

                int count = fr.nhar;
                const double capH = kCapHz / static_cast<double>(fr.f0);

                if (capH < static_cast<double>(count))
                    count = static_cast<int>(capH);
                count = std::min(count, kRows);
                if (count < 2)
                    continue;

                const double a = axis[0];
                const double b = 2.0 * axis[static_cast<std::size_t>(kAxisCount - 1)] -
                                 axis[static_cast<std::size_t>(kAxisCount - 2)];
                std::vector<double> ratio(static_cast<std::size_t>(count), 1e-9);
                double s1 = 0.0;
                for (int j = 0; j < count; ++j) {
                    const double fh = static_cast<double>(fr.f0) * (static_cast<double>(j) + 1.0);

                    const double pos = (fh - a) * (static_cast<double>(kAxisCount) / (b - a));

                    int ip = static_cast<int>(pos);
                    if (ip < 0)
                        ip = 0;
                    if (ip > kAxisCount - 1)
                        ip = kAxisCount - 1;
                    const int nextIp = (ip + 1 < kAxisCount) ? ip + 1 : kAxisCount - 1;
                    const double frac = pos - static_cast<double>(ip);
                    const double warped = w3curve[static_cast<std::size_t>(ip)] +
                                          (w3curve[static_cast<std::size_t>(nextIp)] -
                                           w3curve[static_cast<std::size_t>(ip)]) *
                                              frac;

                    const auto &amps = rawAmplitudes[fi];
                    const double amp = static_cast<std::size_t>(j) < amps.size()
                                           ? amps[static_cast<std::size_t>(j)]
                                           : 0.0;
                    double v = warped != 0.0 ? (amp * amp) / warped / warped : 1e-8;

                    if (!(v >= 1e-8))
                        v = 1e-8;
                    ratio[static_cast<std::size_t>(j)] = v;
                    s1 += v;
                }

                const auto fastLn = [](double v) {
                    const float f = static_cast<float>(v);
                    std::uint32_t bits = 0;
                    std::memcpy(&bits, &f, 4);
                    const float m = [&] {
                        const std::uint32_t mm = (bits & 0x7fffffu) | 0x3f000000u;
                        float out = 0.0f;
                        std::memcpy(&out, &mm, 4);
                        return out;
                    }();
                    const double e = static_cast<double>(bits) * 1.1920929e-07;
                    const double ln2 = 0.69314718;
                    return ln2 *
                           ((e - 124.22551499) - 1.498030302 * m - 1.72587999 / (0.3520887068 + m));
                };
                int best = 0;
                double bestScore = 0.0;
                for (int bi = 0; bi < kCandidates; ++bi) {
                    const auto &row = table[static_cast<std::size_t>(bi)];
                    double s2 = 0.0;
                    for (int j = 0; j < count; ++j)
                        s2 += row[static_cast<std::size_t>(j)];
                    if (!(s2 > 0.0))
                        continue;
                    double acc = 0.0;
                    for (int j = 0; j < count; ++j) {
                        const double scaled = (s1 / s2) * row[static_cast<std::size_t>(j)];
                        const double v =
                            scaled > 0.0 ? ratio[static_cast<std::size_t>(j)] / scaled : 1e-9;
                        acc += v - fastLn(v) - 1.0;
                    }
                    const double score = fastLn(acc / static_cast<double>(count));
                    if (bi == 0 || score < bestScore) {
                        bestScore = score;
                        best = bi;
                    }
                }

                double value = axisValues[static_cast<std::size_t>(best)];
                if (best > 0 && best < kCandidates - 1) {
                    const auto scoreAt = [&](int bi) {
                        const auto &row = table[static_cast<std::size_t>(bi)];
                        double s2 = 0.0;
                        for (int j = 0; j < count; ++j)
                            s2 += row[static_cast<std::size_t>(j)];
                        if (!(s2 > 0.0))
                            return 1e30;
                        double acc = 0.0;
                        for (int j = 0; j < count; ++j) {
                            const double scaled = (s1 / s2) * row[static_cast<std::size_t>(j)];
                            const double v =
                                scaled > 0.0 ? ratio[static_cast<std::size_t>(j)] / scaled : 1e-9;
                            acc += v - fastLn(v) - 1.0;
                        }
                        return fastLn(acc / static_cast<double>(count));
                    };
                    const double y0 = scoreAt(best - 1);
                    const double y1 = bestScore;
                    const double y2 = scoreAt(best + 1);
                    const double half = (y0 + y2) * 0.5 - y1;
                    double delta = half != 0.0 ? (-((y2 - y1) - half) / half) * 0.5 : 0.0;
                    if (std::fabs(delta) >= 1.0)
                        delta = 0.0;
                    const double pos = static_cast<double>(best) + delta;

                    const double frac = pos - std::trunc(pos);
                    const int base = std::clamp(static_cast<int>(pos), 0, kCandidates - 2);
                    const double a0 = axisValues[static_cast<std::size_t>(base)];
                    const double a1 = axisValues[static_cast<std::size_t>(base + 1)];
                    value = a0 + (a1 - a0) * frac;
                }
                raw[fi] = value;
            }

            std::vector<double> knotsX;
            std::vector<double> knotsY;
            for (std::size_t fi = 0; fi < nfrm; ++fi) {
                if (raw[fi] > 0.0) {
                    knotsX.push_back(static_cast<double>(fi));
                    knotsY.push_back(raw[fi]);
                }
            }
            std::vector<double> curve(nfrm, 0.0);
            if (knotsX.size() >= 2) {
                for (std::size_t fi = 0; fi < nfrm; ++fi) {
                    if (raw[fi] > 0.0)
                        curve[fi] = raw[fi];
                    else
                        curve[fi] = lerpAt(knotsX, knotsY, static_cast<double>(fi));
                }
            } else if (knotsX.size() == 1) {
                for (std::size_t fi = 0; fi < nfrm; ++fi)
                    curve[fi] = knotsY[0];
            }

            std::vector<float> estimates(static_cast<std::size_t>(nfrm), 0.0F);
            for (std::size_t fi = 0; fi < nfrm; ++fi) {
                estimates[fi] = static_cast<float>(curve[fi]);
            }
            dsp::smoothWeightingEstimates(estimates);
            for (std::size_t fi = 0; fi < nfrm; ++fi) {

                model.frames[fi].p8 = raw[fi] > 0.0 ? estimates[fi] : 0.0F;
            }

            {
                const int nfft = win;
                const int half = nfft / 2;
                std::vector<Lv1FrameInput> inputs(static_cast<std::size_t>(frameCount));
                std::vector<std::vector<float>> amplitudes(static_cast<std::size_t>(frameCount));
                std::vector<float> p8Track(static_cast<std::size_t>(frameCount), 0.0F);
                for (std::size_t fi = 0; fi < static_cast<std::size_t>(frameCount); ++fi) {
                    llsm::Frame &frame = model.frames[fi];
                    auto &copy = amplitudes[fi];

                    copy.assign(rawAmplitudes[fi].begin(), rawAmplitudes[fi].end());
                    Lv1FrameInput &in = inputs[fi];
                    in.f0 = frame.f0;
                    in.nhar = static_cast<int>(copy.size());
                    in.amplitudes = copy.empty() ? nullptr : copy.data();

                    in.phases = frame.phase.empty() ? nullptr : frame.phase.data();

                    in.bandEnvelope =
                        frame.residual.env.empty() ? nullptr : frame.residual.env.data();
                    p8Track[fi] = frame.p8;
                }
                Lv1Settings lv1Settings;
                lv1Settings.fftSize = nfft;
                lv1Settings.sampleRate = rate;
                lv1Settings.nnos = static_cast<int>(
                    model.frames.empty() ? options.noiseBins : model.frames.front().residual.nnos);
                lv1Settings.warpParam = model.params.p9;
                lv1Settings.upperFreq = model.params.p11;
                const Lv1Result lv1 = lv1Analyze(inputs, p8Track, lv1Settings);

                for (std::size_t fi = 0; fi < static_cast<std::size_t>(frameCount); ++fi) {
                    llsm::Frame &frame = model.frames[fi];
                    if (!(frame.f0 > 0.0F) || frame.nhar <= 0 || frame.logAmp.empty())
                        continue;
                    const std::size_t cells = frame.logAmp.size();

                    std::vector<float> grid(cells, 0.0F);
                    for (std::size_t cell = 0; cell < cells; ++cell)
                        grid[cell] = static_cast<float>(cell + 1) * frame.p12;

                    const std::vector<float> warped =
                        dsp::warpTableByValue(lv1.axis[0], lv1.axisMax, lv1.row0[fi].data(), half + 1,
                                         grid.data(), static_cast<int>(cells));
                    for (std::size_t cell = 0; cell < cells; ++cell)
                        frame.logAmp[cell] = cell < warped.size() ? warped[cell] : -100.0F;

                    if (!lv1.row2[fi].empty() && frame.phase.size() == lv1.row2[fi].size()) {

                        for (std::size_t k = 0; k < frame.phase.size(); ++k) {
                            const double twoPi = 6.28318530717958647692;
                            frame.phase[k] = static_cast<float>(
                                static_cast<double>(lv1.row2[fi][k]) -
                                twoPi * std::round(static_cast<double>(lv1.row2[fi][k]) / twoPi));
                        }
                        frame.phase[0] = 0.0F;
                    }

                }
            }

        }
    }
}
