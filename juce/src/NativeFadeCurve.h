#pragma once
#include <algorithm>
#include <cmath>
namespace hachi {
// Shared by source-assembly weights, the ordinary mixer and handle painting.
inline double nativeFadeCurve(double phase,double power,bool cosine,bool smoothstep=false)
{
    phase=std::clamp(phase,0.,1.);
    if(smoothstep)phase=phase*phase*(3.-2.*phase);
    else if(cosine)phase=.5-.5*std::cos(3.14159265358979323846*phase);
    return std::pow(phase,std::clamp(power,.125,8.));
}
}
