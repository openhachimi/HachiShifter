#include <more/Dsp/BandFilter.h>

#include <algorithm>
#include <cmath>

namespace more::dsp {
    namespace {

        static constexpr float kLowpassDenominator[18][5] = {
            {1.0f, -3.78819585f,   5.40881157f,  -3.44899678f,   0.828591526f},
            {1.0f, -3.53281331f,   4.78185654f,  -2.93275309f,   0.686795354f},
            {1.0f, -3.23960805f,   4.14420223f,  -2.45985937f,   0.569637418f},
            {1.0f, -2.91410255f,   3.51792717f,  -2.03474283f,   0.472910941f},
            {1.0f, -2.56141114f,   2.92216134f,  -1.65860116f,   0.393089205f},
            {1.0f, -2.18613482f,   2.37338138f,  -1.33012116f,   0.327253371f},
            {1.0f, -1.79231358f,   1.88584077f,  -1.045995f,     0.273037106f},
            {1.0f, -1.3834213f,    1.47205853f,  -0.801246166f,  0.228590369f},
            {1.0f, -0.962388396f,  1.14331079f,  -0.589376211f,  0.1925679f  },
            {1.0f, -0.531638801f,  0.91009438f,  -0.40233767f,   0.164150342f},
            {1.0f, -0.0931325629f, 0.782538772f, -0.23033087f,   0.143110275f},
            {1.0f, 0.351591855f,   0.770750105f, -0.0614115968f, 0.129942894f},
            {1.0f, 0.801375508f,   0.885063231f, 0.119114459f,   0.126091704f},
            {1.0f, 1.25538945f,    1.13616121f,  0.329542845f,   0.134317741f},
            {1.0f, 1.71305358f,    1.53498137f,  0.592896938f,   0.1592886f  },
            {1.0f, 2.17386293f,    2.09224677f,  0.938323021f,   0.208505243f},
            {1.0f, 2.63699436f,    2.81730556f,  1.40261877f,    0.293742329f},
            {1.0f, 3.1004138f,     3.71564651f,  2.03139997f,    0.433235168f},
        };

        static constexpr float kLowpassNumerator[18][5] = {
            {1.24199996e-05f, 4.96799985e-05f, 7.45200014e-05f, 4.96799985e-05f,
             1.24199996e-05f                                                                    },
            {0.000182040007f, 0.000728161016f, 0.00109224196f,  0.000728161016f,
             0.000182040007f                                                                    },
            {0.000848015014f, 0.00339206099f,  0.00508809183f,  0.00339206099f,  0.000848015014f},
            {0.00247772993f,  0.0099109197f,   0.01486638f,     0.0099109197f,   0.00247772993f },
            {0.00561941881f,  0.0224776771f,   0.0337165147f,   0.0224776771f,   0.00561941881f },
            {0.0108790491f,   0.0435161963f,   0.0652742907f,   0.0435161963f,   0.0108790491f  },
            {0.0189148132f,   0.0756592602f,   0.113488883f,    0.0756592602f,   0.0189148132f  },
            {0.0304448698f,   0.121779479f,    0.182669222f,    0.121779479f,    0.0304448698f  },
            {0.0462657176f,   0.18506287f,     0.277594298f,    0.18506287f,     0.0462657176f  },
            {0.0672801659f,   0.269120663f,    0.40368098f,     0.269120663f,    0.0672801659f  },
            {0.0945350453f,   0.378140181f,    0.567210257f,    0.378140181f,    0.0945350453f  },
            {0.129269853f,    0.517079413f,    0.775619149f,    0.517079413f,    0.129269853f   },
            {0.172978193f,    0.69191283f,     1.03786922f,     0.69191283f,     0.172978193f   },
            {0.227483928f,    0.909935713f,    1.36490357f,     0.909935713f,    0.227483928f   },
            {0.295032024f,    1.1801281f,      1.77019215f,     1.1801281f,      0.295032024f   },
            {0.378387749f,    1.513551f,       2.27032638f,     1.513551f,       0.378387749f   },
            {0.480920017f,    1.92368007f,     2.88551998f,     1.92368007f,     0.480920017f   },
            {0.606600165f,    2.42640066f,     3.63960099f,     2.42640066f,     0.606600165f   },
        };

