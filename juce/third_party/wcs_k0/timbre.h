#pragma once
#include <more/Dsp/SpectralBands.h>
#include <complex>

namespace hachi::wcs_k0 {
namespace {
using Controls = std::array<float,14>;
// Liljencrants-Fant derivative magnitude, adapted from ciglet (see licenses/LICENSE-ciglet.txt).
// Only the Rd range 0.5..2 used by MT is needed. Normalize frequency to one period.
struct Glottis {
    double te, ta, w, s, c, e, a, e0;
    explicit Glottis(double rd) {
        ta = (-1 + 4.8*rd)*.01;
        const double rk = (.224 + .118*rd);
        const double tp = 2*(.11*rd/(.5+1.2*rk)-ta)/rk;
        te = tp*(1+rk);
        w = 3.141592653589793/tp;
        s = std::sin(w*te);
        c = std::cos(w*te);
        double lo=0., hi=2./ta;
        for(int i=0;i<40;++i) {
            e=(lo+hi)*.5;
            if(1-std::exp((te-1)*e)>ta*e) lo=e; else hi=e;
        }
        const double z=std::exp((te-1)*e);
        const double area=(1-z)/(e*e*ta)+(te-1)*z/(e*ta);
        a=0;
        for(int i=0;i<8;++i) {
            const double t=w*std::exp(-a*te);
            a-=(s*area*(a*a+w*w)+s*a+t-w*c)/(2*s*area*a+s-te*t);
        }
        e0=-1/(std::exp(a*te)*s);
    }
    double magnitude(double ratio) const {
        using Z=std::complex<double>;
        const Z j(0,6.283185307179586*ratio), b=a-j;
        const Z open=e0*(w+std::exp(b*te)*(b*s-w*c))/(b*b+w*w);
        const Z close=std::exp(-j*te)*(e*(1-e*ta)*(1.-std::exp(-j*(1-te)))-e*ta*j)/(e*ta*j*(e+j));
        return std::max(1.e-12,std::abs(open+close));
    }
};

template<class T> float atBin(const T& v,double x) {
    if (v.empty()) return 0;
    x=std::clamp(x,0.,double(v.size()-1));
    const size_t i=size_t(x);
    return float(v[i]+(v[std::min(i+1,v.size()-1)]-v[i])*(x-i));
}

void applyTimbre(more::llsm::Model& model,const std::vector<Controls>& controls,const std::vector<float>& formants) {
    constexpr int last=1024;
    constexpr double db=20./2.302585092994046;
    const double ny=model.params.p11;
    using Grid=std::array<float,last+1>;
    std::vector<float> axis;
    Grid noiseBin{};
    for(size_t k=0;k<model.frames.size();++k) {
        auto& frame=model.frames[k];
        const auto& a=controls[k];
        if(a[10]>0) frame.p2b=a[10]*.01f;
        if(a[9]>0 && a[11]==0) for(auto& v:frame.logAmp) v+=float((1.-a[9]*.01)*.6931471805599453);
        if((formants[k]!=0 || std::any_of(a.begin(),a.begin()+7,[](float v){return v!=0;})) && ny>0) {
            // Decode to a uniform dB grid; write only deltas back to the native harmonic and warped noise grids.
            const double step=frame.f0/std::max(1,frame.ndim);
            auto& env=frame.residual.env;
            if(axis.size()!=env.size()+1) {
                axis=more::dsp::buildWarpedFrequencyAxis(0,float(ny),int(env.size()),model.params.p9);
                for(int i=0;i<=last;++i) {
                    const double hz=i*ny/last;
                    auto it=std::lower_bound(axis.begin(),axis.end(),float(hz));
                    const size_t j=it==axis.end()?axis.size()-1:size_t(it-axis.begin());
                    noiseBin[i]=j && axis[j]>axis[j-1]?float(j-1+(hz-axis[j-1])/(axis[j]-axis[j-1])):0;
                }
            }
            Grid original{},originalNoise{};
            for(int i=0;i<=last;++i) {
                original[i]=float(db*atBin(frame.logAmp,step>0?i*ny/last/step-1:0));
                originalNoise[i]=float(db*atBin(env,noiseBin[i]));
            }
            Grid tract=original, noise=originalNoise;
            auto warp=[&](double semitones) {
                if(std::abs(semitones)<1.e-5) return;
                const Grid old=tract;
                const double scale=std::exp2(-semitones/12.);
                for(int i=0;i<=last;++i) tract[i]=atBin(old,i*scale);
            };
            warp(-.09*std::clamp(a[0],-50.f,50.f));
            if(a[1]!=0) {
                const int pivot=std::min(last,int(1800./ny*last));
                const Grid old=tract;
                const double gamma=std::exp2(a[1]*.02);
                for(int i=1;i<pivot;++i) tract[i]=atBin(old,std::pow(double(i)/pivot,gamma)*pivot);
            }
            if(a[2]!=0) {
                const double amount=a[2]*(a[2]>0?.02:.01);
                const int radius=std::max(1,int(1200./ny*last));
                for(Grid* grid:{&tract,&noise}) {
                    std::array<double,last+2> sums{};
                    for(int i=0;i<=last;++i) sums[i+1]=sums[i]+(*grid)[i];
                    for(int i=0;i<=last;++i) {
                        int l=std::max(i-radius,0),h=std::min(i+radius,last)+1;
                        auto& v=(*grid)[i];
                        v+=float(std::clamp(amount*(v-(sums[h]-sums[l])/(h-l)),-12.,12.));
                        if(grid==&tract) v=std::max(v,-80.f);
                    }
                }
            }
            const auto bell=[](double x){return std::exp(-.5*x*x);};
            const double mt=a[5]*.01;
            for(int i=0;i<=last;++i) {
                const double hz=i*ny/last;
                if(a[3]!=0) tract[i]+=float(.12*a[3]*bell((hz-3000)/1200));
                if(mt!=0 && hz>1000) tract[i]=std::max(-80.f,tract[i]+float(std::clamp(mt*6*std::log2(hz/1000),-10.,10.)));
                if(frame.f0>0) noise[i]+=float(a[6]*(a[6]>0?.24:.12));
                if(a[4]!=0) tract[i]+=float(.01*a[4]*(-12*bell((hz-500)/180)+4*bell((hz-250)/80)));
            }
            if(mt!=0 && frame.f0>0) {
                const Glottis neutral(1.),edited(std::exp2(-mt));
                const double norm=neutral.magnitude(1)/edited.magnitude(1);
                for(int i=0;i<=last;++i) {
                    const double ratio=std::max(1.,i*ny/last/frame.f0);
                    tract[i]+=float(std::clamp(20*std::log10(norm*edited.magnitude(ratio)/neutral.magnitude(ratio)),-24.,24.));
                }
            }
            warp(formants[k]);
            for(int i=0;i<=last;++i) {tract[i]-=original[i];noise[i]-=originalNoise[i];}
            for(size_t i=0;i<frame.logAmp.size();++i) frame.logAmp[i]+=float(atBin(tract,(i+1)*step/ny*last)/db);
            for(size_t i=0;i<env.size();++i) env[i]+=float(atBin(noise,axis[i]/ny*last)/db);
        }
        if(a[11]>0) {
            const float gain=float(std::log(1.0000000001-std::max(a[11],a[9])*.01));
            for(auto& v:frame.logAmp) v+=gain;
        }
    }
}
}
}
