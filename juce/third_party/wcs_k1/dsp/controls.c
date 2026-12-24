// K1 layer-1 edits, adapted for in-memory per-part clocks. GPL-3.0-or-later.
#include "controls.h"
#include "math-funcs.h"
#include "mo_voice.h"
#include "breath_gain.h"

enum { bins = 1025, max_harmonics = 400 };
static const double db_per_ln = 8.685889638065;

static float sample(const float* v, double p) {
    if (p >= bins - 1) return v[bins - 1];
    int i = (int)p;
    return (float)(v[i] + (p-i) * (v[i+1] - v[i]));
}

static void warp(float* v, double semitones) {
    if (fabs(semitones) < 1.e-5) return;
    const double ratio = exp2(-semitones/12.);
    float copy[bins];
    memcpy(copy, v, sizeof(copy));
    for (int i=0; i<bins; ++i) v[i] = sample(copy, i*ratio);
}

static double gaussian(double x) { return exp(-.5*x*x); }

static void edit_tract(float* v, const float* axis, double target, const double* a) {
    if (a[7] || a[9]>0 || a[11]>0) {
        MoOpening response = mo_opening(axis[bins-1]);
        double gain = mo_rough_harmonic_ln(a[9], a[11]);
        for (int i=0;i<bins;++i)
            v[i] += (float)(gain + (a[7] ? mo_opening_ln(response, axis[i], target, a[7]) : 0.));
    }
    warp(v,-.09*a[0]);
    if (a[1]!=0) {
        const double gamma=exp2(a[1]*.02);
        int pivot=0;
        while (pivot<bins-1 && axis[pivot]<1800) ++pivot;
        float copy[bins];
        memcpy(copy,v,sizeof(copy));
        for (int i=1;i<pivot;++i) v[i]=sample(copy,pow((double)i/pivot,gamma)*pivot);
    }
    if (a[2]!=0) {
        int radius=1;
        while (radius<bins-1 && axis[radius]<1200) ++radius;
        const double emphasis=a[2]*(a[2]>0?.02:.01);
        double sum[bins+1]={0};
        for (int i=0;i<bins;++i) sum[i+1]=sum[i]+v[i];
        for (int i=0;i<bins;++i) {
            int lo=max(i-radius,0), hi=min(i+radius+1,bins);
            double delta=emphasis*(v[i]-(float)((sum[hi]-sum[lo])/(hi-lo)));
            v[i]+=(float)fmax(-12./db_per_ln,fmin(12./db_per_ln,delta));
        }
    }
    if (!a[3] && !a[4] && !a[5]) return;
    for (int i=0;i<bins;++i) {
        double hz=axis[i];
        if (a[4]) v[i]+=(float)(.01*a[4]*(-12*gaussian((hz-500)/180)+4*gaussian((hz-250)/80))/db_per_ln);
        if (a[3]) v[i]+=(float)(.12*a[3]*gaussian((hz-3000)/1200)/db_per_ln);
        if (a[5] && hz>1000) v[i]+=(float)(fmax(-10.,fmin(10.,.06*a[5]*log2(hz/1000)))/db_per_ln);
    }
}

int hachi_k1_harmonics(const llsm_layer1* l, int i, int j, double f, double source, double target,
                       int n, float* axis, const double* a, double formant, float* amp, float* phase) {
    float tract[bins], hz[max_harmonics];
    if (n<1 || n>max_harmonics) return 0;
    for (int k=0;k<bins;++k) tract[k]=(float)((1-f)*l->vt_resp_magn[i][k]+f*l->vt_resp_magn[j][k]);
    warp(tract,formant);
    edit_tract(tract,axis,target,a);
    for (int k=0;k<n;++k) hz[k]=(float)(target*(k+1));
    float* magnitude=interp1(axis,tract,bins,hz,n);
    for (int k=0;k<n;++k) magnitude[k]=(float)exp(magnitude[k]);
    float* minimum=llsm_harmonic_minphase(magnitude,n);
    float* lip=interp1(axis,l->lip_resp_magn,bins,hz,n);
    float* lip_phase=interp1(axis,l->lip_resp_phse,bins,hz,n);
    if (a[8]) {
        double rd=(1-f)*l->vs_rd[i]+f*l->vs_rd[j];
        float* old=lfmodel_spectrum(lfmodel_from_rd(rd,1/target,1),hz,n,NULL);
        float* changed=lfmodel_spectrum(lfmodel_from_rd(mo_tension(rd,a[8]),1/target,1),hz,n,NULL);
        double norm=old[0]/fmax(1.e-12,changed[0]);
        for (int k=0;k<n;++k) magnitude[k]*=(float)(norm*changed[k]/fmax(1.e-12,old[k]));
        free(old); free(changed);
    }
    for (int k=0;k<n;++k) {
        double glottal=(1-f)*l->vs_har_ampl[i][k]+f*l->vs_har_ampl[j][k];
        double p=l->vs_har_phse[i][k], q=l->vs_har_phse[j][k];
        amp[k]=(float)(glottal*magnitude[k]*lip[k]*source/target);
        phase[k]=(float)(atan2((1-f)*sin(p)+f*sin(q),(1-f)*cos(p)+f*cos(q))+minimum[k]+lip_phase[k]);
    }
    free(magnitude); free(minimum); free(lip); free(lip_phase);
    return 1;
}

void hachi_k1_noise_edits(llsm_nosframe* noise, const llsm_frame* source, const float* axis, const double* a) {
    double breath=wcs_breath_db(a[6])/db_per_ln;
    for (int j=0;j<noise->nnos;++j) {
        if (a[11]>0 && source->sinu->nhar>0 && source->f0>0) {
            int h=(int)fmin(source->sinu->nhar-1,fmax(0.,round(axis[j]/source->f0)-1));
            noise->spec[j]=(float)mo_mc_noise_ln(noise->spec[j],source->sinu->ampl[h],axis[j],a[11]);
        }
        if (a[9] || breath) noise->spec[j]+=(float)(log(mo_breath_noise(a[9],axis[j]))+breath);
    }
}