        static constexpr float kOtherDenominator[18][5] = {
            {1.0f, -3.55891562f,  4.78388166f,  -2.87849665f,  0.654833496f},
            {1.0f, -3.1004138f,   3.71564651f,  -2.03139997f,  0.433235168f},
            {1.0f, -2.63699436f,  2.81730556f,  -1.40261877f,  0.293742329f},
            {1.0f, -2.17386293f,  2.09224677f,  -0.938323021f, 0.208505243f},
            {1.0f, -1.71305358f,  1.53498137f,  -0.592896938f, 0.1592886f  },
            {1.0f, -1.25538945f,  1.13616121f,  -0.329542845f, 0.134317741f},
            {1.0f, -0.801375508f, 0.885063231f, -0.119114459f, 0.126091704f},
            {1.0f, -0.351591855f, 0.770750105f, 0.0614115968f, 0.129942894f},
            {1.0f, 0.0931325629f, 0.782538772f, 0.23033087f,   0.143110275f},
            {1.0f, 0.531638801f,  0.91009438f,  0.40233767f,   0.164150342f},
            {1.0f, 0.962388396f,  1.14331079f,  0.589376211f,  0.1925679f  },
            {1.0f, 1.3834213f,    1.47205853f,  0.801246166f,  0.228590369f},
            {1.0f, 1.79231358f,   1.88584077f,  1.045995f,     0.273037106f},
            {1.0f, 2.18613482f,   2.37338138f,  1.33012116f,   0.327253371f},
            {1.0f, 2.56141114f,   2.92216134f,  1.65860116f,   0.393089205f},
            {1.0f, 2.91410255f,   3.51792717f,  2.03474283f,   0.472910941f},
            {1.0f, 3.23960805f,   4.14420223f,  2.45985937f,   0.569637418f},
            {1.0f, 3.53281331f,   4.78185654f,  2.93275309f,   0.686795354f},
        };

        static constexpr float kOtherNumerator[18][5] = {
            {0.759740531f,    -3.03896213f,     4.55844307f,    -3.03896213f,     0.759740531f  },
            {0.606600165f,    -2.42640066f,     3.63960099f,    -2.42640066f,     0.606600165f  },
            {0.480920017f,    -1.92368007f,     2.88551998f,    -1.92368007f,     0.480920017f  },
            {0.378387749f,    -1.513551f,       2.27032638f,    -1.513551f,       0.378387749f  },
            {0.295032024f,    -1.1801281f,      1.77019215f,    -1.1801281f,      0.295032024f  },
            {0.227483928f,    -0.909935713f,    1.36490357f,    -0.909935713f,    0.227483928f  },
            {0.172978193f,    -0.69191283f,     1.03786922f,    -0.69191283f,     0.172978193f  },
            {0.129269853f,    -0.517079413f,    0.775619149f,   -0.517079413f,    0.129269853f  },
            {0.0945350453f,   -0.378140181f,    0.567210257f,   -0.378140181f,    0.0945350453f },
            {0.0672801659f,   -0.269120663f,    0.40368098f,    -0.269120663f,    0.0672801659f },
            {0.0462657176f,   -0.18506287f,     0.277594298f,   -0.18506287f,     0.0462657176f },
            {0.0304448698f,   -0.121779479f,    0.182669222f,   -0.121779479f,    0.0304448698f },
            {0.0189148132f,   -0.0756592602f,   0.113488883f,   -0.0756592602f,   0.0189148132f },
            {0.0108790491f,   -0.0435161963f,   0.0652742907f,  -0.0435161963f,   0.0108790491f },
            {0.00561941881f,  -0.0224776771f,   0.0337165147f,  -0.0224776771f,   0.00561941881f},
            {0.00247772993f,  -0.0099109197f,   0.01486638f,    -0.0099109197f,   0.00247772993f},
            {0.000848015014f, -0.00339206099f,  0.00508809183f, -0.00339206099f,
             0.000848015014f                                                                    },
            {0.000182040007f, -0.000728161016f, 0.00109224196f, -0.000728161016f,
             0.000182040007f                                                                    },
        };

    }

