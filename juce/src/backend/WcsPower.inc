// One-sided power per bin, summed before the Mel transform. Model noise is
// already gain-weighted by mergeFrame; never apply the author envelope twice.
constexpr int wcsFft=2048,wcsBins=wcsFft/2+1;
void addModelPower(float* dst,llsm_container* frame,double rate,bool includeHarmonics)
{
    auto* nm=residual(frame);auto* res=field(frame,LLSM_FRAME_PSDRES);
    const int n=res?llsm_fparray_length(res):0;
    if(nm&&nm->psd&&nm->npsd>0)for(int i=0;i<wcsBins;++i){
        const double x=double(i)*(nm->npsd-1)/(wcsBins-1);const int j=int(x);
        const auto db=[&](int b){return nm->psd[b]+(b<n?res[b]-.375*10/std::log(10.):0.);};
        const auto value=db(j)+(db(std::min(j+1,nm->npsd-1))-db(j))*(x-j);
        dst[i]+=float(std::pow(10.,std::clamp(value,-180.,60.)*.1)*(rate/44100.)*((i==0||i==wcsBins-1)?1.:2.)/wcsFft);
    }
    if(!includeHarmonics)return;
    auto* hm=static_cast<llsm_hmframe*>(llsm_container_get(frame,LLSM_FRAME_HM));
    const double fundamental=*field(frame,LLSM_FRAME_F0)*wcsFft/rate;
    if(!hm||fundamental<=0)return;
    const double side=.25*std::clamp((fundamental-4.)*.5,0.,1.),centre=1-2*side;
    const double norm=2*(centre*centre+2*side*side);
    for(int h=0;h<hm->nhar;++h){
        const double pos=(h+1)*fundamental;if(pos>=wcsBins-1)break;
        const int bin=int(pos);const double frac=pos-bin;
        for(int j=-1;j<=1;++j){
            const double w=j==0?centre:side;
            const double p=hm->ampl[h]*hm->ampl[h]*w*w/norm;
            if(bin+j>=0)dst[bin+j]+=float((1-frac)*p);
            if(bin+j+1<wcsBins)dst[bin+j+1]+=float(frac*p);
        }
    }
}

struct MeasuredHarmonic
{
    juce::dsp::FFT fft{11};
    std::array<float,2*wcsFft> scratch{};
    std::array<float,wcsBins> before{},delta{};
    std::array<float,wcsFft> window{};
    float rd=0,sourceHz=0;
    MeasuredHarmonic(){for(int i=0;i<wcsFft;++i)window[i]=float(.5-.5*std::cos(juce::MathConstants<double>::twoPi*i/(wcsFft-1)));}
    void capture(llsm_container* f,float hz){
        auto* vt=field(f,LLSM_FRAME_VTMAGN);
        if(!vt||llsm_fparray_length(vt)!=wcsBins)throw std::runtime_error("HN vocal-tract grid mismatch");
        std::copy_n(vt,wcsBins,before.begin());rd=*field(f,LLSM_FRAME_RD);sourceHz=hz;
    }
    void accumulate(float* dst,llsm_container* f,const std::vector<float>& harmonic,double position,float gain,double rate){
        auto* vt=field(f,LLSM_FRAME_VTMAGN);
        for(int i=0;i<wcsBins;++i)delta[i]=vt[i]-before[i];
        if(!hachi_hn_glottal(rd,*field(f,LLSM_FRAME_RD),sourceHz,float(rate*.5),delta.data(),wcsBins))throw std::runtime_error("HN glottal response failed");
        const int start=int(std::lround(position))-wcsFft/2;
        for(int i=0;i<wcsFft;++i){int s=start+i;scratch[i]=(s<0||s>=int(harmonic.size()))?0.f:harmonic[s]*window[i];}
        fft.performRealOnlyForwardTransform(scratch.data(),true);
        const double scale=gain*gain/(wcsFft*(wcsFft-1)*.375);
        for(int i=0;i<wcsBins;++i){double x=scratch[2*i],y=scratch[2*i+1];
            const double shape=std::pow(10.,.1*std::clamp(delta[i],-60.f,36.f));
            dst[i]+=float((x*x+y*y)*scale*shape*((i==0||i==wcsBins-1)?1.:2.));}
    }
};
