#include <more/Dsp/SynthParams.h>

namespace more::dsp {

    void initSynthParams(SynthParams &params, int bandCount) {

        params = SynthParams{};

        params.hop = 0x100;
        params.maxHarmonics = 0x50;
        params.noiseBandCount = 4;
        params.unknown0C = 0x36;
        params.unsetSentinel = -1.0f;
        params.unknown10 = 1;
        params.unknown14 = 0;
        params.unknown18 = 1;
        params.unknown1C = 1;
        params.unknown20 = 2.2f;
        params.windowLengthSec = 0.04f;
        params.maxHarmonicHz = 8000.0f;
        params.warpingCurveParam = 15000.0f;
        params.bandCount = bandCount;

        if (bandCount > 1) {
            params.bandEdges.assign(static_cast<std::size_t>(bandCount - 1), 0.0f);
            params.bandEdges[0] = 2000.0f;
            for (int index = 1; index < bandCount - 1; ++index) {
                params.bandEdges[static_cast<std::size_t>(index)] =
                    params.bandEdges[static_cast<std::size_t>(index) - 1] * 2.0f;
            }
        }

        params.sampleRate = 0;
        params.unknown40 = 0;
        params.unknown44 = 0;
        params.unknown48 = 0;
        params.unknown4C = 0;
    }

}