    std::vector<float> iirFilter(const float *aCoefs, int aCount, const float *bCoefs, int bCount,
                                 const float *input, int sampleCount) {

        const int pad = std::max(aCount, bCount) - 1;
        std::vector<float> out(static_cast<std::size_t>(std::max(sampleCount + pad, 0)), 0.0F);
        if (sampleCount <= 0)
            return out;
        float *y = out.data();
        const float *x = input;

        if (aCount == bCount && bCount < 7) {
            if (bCount == 6) {
                if (sampleCount < 6)
                    return out;
                const double b1 = bCoefs[1];
                const double b2 = bCoefs[2];
                const double b3 = bCoefs[3];
                const double b4 = bCoefs[4];
                const double b5 = bCoefs[5];
                const double a0 = aCoefs[0];
                const double a1 = aCoefs[1];
                const double a2 = aCoefs[2];
                const double a3 = aCoefs[3];
                const double a4 = aCoefs[4];
                const double a5 = aCoefs[5];
                double x3 = x[3];
                double y4 = y[4];
                double y3 = y[3];
                double y2 = y[2];
                double x4 = x[4];
                double x0 = x[0];
                double x2History = x[2];
                double y0History = y[0];
                int k = 5;
                do {
                    const double y3Next = y3;
                    y3 = y4;
                    const double x3Next = x3;
                    const int delayed = k - 4;
                    const double xk = x[k];
                    const double xk4 = x[k - 4];
                    y4 = (a2 * x3Next - y[delayed] * b4) + xk4 * a4 + a0 * xk +
                         ((a1 * x4 + y[k] + (x0 * a5 - y0History * b5) +
                           (x2History * a3 - y2 * b3)) -
                          (b2 * y3Next + b1 * y3));
                    y[k] = static_cast<float>(y4);
                    ++k;
                    x3 = x4;
                    y2 = y3Next;
                    x4 = xk;
                    x0 = xk4;
                    x2History = x3Next;
                    y0History = y[delayed];
                } while (sampleCount != k);
                return out;
            }
            if (bCount == 5) {
                if (sampleCount < 5)
                    return out;
                int k = 4;
                const double b1 = bCoefs[1];
                const double b2 = bCoefs[2];
                const double b3 = bCoefs[3];
                const double b4 = bCoefs[4];
                const double a0 = aCoefs[0];
                const double a1 = aCoefs[1];
                const double a2 = aCoefs[2];
                const double a3 = aCoefs[3];
                const double a4 = aCoefs[4];
                double x1 = x[1];
                double y3 = y[3];
                double y2 = y[2];
                double y1 = y[1];
                double x2 = x[2];
                double x3 = x[3];
                do {
                    const double y2Next = y2;
                    y2 = y3;
                    const double xk = x[k];
                    y3 = (a2 * x2 - b4 * y[k - 4]) + a0 * xk + a4 * x[k - 4] +
                         (((x1 * a3 - y1 * b3) + a1 * x3 + y[k]) - (b2 * y2Next + b1 * y2));
                    y[k] = static_cast<float>(y3);
                    ++k;
                    x1 = x2;
                    y1 = y2Next;
                    x2 = x3;
                    x3 = xk;
                } while (sampleCount != k);
                return out;
            }
            if (bCount == 4) {
                if (sampleCount < 4)
                    return out;
                const double b1 = bCoefs[1];
                const double b2 = bCoefs[2];
                const double b3 = bCoefs[3];
                const double a0 = aCoefs[0];
                const double a1 = aCoefs[1];
                const double a2 = aCoefs[2];
                const double a3 = aCoefs[3];
                int k = 3;
                if (sampleCount >= 8) {
                    double x0 = x[0];
                    double x1 = x[1];
                    double x2 = x[2];
                    double y0 = y[0];
                    double y1 = y[1];
                    double y2 = y[2];
                    float *yOut = y + 3;
                    do {
                        double yk = ((x2 * a1 + *yOut + (x0 * a3 - b3 * y0)) -
                                     (b2 * y1 + b1 * y2)) + x1 * a2 + a0 * x[k];
                        *yOut = static_cast<float>(yk);
                        x0 = x[k + 1];
                        y0 = (a1 * x[k] - b1 * yk) + x2 * a2 + yOut[1] +
                             (a0 * x0 - b2 * y2) + (x1 * a3 - y1 * b3);
                        yOut[1] = static_cast<float>(y0);
                        x1 = x[k + 2];
                        y1 = (x0 * a1 + x[k] * a2 + x2 * a3 + yOut[2] +
                              (a0 * x1 - y2 * b3)) - (b1 * y0 + b2 * yk);
                        yOut[2] = static_cast<float>(y1);
                        x2 = x[k + 3];
                        const float *xOut = x + k;
                        k += 4;
                        y2 = (yOut[3] + x2 * a0 + x1 * a1 + x0 * a2 +
                              (xOut[0] * a3 - yk * b3)) - (b1 * y1 + b2 * y0);
                        yOut[3] = static_cast<float>(y2);
                        yOut += 4;
                    } while (k != static_cast<int>((static_cast<unsigned>(sampleCount) - 8U &
                                                     0xFFFFFFFCU) + 7U));
                }
                float *yOut = y + k;
                const float *xOut = x + k;
                do {
                    ++k;
                    *yOut = static_cast<float>((*yOut - yOut[-3] * b3) +
                                               ((xOut[0] * a0 + xOut[-1] * a1 +
                                                 xOut[-2] * a2 + xOut[-3] * a3) -
                                                (b1 * yOut[-1] + b2 * yOut[-2])));
                    ++yOut;
                    ++xOut;
                } while (k < sampleCount);
                return out;
            }
            if (bCount == 3) {
                if (sampleCount < 3)
                    return out;
                const double b1 = bCoefs[1];
                const double b2 = bCoefs[2];
                const double a0 = aCoefs[0];
                const double a1 = aCoefs[1];
                const double a2 = aCoefs[2];
                int k = 2;
                if (sampleCount >= 9) {
                    double x0 = x[0];
                    double x1 = x[1];
                    double y0 = y[0];
                    double y1 = y[1];
                    float *yOut = y + 2;
                    const float *xOut = x + 2;
                    do {
                        const double xCur = xOut[0];
                        const int limit = k + 7;
                        k += 6;
                        double yk = (a0 * xCur - b1 * y1) + x1 * a1 + *yOut +
                                    (x0 * a2 - y0 * b2);
                        *yOut = static_cast<float>(yk);
                        const double xNext0 = xOut[1];
                        const double yNext = (xCur * a1 - b1 * yk) + x1 * a2 + yOut[1] +
                                             (a0 * xNext0 - y1 * b2);
                        yOut[1] = static_cast<float>(yNext);
                        const double xNext1 = xOut[2];
                        yk = (a0 * xNext1 + yOut[2] + xNext0 * a1 + xCur * a2) -
                             (b1 * yNext + yk * b2);
                        yOut[2] = static_cast<float>(yk);
                        const double xNext2 = xOut[3];
                        const double y3 = (a0 * xNext2 + yOut[3] + xNext1 * a1 +
                                           xNext0 * a2) - (b1 * yk + yNext * b2);
                        yOut[3] = static_cast<float>(y3);
                        x0 = xOut[4];
                        y0 = (x0 * a0 + yOut[4] + xNext2 * a1 + xNext1 * a2) -
                             (b1 * y3 + yk * b2);
                        yOut[4] = static_cast<float>(y0);
                        x1 = xOut[5];
                        y1 = (a0 * x1 + yOut[5] + xNext2 * a2 + x0 * a1) -
                             (y3 * b2 + b1 * y0);
                        yOut[5] = static_cast<float>(y1);
                        yOut += 6;
                        xOut += 6;
                        if (!(limit < sampleCount - 5))
                            break;
                    } while (true);
                }
                float *yOut = y + k;
                const float *xOut = x + k;
                do {
                    ++k;
                    *yOut = static_cast<float>((xOut[-2] * a2 + *yOut + xOut[0] * a0 +
                                                xOut[-1] * a1) -
                                               (yOut[-1] * b1 + yOut[-2] * b2));
                    ++yOut;
                    ++xOut;
                } while (k < sampleCount);
                return out;
            }
            if (bCount == 2) {
                if (sampleCount < 2)
                    return out;
                const double b1 = bCoefs[1];
                const double a0 = aCoefs[0];
                const double a1 = aCoefs[1];
                int k = 1;
                if (sampleCount >= 4) {
                    double xPrev = x[0];
                    double yPrev = y[0];
                    const int loopEnd = static_cast<int>((static_cast<unsigned>(sampleCount) - 4U &
                                                          0xFFFFFFFEU) + 3U);
                    do {
                        const double xk = x[k];
                        yPrev = (xPrev * a1 - yPrev * b1) + xk * a0 + y[k];
                        y[k] = static_cast<float>(yPrev);
                        xPrev = x[k + 1];
                        yPrev = (xk * a1 - yPrev * b1) + xPrev * a0 + y[k + 1];
                        y[k + 1] = static_cast<float>(yPrev);
                        k += 2;
                    } while (k != loopEnd);
                }
                float *yOut = y + k;
                do {
                    const float *xOut = x + k;
                    const int previous = k - 1;
                    ++k;
                    *yOut = static_cast<float>((*yOut - yOut[-1] * b1) +
                                               x[previous] * a1 + xOut[0] * a0);
                    ++yOut;
                } while (k < sampleCount);
                return out;
            }
        }

        int order = std::max(aCount, bCount);
        if (order <= 0)
            return out;
        for (int i = 0; i < order; ++i) {
            int delayed = i - 1;
            const float *bp = bCoefs;
            for (int j = 0; j < bCount - 1; ++j) {
                if (delayed >= 0)
                    y[i] = y[i] - bp[1] * y[delayed];
                --delayed;
                ++bp;
            }
            delayed = i;
            const float *ap = aCoefs;
            for (int j = 0; j < aCount; ++j) {
                if (delayed >= 0)
                    y[i] = ap[0] * x[delayed] + y[i];
                --delayed;
                ++ap;
            }
        }
        if (order < sampleCount) {
            const float *xOut = x + (order - aCount);
            float *yOut = y + order - 1;
            do {
                double acc = yOut[1];
                if (bCount > 1) {
                    const float *bp = bCoefs + 1;
                    const float *yRead = yOut;
                    do {
                        const float *previous = yRead - 1;
                        acc = acc - *bp * *yRead;
                        yOut[1] = static_cast<float>(acc);
                        yRead = previous;
                        ++bp;
                    } while (yRead != yOut + (1 - bCount));
                }
                if (aCount > 0) {
                    acc = yOut[1];
                    const float *xRead = xOut + aCount;
                    const float *ap = aCoefs;
                    do {
                        const float coefficient = *ap;
                        const float *previous = xRead - 1;
                        ++ap;
                        acc = coefficient * *xRead + acc;
                        xRead = previous;
                    } while (xRead != xOut);
                    yOut[1] = static_cast<float>(acc);
                }
                ++order;
                ++xOut;
                ++yOut;
            } while (sampleCount != order);
        }
        return out;
    }

