// Native WCSNDM 0.0803 adaptations. All times are group-local seconds.
using Frame=std::unique_ptr<llsm_container,decltype(&llsm_delete_container)>;
float* field(llsm_container* f,int key){return static_cast<float*>(llsm_container_get(f,key));}
llsm_nmframe* residual(llsm_container* f){return static_cast<llsm_nmframe*>(llsm_container_get(f,LLSM_FRAME_NM));}
void emphasise(float* bins,int n,double nyquist,float amount,bool tract)
{
    if(!bins||n<3||amount==0)return;
    const int half=std::max(1,int(1200*(n-1)/nyquist));
    std::vector<double> integral(n+1);
    for(int i=0;i<n;++i)integral[i+1]=integral[i]+bins[i];
    for(int i=0;i<n;++i){const int l=std::max(0,i-half),r=std::min(n,i+half+1);
        bins[i]+=float(std::clamp((bins[i]-(integral[r]-integral[l])/(r-l))*amount*(amount>0?.02:.01),-12.,12.));
        if(tract)bins[i]=std::max(-80.f,bins[i]);}
}
void editFrame(llsm_container* frame,const WcsValues& v,double nyquist,float formant)
{
    const float hz=*field(frame,LLSM_FRAME_F0);
    auto* env=field(frame,LLSM_FRAME_VTMAGN);auto* rd=field(frame,LLSM_FRAME_RD);auto* nm=residual(frame);
    const int n=env?llsm_fparray_length(env):0;
    if(hz>0&&rd&&v[8])*rd=float(mo_tension(*rd,v[8]));
    if(hz>0&&rd&&v[5])*rd=std::clamp(*rd*std::exp2(-v[5]*.01f),.1f,6.f);
    if(nm&&nm->psd){
        if(hz>0&&(v[6]||v[9]||v[11]))for(int i=0;i<nm->npsd;i++){
            double x=double(i)/std::max(1,nm->npsd-1),f=x*nyquist;
            if(n&&v[11])nm->psd[i]=float(8.685889638*mo_mc_noise_ln(nm->psd[i]/8.685889638,std::pow(10.,env[int(x*(n-1))]/20.),f,v[11]));
            nm->psd[i]+=float(wcs_breath_db(v[6])+20*std::log10(mo_breath_noise(v[9],f)));}
        emphasise(nm->psd,nm->npsd,nyquist,v[2],false);
    }
    if(n<2||hz<=0)return;
    if(v[7]||v[9]>0||v[11]){auto shape=mo_opening(nyquist);const double amp=mo_rough_harmonic_ln(v[9],v[11]);
        for(int i=0;i<n;i++)env[i]+=float(8.685889638*(amp+mo_opening_ln(shape,i*nyquist/(n-1),hz,v[7])));}
    shiftVocalTract(env,formant-.09f*v[0]);
    if(v[1]){const int pivot=std::min(n-1,int(1800.*(n-1)/nyquist));std::vector<float> copy(env,env+pivot+1);
        for(int i=1;i<pivot;++i)env[i]=curveAt(copy,pivot*std::pow(double(i)/pivot,std::exp2(v[1]*.02)));}
    emphasise(env,n,nyquist,v[2],true);
    const auto bell=[](double x){return std::exp(-.5*x*x);};
    if(v[3]||v[4]||v[5])for(int i=0;i<n;++i){const double f=i*nyquist/(n-1);
        env[i]+=float(v[3]*.12*bell((f-3000)/1200)+v[4]*(-.12*bell((f-500)/180)+.04*bell((f-250)/80)));
        if(v[5]&&f>1000)env[i]=std::max(-80.f,env[i]+float(std::clamp(.06*v[5]*std::log2(f/1000.),-10.,10.)));}
}

