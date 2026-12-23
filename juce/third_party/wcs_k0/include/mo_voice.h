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
#endif
