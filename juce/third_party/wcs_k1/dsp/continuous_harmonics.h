#ifndef WCS_CONTINUOUS_HARMONICS_H
#define WCS_CONTINUOUS_HARMONICS_H
/* Relative harmonic phases enter here BEFORE carrier phaseshift.
   One shared, double-precision carrier follows piecewise-linear F0 at sample
   rate. Interpolate each residual phase without overlapping two oscillators
   that can cancel each other. No frame-density-dependent normalization. */
static double wcs_phase_delta(double a, double b) {
  return remainder(b-a, 2.0*M_PI);
}
static double wcs_phase_slope(double a, double b) {
  if(a*b<=0.0)return 0.0;
  return a>0.0 ? fmin(a,b) : -fmin(-a,-b);
}
static double wcs_harm_amp(const llsm_frame* f,int h) {
  return f && f->f0>0 && f->sinu && h<f->sinu->nhar ? f->sinu->ampl[h] : 0.0;
}
static double wcs_harm_phase(const llsm_frame* f,int h) {
  return f && f->sinu && h<f->sinu->nhar ? f->sinu->phse[h] : 0.0;
}
static double wcs_harm_delta(const llsm_frame* a,const llsm_frame* b,int h) {
  if(wcs_harm_amp(a,h)<=0 || wcs_harm_amp(b,h)<=0)return 0;
  return wcs_phase_delta(wcs_harm_phase(a,h),wcs_harm_phase(b,h));
}
static int wcs_continuous_harmonics(const llsm_layer0* model,int fs,FP_TYPE* y,int ny) {
  int n=model->conf.nfrm,hop=model->conf.nhop,maxh=0;
  double carrier=0.0;
  if(n<1 || hop<1 || fs<1 || !y)return 0;
  for(int i=0;i<n;i++)if(model->frames[i]->sinu->nhar>maxh)maxh=model->frames[i]->sinu->nhar;
  /* Per-harmonic coefficients and per-hop trajectories, all bounded storage. */
  double* coef=(double*)calloc((size_t)(maxh>0?maxh:1)*6,sizeof(double));
  double* phase=(double*)malloc((size_t)hop*sizeof(double));
  double* freq=(double*)malloc((size_t)hop*sizeof(double));
  if(!coef||!phase||!freq){free(coef);free(phase);free(freq);return 0;}
  memset(y,0,(size_t)ny*sizeof(FP_TYPE));
  for(int i=0;i<n;i++){
    const llsm_frame* a=model->frames[i];
    const llsm_frame* b=i+1<n?model->frames[i+1]:a;
    double fa=a->f0>0?a->f0:0,fb=b->f0>0?b->f0:0;
    /* Fade amplitudes across V/UV boundaries without an artificial pitch dive. */
    if(fa<=0 && fb>0)fa=fb;
    if(fb<=0 && fa>0)fb=fa;
    int nh=a->sinu->nhar>b->sinu->nhar?a->sinu->nhar:b->sinu->nhar;
    for(int j=0;j<hop;j++){
      phase[j]=carrier;
      freq[j]=fa+(fb-fa)*(double)j/hop;
      double next=fa+(fb-fa)*(double)(j+1)/hop;
      carrier=remainder(carrier+M_PI*(freq[j]+next)/fs,2*M_PI);
    }
    for(int h=0;h<nh;h++){
      double* c=coef+6*h;
      c[0]=wcs_harm_amp(a,h);c[1]=i+1<n?wcs_harm_amp(b,h):0.0;
      c[2]=c[0]>0?wcs_harm_phase(a,h):wcs_harm_phase(b,h);
      c[3]=i+1<n?wcs_harm_delta(a,b,h):0.0;
      double prev=i>0?wcs_harm_delta(model->frames[i-1],a,h):c[3];
      double next=i+2<n?wcs_harm_delta(b,model->frames[i+2],h):c[3];
      c[4]=wcs_phase_slope(prev,c[3]);c[5]=wcs_phase_slope(c[3],next);
    }
    for(int j=0;j<hop && i*hop+j<ny;j++){
      double q=(double)j/hop,q2=q*q,q3=q2*q;
      double blend=0.5-0.5*cos(M_PI*q),sum=0;
      double h10=q3-2*q2+q,h01=-2*q3+3*q2,h11=q3-q2;
      for(int h=0;h<nh;h++){
        const double* c=coef+6*h;
        double amp=c[0]+blend*(c[1]-c[0]);
        if(amp<=0)continue;
        double hz=(h+1)*freq[j];
        if(hz>=0.5*fs)continue;
        if(hz>0.45*fs)amp*=0.5+0.5*cos(M_PI*(hz-0.45*fs)/(0.05*fs));
        double residual=c[2]+h10*c[4]+h01*c[3]+h11*c[5];
        sum+=amp*cos((h+1)*phase[j]+residual);
      }
      if(i==0)sum*=blend;
      y[i*hop+j]=(FP_TYPE)sum;
    }
  }
  free(coef);free(phase);free(freq);return 1;
}
#endif