// Add coherent vocal amplitudes but independent noise powers. Preserve a
// voiced donor's phase/Rd when a consonant contributes only noise.
void mergeFrame(llsm_container*& dst,Frame src,float gain,float previous)
{
    auto* f=src.get();auto* nm=residual(f);auto* vt=field(f,LLSM_FRAME_VTMAGN);
    const float db=20*std::log10(gain);
    if(vt)for(int i=0;i<llsm_fparray_length(vt);++i)vt[i]+=db;
    for(int i=0;i<nm->npsd;++i)nm->psd[i]+=db;
    if(!dst){dst=src.release();return;}
    if(*field(dst,LLSM_FRAME_F0)<=0&&*field(f,LLSM_FRAME_F0)>0){auto* old=dst;dst=src.release();src.reset(old);f=old;std::swap(previous,gain);}
    auto* a=residual(dst);auto* b=residual(f);
    if(a->npsd!=b->npsd)throw std::runtime_error("WCS noise grid mismatch");
    const auto addDb=[](float a,float b,float scale){return std::max(a,b)+scale*std::log10(1.f+std::pow(10.f,-std::abs(a-b)/scale));};
    for(int i=0;i<a->npsd;++i)a->psd[i]=addDb(a->psd[i],b->psd[i],10);
    const float w=gain/(previous+gain);
    for(int i=0;i<std::min(a->nchannel,b->nchannel);++i)a->edc[i]+=w*(b->edc[i]-a->edc[i]);
    if(*field(f,LLSM_FRAME_F0)<=0)return;
    auto* x=field(dst,LLSM_FRAME_VTMAGN);auto* y=field(f,LLSM_FRAME_VTMAGN);
    if(!x||!y||llsm_fparray_length(x)!=llsm_fparray_length(y))throw std::runtime_error("WCS tract grid mismatch");
    for(int i=0;i<llsm_fparray_length(x);++i)x[i]=addDb(x[i],y[i],20);
    auto* phase=field(dst,LLSM_FRAME_VSPHSE);auto* next=field(f,LLSM_FRAME_VSPHSE);
    for(int i=0;i<std::min(llsm_fparray_length(phase),llsm_fparray_length(next));++i)phase[i]=circularInterpolate(phase[i],next[i],w);
    auto* rd=field(dst,LLSM_FRAME_RD);*rd+=w*(*field(f,LLSM_FRAME_RD)-*rd);
}
float pitchAt(const std::vector<float>& values,double x)
{
    if(values.empty())return 0;
    x=std::clamp(x,0.,double(values.size()-1));const size_t i=size_t(x);
    const float a=values[i],b=values[std::min(i+1,values.size()-1)];
    return a<=0||b<=0?(x-i<.5?a:b):a+float(x-i)*(b-a);
}
// V1 uses the K2 harmonic component. Reconstruct extra frames on fast bends
// only, leaving the original noise clock and saved pitch knots untouched.
int harmonicDensity(const std::vector<float>& hz)
{
    double slope=0;
    for(size_t i=1;i<hz.size();++i)if(hz[i-1]>50&&hz[i]>50)
        slope=std::max(slope,std::abs(12.*std::log2(double(hz[i])/hz[i-1])));
    return std::clamp(int(std::ceil(slope/.4)),1,6);
}
std::vector<float> denseHarmonics(llsm_chunk* group,llsm_soptions* opts,const std::vector<float>& hz,
                                  double rate,double step,int samples,int density,const std::function<bool()>& cancel)
{
    const double hop=step*rate/density;
    const int half=std::max(2,int(std::ceil(hop)));
    std::vector<float> output(samples);
    double phase=0,previous=0;
    constexpr double tau=juce::MathConstants<double>::twoPi;
    for(int k=0;k<=int(hz.size()-1)*density;++k){
        if((k%128)==0&&cancel&&cancel())return {};
        const auto a=size_t(k/density),b=std::min(a+1,hz.size()-1);
        const double x=double(k%density)/density;
        const bool both=hz[a]>0&&hz[b]>0;
        const double f=both?hz[a]*std::pow(double(hz[b])/hz[a],x):(x<.5?hz[a]:hz[b]);
        // Trapezoidal integration in double precision across the whole group.
        if(k==0)phase=tau*f*step;
        else phase=std::remainder(phase+tau*hop/rate*(previous>0&&f>0?.5*(previous+f):std::max(previous,f)),tau);
        previous=f;if(f<=0)continue;
        Frame frame(llsm_copy_container(group->frames[!both&&x>=.5?b:a]),llsm_delete_container);
        if(!frame)throw std::bad_alloc();
        if(both&&x>0)interpolateLayer1(frame.get(),group->frames[b],float(x));
        *field(frame.get(),LLSM_FRAME_F0)=float(f);
        llsm_frame_tolayer0(frame.get(),group->conf);
        auto* hm=static_cast<llsm_hmframe*>(llsm_container_get(frame.get(),LLSM_FRAME_HM));
        if(!hm||hm->nhar<1)throw std::runtime_error("Missing V1 harmonic frame");
        const double centre=k*hop;const int base=int(std::lround(centre));
        const double angle=phase-(centre-base)*tau*f/rate;
        for(int j=0;j<hm->nhar;++j)hm->phse[j]=float(std::remainder(hm->phse[j]+angle*(j+1),tau));
        std::unique_ptr<float,decltype(&std::free)> wave(llsm_synthesize_harmonic_frame_auto(opts,hm->ampl,hm->phse,hm->nhar,float(f/rate),2*half),std::free);
        if(!wave)throw std::bad_alloc();
        for(int j=0;j<2*half;++j){const int s=base+j-half;if(s<0||s>=samples)continue;
            const double z=(s-centre)/hop;if(std::abs(z)<1)output[s]+=float((.5+.5*std::cos(.5*tau*z))*wave.get()[j]);}
    }
    return output;
}
// Match the donor noise RMS to the harmonic kernel's noise, once for the
// assembled phrase. Never amplify silence or normalise individual owners.
double noiseScale(const float* donor,const float* reference,int samples)
{
    double a=0,b=0;
    for(int i=0;i<samples;++i){a+=double(donor[i])*donor[i];b+=double(reference[i])*reference[i];}
    if(!std::isfinite(a)||!std::isfinite(b))throw std::runtime_error("Invalid WCS noise energy");
    return a>samples*1.e-18?std::sqrt(b/a):1.;
}
// Phase-locked subharmonic and periodic jitter/shimmer. No process-global RNG.
void texture(float* y,int n,double rate,double step,const std::vector<float>& hz,const std::vector<WcsValues>& controls,bool k0)
{
    if(!k0&&std::any_of(controls.begin(),controls.end(),[](auto& v){return v[10]>0;})){
        std::vector<float> depth;for(auto& v:controls)depth.push_back(v[10]*.01f);
        if(!hachi_wcs_grains(y,n,int(rate),hz.data(),depth.data(),int(depth.size()),step))throw std::bad_alloc();}
    if(std::none_of(controls.begin(),controls.end(),[](auto& v){return v[12]||v[13];}))return;
    const std::vector<float> dry(y,y+n);juce::Random rng(267);double cycles=0,prev=0,next=0,amp=0,ampNext=0;
    for(int i=0;i<n;++i){const double x=i/(step*rate);auto f=hz[std::min(size_t(x),hz.size()-1)];
        if(f<=0){cycles=0;continue;}
        auto v=sampleTone(controls,x);double phase=cycles-std::floor(cycles);
        if(phase<f/rate){prev=next;next=rng.nextDouble()*2-1;amp=ampNext;ampNext=rng.nextDouble()*2-1;}
        if(v[12]||v[13]){auto offset=(prev+(next-prev)*phase)*.0003*v[13]*rate/f;
            y[i]=curveAt(dry,std::clamp(i+offset,0.,double(n-1)))*float((1+.005*v[13]*(amp+(ampNext-amp)*phase))*(1+.006*v[12]*std::cos(juce::MathConstants<double>::pi*cycles)));}
        cycles+=f/rate;}
}
}

} // namespace hachi::backend
#include "WcsAnalysisCache.inc"