    int bandFilterOrderFor(float cutoffHz) {
        const double raw = (static_cast<double>(cutoffHz) * 2.0) / 0.05 - 1.0;
        const int order = raw < 0.0 ? 0 : static_cast<int>(std::round(raw));
        return std::clamp(order, 0, 17);
    }

    void newLowpassFilter(float cutoffHz, std::string_view filterType,
                          std::vector<float> *denominatorTapsOut,
                          std::vector<float> *numeratorTapsOut) {

        const int order = bandFilterOrderFor(cutoffHz);

        const bool isLowpass = (filterType == "lowpass");
        const auto &den = isLowpass ? kLowpassDenominator : kOtherDenominator;
        const auto &num = isLowpass ? kLowpassNumerator : kOtherNumerator;

        denominatorTapsOut->assign(den[order], den[order] + 5);
        numeratorTapsOut->assign(num[order], num[order] + 5);
    }

    std::vector<float> applyBandFilter(const float *inputSamples, int sampleCount,
                                       float lowerCutoff, float upperCutoff,
                                       std::string_view filterType) {
        if (sampleCount <= 0)
            return {};

        constexpr float kUnusedCutoff = 0.0f;

        if (filterType == "bandpass") {

            const auto high =
                applyBandFilter(inputSamples, sampleCount, lowerCutoff, kUnusedCutoff, "highpass");
            return applyBandFilter(high.data(), sampleCount, upperCutoff, kUnusedCutoff, "lowpass");
        }

        std::vector<float> denominatorTaps;
        std::vector<float> numeratorTaps;

        newLowpassFilter(lowerCutoff, filterType, &denominatorTaps, &numeratorTaps);
        const int order = kBandFilterOrder;

        const auto forward = iirFilter(numeratorTaps.data(), order, denominatorTaps.data(), order,
                                       inputSamples, sampleCount);

        std::vector<float> reversed(static_cast<std::size_t>(sampleCount));
        for (int i = 0; i < sampleCount; ++i) {
            reversed[static_cast<std::size_t>(i)] =
                forward[static_cast<std::size_t>(sampleCount - i - 1)];
        }
        const auto backward = iirFilter(numeratorTaps.data(), order, denominatorTaps.data(), order,
                                        reversed.data(), sampleCount);

        std::vector<float> out(static_cast<std::size_t>(sampleCount));
        for (int i = 0; i < sampleCount; ++i) {
            out[static_cast<std::size_t>(i)] =
                backward[static_cast<std::size_t>(sampleCount - i - 1)];
        }
        return out;
    }

}
