/* Native-only wrappers around the isolated WCSNDM 0.0803 DSP units.
   Inputs are host Hz/seconds, never note names or a pitch-bend stream. */
#include <stdlib.h>
#include <math.h>
#include <ciglet/ciglet.h>
#include <llsm.h>
#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif
#include "pk_phase.h"
int hachi_pk_source(llsm_chunk* chunk){return wcs_pk_source_phase(chunk);}
// HN retains the measured partial positions. Only the normalised glottal
// response difference is transferred, at the original source frequencies.
int hachi_hn_glottal(float before,float after,float f0,float nyquist,float* db,int bins){
    if(before==after||f0<=0||f0>=nyquist)return 1;
    if(!(before>0&&after>0&&isfinite(f0)&&f0>=20&&bins>1))return 0;
    const int count=(int)(nyquist/f0);
    float* freq=calloc(count,sizeof(float));if(!freq)return 0;
    for(int i=0;i<count;i++)freq[i]=f0*(i+1);
    float* a=lfmodel_spectrum(lfmodel_from_rd(before,1./f0,1),freq,count,NULL);
    float* b=lfmodel_spectrum(lfmodel_from_rd(after,1./f0,1),freq,count,NULL);
    if(!a||!b){free(a);free(b);free(freq);return 0;}
    for(int i=0;i<count;i++)freq[i]=(float)(20*log10(fmax(1.e-20,b[i]*a[0])/fmax(1.e-20,a[i]*b[0])));
    for(int i=0;i<bins;i++){
        const double x=fmax(0.,fmin(count-1.,i*nyquist/((bins-1)*f0)-1.));const int j=(int)x;
        db[i]+=freq[j]+(float)(x-j)*(freq[j+1<count?j+1:j]-freq[j]);
    }
    free(freq);free(a);free(b);return 1;
}
typedef struct {const float* hz;int count;double step;} PitchCurve;
static double pitchcurve_f0(const PitchCurve* pc,double seconds){
    double x=seconds/pc->step;int i=(int)x;
    if(i>=pc->count-1)return pc->hz[pc->count-1];
    double a=pc->hz[i],b=pc->hz[i+1];
    return a<=0||b<=0?(x-i<.5?a:b):a*pow(b/a,x-i);
}
#include "mo_grain.h"
int hachi_wcs_grains(float* y,int n,int fs,const float* hz,const float* depth,int count,double step){
    PitchCurve pc={hz,count,step};GrowlLane lane={calloc(count,sizeof(GrowlDepth)),count,step*fs};
    if(!lane.frames)return 0;
    for(int i=0;i<count;i++)lane.frames[i].mg=depth[i];
    int ok=mo_grains(y,n,fs,&pc,&lane);free(lane.frames);return ok;
}