namespace hachi::backend
{
namespace
{
#include "WcsPower.inc"
using Components=WcsNativeRenderer::Components;
juce::AudioBuffer<float> renderKernel(const juce::AudioBuffer<float>& source,int samples,double rate,
    const Mld5FileRenderRequest& r,juce::AudioBuffer<float>* noise,const std::function<bool()>& cancel,Components* evidence)
{
    if(noise)noise->setSize(0,0);
    const bool neural=isWcsNeural(r.pitchBackend),hn=r.pitchBackend==PitchRenderBackend::wcsHN;
    if(neural&&!wcs_neural::available(r.hifiganModelDirectory,hn))
        throw std::runtime_error(hn?"HN requires PC-NSF-HiFiGAN and HN-SEP models":"HF requires a PC-NSF-HiFiGAN model");
    const bool k0=r.pitchBackend==PitchRenderBackend::wcsK0,pk=r.pitchBackend==PitchRenderBackend::wcsPK;
    const bool k1=usesWcsK1(r.pitchBackend),v1=r.pitchBackend==PitchRenderBackend::wcsV1;
    const bool needLayer2=!k0&&r.pitchBackend!=PitchRenderBackend::wcsK1;
    const bool needParts=k0||k1;
    const double step=r.framePeriodMs*.001,duration=samples/rate;
    const auto* parts=r.sourceAssembly.get();const size_t count=parts?parts->size():1;
    if(!isWcsBackend(r.pitchBackend)||!(rate>=8000&&rate<=192000&&step>=.001&&step<=.1)||samples<1||r.targetMidi.empty()||(noise&&!wcsHasComponents(r.pitchBackend))
        ||count==0||duration/step>23999||(!r.wcsPartTone.empty()&&r.wcsPartTone.size()!=count)||!std::isfinite(r.referencePitchHz))return {};
    const int frames=int(std::ceil(duration/step))+1;
    std::vector<float> hz(frames),weights(frames);std::vector<WcsValues> fx(frames);
    std::vector<float> power(neural?size_t(frames)*wcsBins:0);
    std::unique_ptr<MeasuredHarmonic> measuredHn;
    if(hn)measuredHn=std::make_unique<MeasuredHarmonic>();
    for(int i=0;i<frames;++i){auto midi=pitchAt(r.targetMidi,i);if(!std::isfinite(midi))return {};
        hz[i]=midiToHz(midi,r.referencePitchHz);if(!validF0(hz[i],rate))return {};}
    ChunkPtr group(nullptr,llsm_delete_chunk);Frame silent(nullptr,llsm_delete_container);
    wcs_k0::Request k;k.sampleRate=int(std::lround(rate));k.outputSamples=samples;k.stepSeconds=step;
    std::vector<std::vector<float>> storage(count);
    int channels=1;
    for(size_t p=0;p<count;++p){
        if(cancel&&cancel())return {};
        const auto* part=parts?&(*parts)[p]:nullptr;
        const auto* input=part?part->source.get():&source;const double fs=part?part->sampleRate:rate;
        if(!input||input->getNumChannels()<1||input->getNumSamples()<1||!(fs>=8000&&fs<=192000))return {};
        if(part&&!(part->supportFrom>=0&&part->supportTo>part->supportFrom&&part->supportTo<=duration+.001))return {};
        channels=std::max(channels,input->getNumChannels());
        const double span=input->getNumSamples()/fs;
        if(span/step>23999||span*rate>std::numeric_limits<int>::max())return {};
        auto map=r.timeMap;
        if(part){map.clear();for(auto q:part->timeMap)map.push_back({q.targetSeconds,q.sourceSeconds});}
        if(map.empty())map={{part?part->supportFrom:0.,0.},{part?part->supportTo:duration,span}};
        if(map.size()<2)return {};
        for(size_t i=0;i<map.size();i++)if(!std::isfinite(map[i].targetSeconds)||!std::isfinite(map[i].sourceSeconds)
            ||(i&&map[i].targetSeconds<map[i-1].targetSeconds))return {};
        // The physical crop can be narrower than its owner's map. Interpolate
        // on the original owner knots; only clamp at the actual PCM boundary.
        const auto sourceAt=[map,span,duration](double t){return sourceTimeAt(map,t,span,duration);};
        const auto gainAt=[part](double t){return part?nativeSourceAssemblyGainAt(*part,t):1.f;};
        const auto sourceMidi=[&](double t){return part&&part->sourceMidiAt?part->sourceMidiAt(t):pitchAt(r.sourceMidi,t/step);};
        auto& mono=storage[p];const int length=std::max(1,int(std::llround(span*rate)));mono.resize(length);
        for(int i=0;i<length;++i){const double pos=std::min(i*fs/rate,double(input->getNumSamples()-1));const int j=int(pos);
            for(int c=0;c<input->getNumChannels();++c){const auto* a=input->getReadPointer(c);mono[i]+=(a[j]+float(pos-j)*(a[std::min(j+1,input->getNumSamples()-1)]-a[j]))/input->getNumChannels();}
            if(!std::isfinite(mono[i]))return {};}
        ChunkPtr analysis(nullptr,llsm_delete_chunk);
        std::vector<float> harmonic;
        if(hn){
            harmonic=wcs_neural::separate(mono.data(),length,int(rate),r.hifiganModelDirectory,r.inference,cancel);
            if(int(harmonic.size())!=length)return {};
            if(evidence)++evidence->separatedSources;
        }
        const int nf=int(std::ceil(span/step))+1;
        if(needLayer2){
            std::vector<float> f0(nf);
            for(int i=0;i<nf;i++){
                const double t=targetTimeAtSource(map,std::min(i*step,span),span,duration);
                f0[i]=midiToHz(sourceMidi(t),440.);if(!validF0(f0[i],rate))f0[i]=0;
            }
            AnalysisOptionsPtr opts(llsm_create_aoptions(),llsm_delete_aoptions);if(!opts)return {};
            opts->thop=float(step);opts->f0_refine=0;opts->hm_method=LLSM_AOPTION_HMCZT;
            analysis=wcs_cache::analyzeK2(opts.get(),mono.data(),length,float(rate),f0.data(),nf,2048);
            if(!analysis)return {};
            for(int i=0;i<nf;++i)if(!analysis->frames[i]||!llsm_frame_checklayer1(analysis->frames[i]))return {};
            llsm_chunk_phasepropagate(analysis.get(),-1);
            if(pk&&hachi_pk_source(analysis.get())<0)return {};
            if(!group){Frame config(llsm_copy_container(analysis->conf),llsm_delete_container);if(!config)return {};
                *static_cast<int*>(llsm_container_get(config.get(),LLSM_CONF_NFRM))=frames;
                group.reset(llsm_create_chunk(config.get(),0));if(!group)return {};
                silent.reset(llsm_copy_container(analysis->frames[0]));if(!silent)return {};
                *field(silent.get(),LLSM_FRAME_F0)=0;llsm_container_attach(silent.get(),LLSM_FRAME_HM,nullptr,nullptr,nullptr);
                auto* nm=residual(silent.get());std::fill_n(nm->psd,nm->npsd,-200.f);}
        }
        if(needParts){
            auto& unit=k.parts.emplace_back();unit.pcm=mono.data();unit.samples=length;unit.sourceAt=sourceAt;unit.gainAt=gainAt;
        }
        const int first=part?std::max(0,int(std::floor(part->supportFrom/step))):0;
        const int last=part?std::min(frames,int(std::ceil(part->supportTo/step))+1):frames;
        for(int i=needParts?0:first;i<(needParts?frames:last);++i){
            const double t=std::min(i*step,std::nextafter(duration,0.));const float gain=gainAt(t);
            if(!std::isfinite(gain)||gain<0)return {};
            if(!needParts&&gain==0)continue;
            auto values=part?(r.wcsPartTone.empty()?WcsValues{}:r.wcsPartTone[p](t)):sampleTone(r.wcsTone,i);
            if(!part){values[5]=std::clamp(values[5]+100*curveAt(r.tension,i),-100.f,100.f);values[6]=std::clamp(values[6]+100*curveAt(r.breath,i),-100.f,100.f);}
            const float formant=part?(part->formantAt?part->formantAt(t):0):curveAt(r.formantSemitones,i);
            if(!std::isfinite(formant))return {};
            for(int j=0;j<14;++j)if(!(values[j]>=wcsMin(j)&&values[j]<=wcsMax(j)))return {};
            for(int j:{10,12,13})fx[i][j]+=gain*values[j];
            if(needParts){auto& u=k.parts.back();u.sourceSeconds.push_back(float(sourceAt(t)));u.gain.push_back(gain);
                const float measured=midiToHz(sourceMidi(t),440.);
                if(k1)u.sourceHz.push_back(validF0(measured,rate)?measured:0.f);
                u.voiced.push_back(measured>0?1.f:0.f);u.formantSemitones.push_back(formant);u.controls.push_back(values);}
            if(needLayer2&&gain>0){
                const double pos=std::clamp(sourceAt(t)/step,0.,double(nf-1));const int a=int(pos),b=std::min(a+1,nf-1);
                auto** data=analysis->frames;const bool same=(*field(data[a],LLSM_FRAME_F0)>0)==(*field(data[b],LLSM_FRAME_F0)>0);
                Frame f(llsm_copy_container(data[!same&&pos-a>=.5?b:a]),llsm_delete_container);if(!f)return {};
                if(same)interpolateLayer1(f.get(),data[b],float(pos-a));
                auto* pitch=field(f.get(),LLSM_FRAME_F0);const auto old=*pitch;
                *pitch=old>0&&sourceMidi(t)>0?hz[i]:0.f;
                llsm_container_attach(f.get(),LLSM_FRAME_HM,nullptr,nullptr,nullptr);
                if(hn&&*pitch>0){
                    measuredHn->capture(f.get(),old);
                }else if(*pitch>0){auto* vt=field(f.get(),LLSM_FRAME_VTMAGN);auto* phase=field(f.get(),LLSM_FRAME_VSPHSE);
                    if(!vt||!phase||llsm_fparray_length(phase)<1)return {};
                    const auto db=20.f*std::log10(*pitch/old);for(int j=0;j<llsm_fparray_length(vt);j++)vt[j]-=db;}
                editFrame(f.get(),values,rate*.5,formant);
                if(hn&&*pitch>0)measuredHn->accumulate(power.data()+size_t(i)*wcsBins,f.get(),harmonic,sourceAt(t)*rate,gain,rate);
                mergeFrame(group->frames[i],std::move(f),gain,weights[i]);
            }
            weights[i]+=gain;
        }
    }
    if(cancel&&cancel())return {};
    std::vector<float> y,selectedNoise;
    wcs_k1::Result firstLayer;
    if(needParts)k.f0Hz=hz;
    if(k0){y=wcs_k0::render(k);if(int(y.size())!=samples)return {};}
    if(k1){
        firstLayer=wcs_k1::render(k);
        if((cancel&&cancel())||int(firstLayer.harmonic.size())!=samples||int(firstLayer.noise.size())!=samples)return {};
        if(evidence){evidence->harmonicDensity=firstLayer.density;evidence->k1Harmonic=firstLayer.harmonic;evidence->k1Noise=firstLayer.noise;}
        if(!needLayer2){y=std::move(firstLayer.harmonic);selectedNoise=std::move(firstLayer.noise);}
    }
    if(needLayer2){
        for(int i=0;i<frames;i++){
            if(!group->frames[i])group->frames[i]=llsm_copy_container(silent.get());
            if(!group->frames[i]||!llsm_frame_checklayer1(group->frames[i]))return {};
            if(*field(group->frames[i],LLSM_FRAME_F0)<=0)hz[i]=0;
        }
        if(neural){
            if(!hn)llsm_chunk_tolayer0(group.get());
            for(int i=0;i<frames;++i){
                if(weights[i]<=0)continue;
                addModelPower(power.data()+size_t(i)*wcsBins,group->frames[i],rate,!hn);
            }
            y=wcs_neural::decode(power,wcsBins,int(rate),step,hz,samples,r.hifiganModelDirectory,r.inference,cancel);
            if(int(y.size())!=samples)return {};
            if(evidence)++evidence->neuralDecodes;
        }else{
        SynthesisOptionsPtr opts(llsm_create_soptions(float(rate)),llsm_delete_soptions);if(!opts)return {};
        const int factor=v1?harmonicDensity(hz):1;
        if(v1&&evidence)evidence->harmonicDensity=factor;
        if(factor>1){y=denseHarmonics(group.get(),opts.get(),hz,rate,step,samples,factor,cancel);if(y.empty())return {};}
        llsm_chunk_tolayer0(group.get());llsm_chunk_phasepropagate(group.get(),1);
        OutputPtr out(llsm_synthesize(opts.get(),group.get()),llsm_delete_output);
        if(!out||!out->y||!out->y_sin||!out->y_noise||out->ny<samples)return {};
        if(evidence){evidence->k2Noise.assign(out->y_noise,out->y_noise+samples);
            if(factor>1)evidence->k2Harmonic=y;else evidence->k2Harmonic.assign(out->y_sin,out->y_sin+samples);}
        if(k1){
            if(v1){if(factor==1)y.assign(out->y_sin,out->y_sin+samples);}
            else y=std::move(firstLayer.harmonic);
            const auto* donor=v1?firstLayer.noise.data():out->y_noise;
            const auto* reference=v1?out->y_noise:firstLayer.noise.data();
            const double scale=noiseScale(donor,reference,samples);
            selectedNoise.resize(samples);for(int i=0;i<samples;++i)selectedNoise[i]=float(donor[i]*scale);
        }else{
            y.assign(out->y,out->y+samples);
            if(noise)selectedNoise.assign(out->y_noise,out->y_noise+samples);
        }
        }
    }
    if(k1)for(int i=0;i<samples;++i)y[i]+=selectedNoise[i];
    for(int i=0;i<frames;i++)if(weights[i]>0)for(int j:{10,12,13})fx[i][j]/=weights[i];
    texture(y.data(),samples,rate,step,hz,fx,k0);
    for(int i=0;i<samples;i++){
        if(!std::isfinite(y[i]))return {};
        if(parts&&std::none_of(parts->begin(),parts->end(),[&](const auto& part){
            const auto t=i/rate;return t>=part.supportFrom-1.e-8&&t<=part.supportTo+1.e-8&&nativeSourceAssemblyGainAt(part,t)>0;})){
                y[i]=0;if(noise)selectedNoise[i]=0;
            }
    }
    if(noise){noise->setSize(channels,samples);for(int c=0;c<channels;++c)noise->copyFrom(c,0,selectedNoise.data(),samples);}
    juce::AudioBuffer<float> result(channels,samples);for(int c=0;c<channels;c++)result.copyFrom(c,0,y.data(),samples);
    return result;
}
}
#include "WcsRouting.inc"
}
