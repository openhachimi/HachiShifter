/* Moresampler's two-band, six-grain modulation for carriers without LMIX p2b.
   No edit is a zero delta; the dry carrier and the pitch timeline stay intact. */
typedef struct {double mg,MG,MC;} GrowlDepth;
typedef struct {GrowlDepth* frames; int count; double step;} GrowlLane;
static GrowlDepth growl_depth(const GrowlLane* lane,int sample) {
    double x=sample/lane->step;
    int i=(int)x; if(i>=lane->count-1)return lane->frames[lane->count-1];
    double f=x-i;
    GrowlDepth a=lane->frames[i],b=lane->frames[i+1];
    a.mg+=(b.mg-a.mg)*f; a.MG+=(b.MG-a.MG)*f; a.MC+=(b.MC-a.MC)*f;
    return a;
}
static double mo_crt_random(unsigned* state) {
    *state=*state*214013u+2531011u;
    return ((*state>>16)&32767u)/32768.;
}
static int mo_grains(FP_TYPE* y,int n,int fs,const PitchCurve* pc,const GrowlLane* lane) {
    static const double phaseGain[6]={-.89830506,-.69491524,-.1864407,.62711865,.8305084,.32203388};
    float* low=calloc(n,sizeof(float)); float* delta=calloc(n,sizeof(float));
    int* pulses=malloc(sizeof(int)*(size_t)n);
    if(!low || !delta || !pulses){free(low);free(delta);free(pulses);return 0;}
    int count=0;double phase=1.;
    for(int i=0;i<n;i++){
        double f0=pitchcurve_f0(pc,(double)i/fs);
        if(f0<=20){phase=1.;continue;}
        if(phase>=1.){pulses[count++]=i;phase-=1.;}
        phase+=fmin(.5,f0/fs);
    }
    double taps[32],total=0;
    for(int j=0;j<32;j++){
        double x=j-15.5,cut=1500./fs;
        taps[j]=sin(2*M_PI*cut*x)/(M_PI*x)*(.5-.5*cos(2*M_PI*j/31.));total+=taps[j];
    }
    for(int i=0;i<n;i++){
        double s=0;
        for(int j=0;j<32;j++){int k=i+16-j;if(k>=0&&k<n)s+=y[k]*taps[j];}
        low[i]=(float)(s/total);
    }
    unsigned rng=1;
    for(int band=0;band<2;band++) for(int g=0;g<count;g++){
        if(count<2)break;
        int pos=pulses[g],left=g?pos-pulses[g-1]:pulses[1]-pos;
        int half=(g>=2 && g+1<count)?(int)fmin(left,pulses[g+1]-pos):left;
        if(half<1 || half>fs/20)continue;
        double blend=band?.5:.1,depth=growl_depth(lane,pos).mg;
        int shift=band?(int)lround(.03*depth*half*(cos(g*M_PI/3)-.5+mo_crt_random(&rng))):0;
        double amp=1.+1.5*depth*((mo_crt_random(&rng)-.5)*.3+blend*phaseGain[g%6]);
        mo_crt_random(&rng);
        if(depth<=0)continue;
        for(int k=0;k<2*half;k++){
            int i=pos-half+k,d=i+shift;if(i<0||i>=n||d<0||d>=n)continue;
            double w=.5-.5*cos(k*2.*M_PI/(2*half-1));
            double v=w*(band?y[i]-low[i]:low[i]);
            delta[i]-=(float)v;delta[d]+=(float)(amp*v);
        }
    }
    for(int i=0;i<n;i++)y[i]+=delta[i];
    free(low);free(delta);free(pulses);return 1;
}
