#ifndef WCS_MO_VOICE_H
#define WCS_MO_VOICE_H
#include <math.h>
/* MO 0.8.4. The envelope is in natural-log amplitude; callers convert only at the frame boundary. */
typedef struct { double pole, reference, radians_per_hz; } MoOpening;
static inline MoOpening mo_opening(double nyquist) {
    MoOpening m;
    m.radians_per_hz = 3.141592653589793 / nyquist;
    m.pole = exp(-150.0*m.radians_per_hz);
    double p=m.pole, p2=(double)(float)(p*p);
    m.reference=hypot(1.0-2*p*0.9999864101409912+p2*0.9999865889549255,p2*1.8702624515753996e-7);
    return m;
}
static inline double mo_sin(double x) {
    const double pi=3.141592653589793;
    x-=2*pi*floor(x/(2*pi)+0.5);
    double v=x*(1.2732395447351627-0.4052847345693511*fabs(x)), z=v*v;
    return 0.7844448685646057*v+copysign(z*((-0.0032225901*z+0.01512494)*z+0.20363937318325043),v);
}
static inline double mo_opening_ln(MoOpening m,double hz,double f0,double amount) {
    double p=m.pole, p2=(double)(float)(p*p);
    double a=3.141592653589793 + m.radians_per_hz*(hz-f0);
    double re=1+2*p*mo_sin(a+1.5707963267948966)+p2*mo_sin(2*a+1.5707963267948966);
    double im=2*p*mo_sin(a)+p2*mo_sin(2*a);
    return fmax(-100.,fmin(100.,amount))/300.*log(hypot(re,im)/m.reference);
}
static inline double mo_tension(double source,double amount) {
    static const float axis[76]={
        0.0199999996f, 0.17746f, 0.437530011f, 0.666920006f, 0.847289979f, 0.983470023f,
        1.08087003f, 1.17392004f, 1.25648999f, 1.32907999f, 1.40172994f, 1.47487998f,
        1.54062998f, 1.59776998f, 1.65341997f, 1.71218002f, 1.77128994f, 1.82457995f,
        1.86939001f, 1.90908003f, 1.94913006f, 1.99283004f, 2.03990006f, 2.08734012f,
        2.13109994f, 2.16819f, 2.19831991f, 2.22371006f, 2.24745011f, 2.27216005f,
        2.29938006f, 2.32963991f, 2.36271f, 2.39785004f, 2.43399f, 2.46992993f,
        2.50445008f, 2.53652f, 2.56545997f, 2.59096003f, 2.61312008f, 2.63235998f,
        2.64923f, 2.66434002f, 2.67822003f, 2.69130993f, 2.70396996f, 2.71640992f,
        2.72881007f, 2.74126005f, 2.75380993f, 2.76647997f, 2.77929997f, 2.79225993f,
        2.80536008f, 2.81858993f, 2.83192992f, 2.84541011f, 2.85897994f, 2.87266994f,
        2.88645005f, 2.90032005f, 2.9142499f, 2.92820001f, 2.94213009f, 2.95597005f,
        2.96959996f, 2.98181009f, 2.98586988f, 2.99078012f, 2.99627995f, 3.00204992f,
        3.00774002f, 3.01290989f, 3.01714993f, 3.01999998f,
        };
    double index=fmin(75.,fmax(0.,(source-.02)/.04));
    int i=(int)index;
    double q=axis[i]+(i<75?(index-i)*(axis[i+1]-axis[i]):0.)-fmax(-100.,fmin(100.,amount))*.01;
    if(q<=axis[0])return .02;
    if(q>=axis[75])return 3.02;
    int lo=0,hi=75;
    while(hi-lo>1){int mid=(lo+hi)/2;if(axis[mid]<=q)lo=mid;else hi=mid;}
    return .02+.04*(lo+(q-axis[lo])/(axis[hi]-axis[lo]));
}
static inline double mo_breath_noise(double amount,double hz) {
    double b=fmin(100.,fmax(-100.,amount));
    double gain=b<0?1+.008*b:1+.01*b;
    if(b>0 && hz<3000)gain*=1-.01*b*(1-hz/3000.);
    return fmax(1.e-10,gain);
}
/* Positive Mb attenuates the harmonic mix relative to residual noise. */
static inline double mo_breath_harmonic(double b) {return b>0?(1-fmin(100.,b)/100.)*0.6931471805599453:0.;}
/* 0x41657b..0x41659d: FLDLN2/FYL2X takes ln(linear band floor).
   The carrier FFT amplitude scale cancels when converting the floor back.
   0x4198a0..0x4198b2 applies ln(1.0000000001 - max(Mb,Mc)/100). */
static double mo_rough_harmonic_ln(double mb,double mc) {
    return mc>0 ? log(1.0000000001-.01*fmin(100.,fmax(mb,mc))) : mo_breath_harmonic(mb);
}
static double mo_mc_noise_ln(double noiseLn,double harmonic,double hz,double mc) {
    if(mc<=0 || harmonic<=0) return noiseLn;
    double strength=fmin(mc,100.);
    double tilt=hz<400 ? -5.+hz/160. : hz<1000 ? -2.5+(hz-400)/300. :
                hz<2000 ? -.5+(hz-1000)/2000. : 0.;
    double floorLn=log(fmax(1e-30,.005*strength*harmonic))+tilt;
    return fmax(noiseLn-(hz<400?.05*strength:0.),floorLn);
}
#endif
