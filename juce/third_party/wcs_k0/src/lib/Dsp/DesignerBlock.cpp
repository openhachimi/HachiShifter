#include <more/Dsp/DesignerBlock.h>

#include <cmath>

namespace more::dsp {
    namespace {

        typedef long double float10;
        typedef unsigned int uint;

#define ROUND(x) roundl((long double) (x))
#define ABS(x)   fabsl((long double) (x))

        float10 fcos(float10 x) {
            return cosl(x);
        }
        float10 fsin(float10 x) {
            return sinl(x);
        }
        float10 f2xm1(float10 x) {
            return powl(2.0L, x) - 1.0L;
        }
        float10 fscale(float10 x, float10 n) {
            return ldexpl(x, static_cast<int>(roundl(n)));
        }

        constexpr float k1 = 1.0f;
        constexpr float kDat92d0 = 1.0f;
        constexpr float kDat92e0 = 0.0f;
        constexpr float kDat92e4 = 1e9f;
        constexpr float kDat92e8 = 5e8f;
        constexpr double kDat92f0 = 3.14159265358979323846;
        constexpr double kDat92f8 = 1e-9;
        constexpr float kDat9300 = 2.0f;
        constexpr float kDat9304 = 0.5f;
        constexpr float kDat9308 = 3.0f;
        constexpr float kDat930c = 0.25f;
        constexpr float kDat9310 = 1e-8f;
        constexpr float kDat9314 = -1e9f;
        constexpr float kDat9318 = 1e18f;

#define _DAT_004b92d0 kDat92d0
#define DAT_004b92d0  kDat92d0
#define _DAT_004b92e0 kDat92e0
#define _DAT_004b92e4 kDat92e4
#define _DAT_004b92e8 kDat92e8
#define _DAT_004b92f0 kDat92f0
#define _DAT_004b92f8 kDat92f8
#define _DAT_004b9300 kDat9300
#define DAT_004b9304  kDat9304
#define _DAT_004b9304 kDat9304
#define _DAT_004b9308 kDat9308
#define _DAT_004b930c kDat930c
#define _DAT_004b9310 kDat9310
#define _DAT_004b9314 kDat9314
#define _DAT_004b9318 kDat9318

    }
    constexpr int kIterationCap = 400;

    void designBlock(float *in_EAX, float param_1, float param_2, float param_3, float param_4,
                     float param_5)

