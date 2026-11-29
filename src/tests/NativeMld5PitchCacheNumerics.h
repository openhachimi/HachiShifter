#pragma once
#include "../NativeMld5PitchCache.h"

namespace hachi::tests
{
inline bool nativeMld5PitchCacheNumerics()
{
    struct Knot { double timeSeconds; float relativeCents; bool voiced=true, hasManualTarget=false; };
    std::vector<Knot> knots;
    for (int i=0; i<=1200; ++i) knots.push_back({i/441.,80.f});
    std::vector<float> out(knots.size(),0.f);
    nativeMld5Pitch::apply(knots,60.,2.,2.,out);
    if (std::abs(out[600]-320.f)>.02f) return false;
    // Independent frequency response of two cascaded forward/backward IIRs
    // at an interior point, far from the endpoint taper or initial conditions.
    constexpr double pi=3.14159265358979323846, f=3., dt=1./441.;
    const auto response = [&](double tau){ const auto a=std::exp(-dt/tau);
        return (1-a)*(1-a)/(1+a*a-2*a*std::cos(2*pi*f*dt)); };
    for (auto& p:knots) p.relativeCents=float(65*std::sin(2*pi*f*p.timeSeconds));
    nativeMld5Pitch::apply(knots,60.,.4,1.6,out);
    const auto gain=(1+.6*response(.136))*(1-.6*response(.0036));
    for (std::size_t j=550;j<=650;++j)
        if (std::abs(out[j]-knots[j].relativeCents*gain)>.02) return false;
    nativeMld5Pitch::apply(knots,60.,1.,1.,out);
    for (std::size_t j=0;j<knots.size();++j) if(out[j]!=knots[j].relativeCents) return false;
    knots[600].voiced=false; knots[601].hasManualTarget=true;
    out[600]=13; out[601]=-76;
    nativeMld5Pitch::apply(knots,60.,.4,1.6,out);
    const auto before=out;
    for(std::size_t j=602;j<knots.size();++j) knots[j].relativeCents+=500;
    nativeMld5Pitch::apply(knots,60.,.4,1.6,out);
    if(!std::equal(before.begin(),before.begin()+602,out.begin()) || out[600]!=13 || out[601]!=-76) return false;
    // Local, external default-interface observations. Both endpoints distinguish
    // the reference-default cascade from the incompatible clean-spec taper.
    constexpr int indices[]={0,8,25,80,140,180,220,256};
    constexpr double factors[]={.45,.8999,.9001};
    constexpr double display[3][8]={{5994.621582,6004.155762,6018.048340,6045.200684,5992.158203,5962.003418,5974.963867,5980.752441},
        {5998.613281,6008.715332,6023.996582,6053.417969,5992.312500,5956.902344,5969.627441,5977.421387},
        {5998.615234,6008.717285,6023.999512,6053.421387,5992.312500,5956.900391,5969.625488,5977.419922}};
    constexpr double ratio[3][8]={{.996898115,.993793249,.988037646,.977875412,1.002251863,1.017017484,1.013678074,1.009913206},
        {.999199331,.996414065,.991438270,.982527912,1.002341151,1.014025211,1.010558367,1.007971883},
        {.999200463,.996415198,.991439939,.982529879,1.002341151,1.014024138,1.010557175,1.007971048}};
    knots.clear();
    for(int k=0;k<=256;++k)knots.push_back({k/441.,static_cast<float>((k<80?90.*k/80:k<180?90.-160.*(k-80)/100:-70.+40.*(k-180)/76)+11.*std::sin(2*pi*5*k/441.))});
    out.resize(knots.size());
    for(int i=0;i<3;++i){
        nativeMld5Pitch::apply(knots,60.,.65,factors[i],out);
        for(int j=0;j<8;++j){const int k=indices[j];
            if(std::abs((6000.+out[k])-display[i][j])>.002 ||
                std::abs(std::exp2((out[k]-knots[k].relativeCents)/1200.)-ratio[i][j])>.000002) return false;
        }
    }
    // A collinear extra host knot must not change the sampled source grid.
    auto irregular=knots; irregular.insert(irregular.begin()+38,{37.25/441.,.75f*knots[37].relativeCents+.25f*knots[38].relativeCents});
    std::vector<float> other(irregular.size());nativeMld5Pitch::apply(irregular,60.,.65,factors[2],other);
    for(std::size_t j=0;j<out.size();++j) if(std::abs(out[j]-other[j+(j>=38)])>.0001f) return false;
    return true;
}
}
