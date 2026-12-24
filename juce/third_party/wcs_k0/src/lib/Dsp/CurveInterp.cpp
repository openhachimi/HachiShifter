#include <more/Dsp/CurveInterp.h>
#include "mo_voice.h"

#include <algorithm>
#include <cstddef>

#include <more/Dsp/TableLerp.h>

namespace more::dsp {

    std::vector<float> interpolateCurve(const float *curve, int count, const float *queryAxis,
                                        float maxFrequency, float targetF0, float f15, float f28,float opening) {
        if (count <= 0)
            return {};
        std::vector<float> out(static_cast<std::size_t>(count), 0.0f);
        if (curve == nullptr || queryAxis == nullptr)
            return out;

        const float lowKnee = std::min(0.8f * maxFrequency, 4000.0f);
        const float highKnee = std::min(0.9f * maxFrequency, 8000.0f);
        const float lastQuery = queryAxis[count - 1];
        const float shiftedKnee = (1.0f - 0.01f * f15) * lowKnee;
        float middle = std::min(shiftedKnee, highKnee - 1000.0f);
        if (middle < 100.0f)
            middle = 100.0f;

        const float axisX[5] = {0.0f, targetF0, middle, highKnee, lastQuery};
        const float axisY[5] = {0.0f, targetF0, lowKnee, highKnee, lastQuery};
        const std::vector<float> warped = lerpTable(axisX, axisY, 5, queryAxis, count);

        const float upperAxis = 2.0f * lastQuery - queryAxis[count - 2];
        out = warpTableByValue(queryAxis[0], upperAxis, curve, count, warped.data(), count);

        if (f28 != 0.0f) {
            const float gain = (f28 >= 0.0f) ? f28 * 0.005f : 0.0025f * f28;
            for (float &value : out)
                value = gain * value + value;
        }

        if (opening != 0 && lastQuery>0) {
            const auto response=mo_opening(lastQuery);
            for(int i=0;i<count;i++) out[i]+=static_cast<float>(mo_opening_ln(response,queryAxis[i],targetF0,opening));
        }
        return out;
    }

}