    {
        float fVar1;
        float fVar2;
        float fVar3;
        float fVar4;
        float fVar5;
        double dVar6;
        float10 fVar7;
        bool bVar8;

        float10 fVar9;
        float10 fVar10;
        float10 fVar11;
        float10 fVar12;
        float10 fVar13;
        float10 fVar14;
        float10 fVar15;
        float10 fVar16;
        float10 fVar17;
        float10 fVar18;
        float10 fVar19;
        float local_50;
        float local_4c;
        float local_34;
        float local_30;
        float local_1c;

        fVar9 = (float10) param_1;
        fVar10 = (float10) param_2 * fVar9;
        fVar1 = (float) fVar10;
        fVar17 = (float10) param_4 * fVar9;
        fVar2 = (float) ((float10) _DAT_004b92f0 / ((float10) param_3 * fVar9));
        fVar7 = (float10) fcos(fVar10 * (float10) fVar2);
        fVar11 = (float10) fsin(fVar10 * (float10) fVar2);
        fVar3 = (float) fVar11;
        fVar4 = (float) fVar17;
        local_34 = (float) ((float10) _DAT_004b9300 / ((float10) _DAT_004b92f8 + fVar17));
        fVar10 = fVar10 - fVar9;
        fVar11 = (float10) 1;
        fVar12 = fVar10 * (float10) 1.4426950408889634;
        fVar13 = ROUND(fVar12);
        fVar12 = (float10) f2xm1(fVar12 - fVar13);
        fVar12 = (float10) fscale(fVar12 + fVar11, fVar13);
        fVar12 = (fVar11 - fVar17) - fVar12;
        fVar13 = (float10) local_34;
        fVar19 = (float10) 1.4426950408889634 * fVar13 * fVar10;
        fVar17 = ROUND(fVar19);
        fVar19 = (float10) f2xm1(fVar19 - fVar17);
        fVar17 = (float10) fscale(fVar19 + fVar11, fVar17);
        fVar17 = (fVar11 - (float10) fVar4 * fVar13) - fVar17;
        if (fVar17 * fVar12 < (float10) 0) {
            fVar18 = ABS(fVar17);
            fVar19 = fVar17;
            fVar13 = fVar11;
            if (ABS(fVar12) < fVar18) {
                fVar13 = (float10) local_34;
                local_34 = (float) fVar11;
                fVar18 = ABS(fVar12);
                fVar19 = fVar12;
                fVar12 = fVar17;
            }
            bVar8 = true;
            fVar17 = (float10) local_34;
            fVar15 = fVar12;
            fVar11 = fVar13;
            for (int iteration = 0; iteration < kIterationCap; ++iteration) {
                fVar16 = fVar19;
                fVar14 = fVar17;
                local_50 = (float) fVar11;
                if ((fVar18 <= (float10) _DAT_004b9310) ||
                    (ABS(fVar13 - fVar14) <= (float10) _DAT_004b9310))
                    break;
                if ((fVar12 == fVar15) || (fVar15 == fVar16)) {
                    fVar17 = ((fVar14 - fVar13) * fVar16) / (fVar12 - fVar16) + fVar14;
                } else {
                    fVar17 = (float10) (float) (fVar12 * fVar15 * fVar14) /
                                 ((fVar16 - fVar12) * (fVar16 - fVar15)) +
                             (fVar15 * fVar16 * fVar13) / ((fVar12 - fVar16) * (fVar12 - fVar15)) +
                             (fVar12 * fVar16 * (float10) local_50) /
                                 ((fVar15 - fVar16) * (fVar15 - fVar12));
                }
                bool useMidpoint = false;
                if ((fVar17 <
                     (fVar13 * (float10) _DAT_004b9308 + fVar14) * (float10) _DAT_004b930c) ||
                    (fVar14 < fVar17)) {

                    useMidpoint = true;
                } else if (bVar8) {

                    useMidpoint = (ABS(fVar14 - (float10) local_50) * (float10) DAT_004b9304 <=
                                   ABS(fVar17 - fVar14));
                    if (!useMidpoint) {
                        bVar8 = false;
                        useMidpoint = ABS(fVar14 - (float10) local_50) < (float10) _DAT_004b9310;
                    }
                } else {

                    useMidpoint =
                        (ABS((float10) local_50 - (float10) local_30) * (float10) DAT_004b9304 <=
                         ABS(fVar17 - fVar14)) ||
                        (ABS((float10) local_50 - (float10) local_30) < (float10) _DAT_004b9310);
                }
                if (useMidpoint) {
                    fVar17 = (fVar13 + fVar14) * (float10) DAT_004b9304;
                    if ((fVar17 == fVar14) || (fVar17 == fVar13))
                        break;
                    bVar8 = true;
                }
                fVar19 = (float10) 1.4426950408889634 * (float10) (float) fVar10 * fVar17;
                fVar11 = ROUND(fVar19);
                fVar19 = (float10) f2xm1(fVar19 - fVar11);
                fVar11 = (float10) fscale(fVar19 + (float10) 1, fVar11);
                fVar19 = ((float10) 1 - fVar11) - (float10) fVar4 * fVar17;
                fVar11 = fVar14;
                fVar15 = fVar16;
                if (fVar12 * fVar19 < (float10) 0) {
                    fVar18 = ABS(fVar19);
                    fVar11 = fVar17;
                    fVar15 = fVar19;
                    fVar19 = fVar12;
                    fVar17 = fVar13;
                }
                local_4c = (float) fVar18;
                fVar13 = fVar11;
                fVar12 = fVar15;
                if ((float10) local_4c <= ABS(fVar19)) {
                    fVar13 = fVar17;
                    fVar12 = fVar19;
                    fVar19 = fVar15;
                    fVar17 = fVar11;
                }
                local_30 = local_50;
                fVar18 = ABS(fVar19);
                fVar15 = fVar16;
                fVar11 = fVar14;
            }
        } else {
            fVar14 = (fVar13 + fVar11) * (float10) DAT_004b9304;
        }
        local_34 = (float) fVar14;
        fVar12 = (float10) local_34;
        fVar10 = (float10) (float) fVar10;
        fVar11 = (float10) 1;
        fVar13 = fVar12 * fVar10 * (float10) 1.4426950408889634;
        fVar17 = ROUND(fVar13);
        fVar13 = (float10) f2xm1(fVar13 - fVar17);
        fVar13 = (float10) fscale(fVar13 + fVar11, fVar17);
        fVar5 = (float) ((fVar11 - fVar13) / (fVar12 * fVar12 * (float10) fVar4) +
                         (fVar13 * fVar10) / ((float10) fVar4 * fVar12));
        fVar10 = (float10) fVar2;
        fVar13 = fVar10 * fVar10;
        dVar6 = (double) ((float10) (float) fVar7 * fVar10);
        fVar17 = (float10) fVar3;
        fVar18 = (fVar10 - (float10) dVar6) + fVar17 * fVar13 * (float10) fVar5;
        fVar19 = (float10) fVar1 * (float10) _DAT_004b9314 * (float10) 1.4426950408889634;
        fVar12 = ROUND(fVar19);
        fVar19 = (float10) f2xm1(fVar19 - fVar12);
        fVar11 = (float10) fscale(fVar19 + fVar11, fVar12);
        fVar12 = (float10) _DAT_004b92e4;
        fVar10 = fVar11 * fVar10 + (float10) fVar5 * ((float10) _DAT_004b9318 + fVar13) * fVar17 +
                 (fVar17 * fVar12 - (float10) dVar6);
        fVar11 = (float10) 0;
        fVar17 = (float10) _DAT_004b92e8;
        if (fVar10 * fVar18 < fVar11) {
            fVar14 = ABS(fVar10);
            fVar19 = fVar11;
            fVar15 = fVar18;
            if (ABS(fVar18) < fVar14) {
                fVar14 = ABS(fVar18);
                fVar19 = fVar12;
                fVar15 = fVar10;
                fVar10 = fVar18;
                fVar12 = fVar11;
            }
            bVar8 = true;
            fVar18 = fVar15;
            fVar11 = fVar19;
            for (int iteration = 0; iteration < kIterationCap; ++iteration) {
                fVar17 = fVar12;
                local_50 = (float) fVar11;
                if ((fVar14 <= (float10) _DAT_004b9310) ||
                    (ABS(fVar19 - fVar17) <= (float10) _DAT_004b9310))
                    break;
                if ((fVar15 == fVar18) || (fVar18 == fVar10)) {
                    fVar12 = ((fVar17 - fVar19) * fVar10) / (fVar15 - fVar10) + fVar17;
                } else {
                    fVar12 = (fVar15 * fVar18 * fVar17) /
                                 ((fVar10 - fVar15) * (float10) (float) (fVar10 - fVar18)) +
                             (fVar18 * fVar10 * fVar19) / ((fVar15 - fVar10) * (fVar15 - fVar18)) +
                             ((float10) local_50 * fVar15 * fVar10) /
                                 ((fVar18 - fVar10) * (fVar18 - fVar15));
                }
                bool useMidpoint = false;
                if ((fVar12 <
                     (fVar19 * (float10) _DAT_004b9308 + fVar17) * (float10) _DAT_004b930c) ||
                    (fVar17 < fVar12)) {

                    useMidpoint = true;
                } else if (bVar8) {

                    useMidpoint = (ABS(fVar17 - (float10) local_50) * (float10) DAT_004b9304 <=
                                   ABS(fVar12 - fVar17));
                    if (!useMidpoint) {
                        bVar8 = false;
                        useMidpoint = ABS(fVar17 - (float10) local_50) < (float10) _DAT_004b9310;
                    }
                } else {

                    useMidpoint =
                        (ABS((float10) local_50 - (float10) local_1c) * (float10) DAT_004b9304 <=
                         ABS(fVar12 - fVar17)) ||
                        (ABS((float10) local_50 - (float10) local_1c) < (float10) _DAT_004b9310);
                }
                if (useMidpoint) {
                    fVar12 = (fVar19 + fVar17) * (float10) DAT_004b9304;
                    if ((fVar12 == fVar17) || (fVar12 == fVar19))
                        break;
                    bVar8 = true;
                }
                fVar18 = (float10) 1.4426950408889634 * -fVar12 * (float10) fVar1;
                fVar11 = ROUND(fVar18);
                fVar18 = (float10) f2xm1(fVar18 - fVar11);
                fVar11 = (float10) fscale(fVar18 + (float10) _DAT_004b92d0, fVar11);
                fVar16 = (fVar11 * (float10) fVar2 - (float10) dVar6) + (float10) fVar3 * fVar12 +
                         (fVar12 * fVar12 + (float10) (float) fVar13) * (float10) (fVar3 * fVar5);
                fVar11 = fVar17;
                fVar18 = fVar10;
                if (fVar15 * fVar16 < (float10) 0) {
                    fVar14 = ABS(fVar16);
                    fVar11 = fVar12;
                    fVar18 = fVar16;
                    fVar16 = fVar15;
                    fVar12 = fVar19;
                }
                local_4c = (float) fVar14;
                fVar19 = fVar11;
                fVar15 = fVar18;
                if ((float10) local_4c <= ABS(fVar16)) {
                    fVar19 = fVar12;
                    fVar15 = fVar16;
                    fVar16 = fVar18;
                    fVar12 = fVar11;
                }
                local_1c = local_50;
                fVar14 = ABS(fVar16);
                fVar18 = fVar10;
                fVar10 = fVar16;
                fVar11 = fVar17;
            }
        }
        fVar12 = (float10) 1.4426950408889634 * (float10) fVar1 * fVar17;
        fVar11 = ROUND(fVar12);
        fVar12 = (float10) f2xm1(fVar12 - fVar11);
        fVar11 = (float10) fscale(fVar12 + (float10) _DAT_004b92d0, fVar11);
        *in_EAX = param_1;
        in_EAX[1] = fVar1;
        in_EAX[2] = (float) ((float10) param_3 * fVar9);
        in_EAX[3] = fVar4;
        in_EAX[4] = fVar2;
        in_EAX[5] = fVar3;
        in_EAX[6] = (float) fVar7;
        in_EAX[7] = local_34;
        in_EAX[8] = fVar5;
        in_EAX[9] = (float) fVar17;
        in_EAX[10] = (float) (-(float10) param_5 / (fVar11 * (float10) fVar3));
        return;
    }

}
