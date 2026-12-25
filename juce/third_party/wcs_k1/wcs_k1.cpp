// Native K1 adapter. GPL-3.0-or-later.
#include "wcs_k1.h"
#include "../../src/backend/WcsAnalysisCache.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <stdexcept>

extern "C" {
#include "dsp/controls.h"
}
#include "dsp/continuous_harmonics.h"

namespace hachi::wcs_k1 {
namespace {
using wcs_k0::Part;
using wcs_k0::Request;
using Layer = std::unique_ptr<llsm_layer0, decltype(&llsm_delete_layer0)>;
using Tract = std::unique_ptr<llsm_layer1, decltype(&llsm_delete_layer1)>;
using Audio = std::unique_ptr<llsm_output, decltype(&llsm_delete_output)>;
using Axis = std::unique_ptr<float, decltype(&std::free)>;
using Tone = std::array<double, 12>;
constexpr int noiseHop=256, fft=2048;

struct Parameters {
    llsm_parameters value=llsm_init(4);
    explicit Parameters(int fs) {
        auto& p=value;
        const double scale=std::min(1., fs/20000.);
        p.a_nosbandf[0]=float(2000*scale);
        p.a_nosbandf[1]=float(5000*scale);
        p.a_nosbandf[2]=float(9000*scale);
        p.a_nosf=.5f*fs;
        p.a_mvf=std::min(12000.f,.48f*fs);
        p.a_nnos=192;
        p.a_nhop=noiseHop;
        p.a_nhar=400;
        p.a_nhare=5;
        p.s_fs=fs;
        p.s_noiseonly=1;
    }
    ~Parameters(){llsm_deinit(value);}
};

double finite(double v) {
    if(!std::isfinite(v)) throw std::runtime_error("K1: non-finite input");
    return v;
}
struct Cursor {
    size_t i,j;
    double f;
    Cursor(double index,size_t count) {
        index=std::clamp(index,0.,double(count-1));
        i=size_t(index); j=std::min(i+1,count-1); f=index-i;
    }
    double lerp(double a,double b) const { return finite(a+(b-a)*f); }
};

double sample(const std::vector<float>& x,double position,double fallback) {
    if(x.empty()) return fallback;
    Cursor c(position,x.size());
    return c.lerp(x[c.i],x[c.j]);
}

double interpolateHz(double a,double b,double f) {
    if(a<=0 || b<=0) return f<.5?a:b;
    return std::exp(std::log(a)+f*std::log(b/a));
}

double pitch(const Request& r,double t) {
    Cursor c(t/r.stepSeconds,r.f0Hz.size());
    return std::clamp(interpolateHz(finite(r.f0Hz[c.i]),finite(r.f0Hz[c.j]),c.f),0.,std::min(6000.,.45*r.sampleRate));
}

int density(const Request& r) {
    double peak=0, previous=pitch(r,0.);
    // At low rates, a short bend can start and finish between two source
    // hops. Include the host's original knots without moving either clock.
    for(size_t i=1;i<r.f0Hz.size() && (i-1)*r.stepSeconds*r.sampleRate<r.outputSamples;++i){
        const double a=finite(r.f0Hz[i-1]),b=finite(r.f0Hz[i]);
        if(a>50&&b>50)peak=std::max(peak,std::abs(12.*std::log2(b/a)));
    }
    for(int i=noiseHop;i<r.outputSamples+noiseHop;i+=noiseHop) {
        const double f=pitch(r,double(std::min(i,r.outputSamples-1))/r.sampleRate);
        if(previous>50 && f>50) peak=std::max(peak,std::abs(12*std::log2(f/previous)));
        previous=f;
    }
    return std::clamp(int(std::ceil(peak/.4)),1,6);
}

struct PartClock {
    const Request& r;
    const Part& p;
    double source(double t) const {
        const double s=p.sourceAt?finite(p.sourceAt(t)):sample(p.sourceSeconds,t/r.stepSeconds,t);
        return std::clamp(s,0.,double(p.samples-1)/r.sampleRate);
    }
    double gain(double t) const {
        const double value=p.gainAt?finite(p.gainAt(t)):sample(p.gain,t/r.stepSeconds,1.);
        if(value<0) throw std::runtime_error("K1: negative gain");
        return value;
    }
    Tone tone(double t) const {
        Tone a{};
        if(!p.controls.empty()) {
            Cursor c(t/r.stepSeconds,p.controls.size());
            for(int k=0;k<12;++k) {
                const double limit=k==0?50.:100.;
                a[k]=std::clamp(c.lerp(p.controls[c.i][k],p.controls[c.j][k]),k>=10?0.:-limit,limit);
            }
        }
        return a;
    }
    // Recover the source-time analysis grid from the host's measured target-time trace.
    // Sort by actual source coordinate: reverse segments and revisits need not be monotone.
    std::vector<float> sourceTrack(int frames) const {
        struct Point {double time,hz,weight;};
        std::vector<Point> knots;
        knots.reserve(p.sourceHz.size());
        for(size_t i=0;i<p.sourceHz.size();++i) {
            const double t=std::min(i*r.stepSeconds,double(r.outputSamples-1)/r.sampleRate);
            const double weight=gain(t);
            if(weight<=1.e-12) continue;
            const double hz=finite(p.sourceHz[i]);
            knots.push_back({source(t),hz>0?std::clamp(hz,40.,std::min(3000.,r.sampleRate*.25)):0.,weight});
        }
        std::vector<float> track(frames);
        if(knots.empty()) return track;
        std::stable_sort(knots.begin(),knots.end(),[](Point a,Point b){
            return a.time==b.time?a.weight>b.weight:a.time<b.time;
        });
        knots.erase(std::unique(knots.begin(),knots.end(),[](Point a,Point b){return a.time==b.time;}),knots.end());
        size_t j=0;
        for(int i=0;i<frames;++i) {
            const double t=double(i*noiseHop)/r.sampleRate;
            while(j+1<knots.size() && knots[j+1].time<=t) ++j;
            const auto& a=knots[j];
            const auto& b=knots[std::min(j+1,knots.size()-1)];
            const double f=b.time>a.time?std::clamp((t-a.time)/(b.time-a.time),0.,1.):0.;
            track[i]=float(interpolateHz(a.hz,b.hz,f));
        }
        return track;
    }
};

#include "analysis_cache.inc"

SourceModel analyze(const PartClock& clock,llsm_parameters params) {
    const auto& p=clock.p;
    const int fs=clock.r.sampleRate;
    // At least 12 frames for L1's five-tap forward/backward Rd smoother.
    const int padded=std::max(p.samples,12*noiseHop);
    auto source=clock.sourceTrack(padded/noiseHop);
    acache::Key key("wcs-k1-v1");
    if(key.enabled()) {
        identifyK1(key,p,params,fs,source);
        acache::Reader in(key);
        SourceModel cached;
        if(in && k1Fields(wcs_cache::Load{in},cached,params,fs,source) && in.done()) return cached;
    }
    std::vector<float> pcm(p.pcm,p.pcm+p.samples);
    pcm.resize(size_t(padded));
    SourceModel result;
    auto& model=result.source;
    model.reset(llsm_layer0_analyze(params,pcm.data(),int(pcm.size()),fs,source.data(),int(source.size()),nullptr));
    if(!model) throw std::runtime_error("K1: source analysis failed");
    std::vector<float> phase(source.size());
    for(size_t i=0;i<source.size();++i) {
        const auto* f=model->frames[i];
        if(f->f0>0 && f->sinu->nhar>0) phase[i]=-f->sinu->phse[0];
    }
    llsm_layer0_phaseshift(model.get(),phase.data());
    result.layer.reset(llsm_layer1_from_layer0(params,model.get(),fft,fs));
    if(!result.layer) throw std::runtime_error("K1: layer conversion failed");
    if(key.enabled()) {
        acache::Writer out;
        if(k1Fields(wcs_cache::Store{out},result,params,fs,source)) out.save(key);
    }
    return result;
}

// The high-density grid stores only a relative-phase harmonic series, never noise data.
struct Harmonic {
    std::vector<float> amplitude,phase;
    llsm_sinframe series{};
    llsm_frame frame{&series,nullptr,0};
    void add(const float* a,const float* p,int n,double hz,double gain) {
        if(int(amplitude.size())<n) { amplitude.resize(n); phase.resize(n); }
        for(int h=0;h<n;++h) {
            const double old=amplitude[h], add=a[h]*gain;
            phase[h]=old==0?p[h]:float(std::atan2(old*std::sin(phase[h])+add*std::sin(p[h]),
                                                  old*std::cos(phase[h])+add*std::cos(p[h])));
            amplitude[h]=float(old+add);
        }
        series={amplitude.data(),phase.data(),int(amplitude.size())};
        frame.f0=float(hz);
    }
};

void mergeNoise(llsm_nosframe& a,const llsm_nosframe& b,double fraction) {
    for(int i=0;i<a.nnos;++i) {
        double peak=std::max(a.spec[i],b.spec[i]);
        a.spec[i]=float(std::max(-23.02585093,peak+.5*std::log1p(std::exp(-2*std::abs(double(a.spec[i])-b.spec[i])))));
    }
    for(int k=0;k<a.nchannel;++k) {
        a.emin[k]+=float(fraction*(b.emin[k]-a.emin[k]));
        auto& x=*a.eenv[k];
        const auto& y=*b.eenv[k];
        for(int j=0;j<x.nhar;++j) {
            const double ap=x.phse[j],bp=y.phse[j];
            x.phse[j]=float(std::atan2((1-fraction)*std::sin(ap)+fraction*std::sin(bp),
                                       (1-fraction)*std::cos(ap)+fraction*std::cos(bp)));
            x.ampl[j]+=float(fraction*(y.ampl[j]-x.ampl[j]));
        }
    }
}
}

Result render(const Request& r) {
    const int fs=r.sampleRate, samples=r.outputSamples;
    if(fs<8000 || fs>192000 || samples<=0 || samples>0x1fffffff || !(finite(r.stepSeconds)>0) ||
       r.f0Hz.empty() || r.parts.empty()) throw std::runtime_error("K1: invalid request");
    Result result;
    result.density=density(r);
    const int hop=noiseHop/result.density;
    const int nh=(samples+hop-1)/hop+1, nn=(samples+noiseHop-1)/noiseHop+1;
    Parameters params(fs);
    const auto& lp=params.value;
    Axis axis(llsm_uniform_faxis(fft,fs),std::free);
    Axis noiseAxis(llsm_warp_freq(0,lp.a_nosf,lp.a_nnos,lp.a_noswarp),std::free);
    std::vector<Harmonic> harmonics(nh);
    std::vector<double> weight(nn);
    Layer noise(nullptr,llsm_delete_layer0);
    for(const Part& p:r.parts) {
        if(!p.pcm || p.samples<1 || p.samples>0x1fffffff) throw std::runtime_error("K1: invalid source");
        bool silent=true;
        for(int i=0;i<p.samples;++i) if(std::abs(finite(p.pcm[i]))>1.e-12) silent=false;
        if(silent) continue;
        PartClock clock{r,p};
        auto [source,layer]=analyze(clock,lp);
        if(!noise) {
            auto config=source->conf;
            config.nfrm=nn;
            noise.reset(llsm_create_empty_layer0(config));
        }
        for(int grid:{hop, -noiseHop}) {
            const bool tonal=grid>0;
            for(int k=0;k<(tonal?nh:nn);++k) {
                const double t=double(std::min(k*std::abs(grid),samples-1))/fs;
                const double gain=clock.gain(t);
                if(gain<=1.e-12) continue;
                const double pos=clock.source(t)*fs/noiseHop;
                Cursor c(pos,source->conf.nfrm);
                auto* a=source->frames[c.i];
                auto* b=source->frames[c.j];
                const double hz=pitch(r,t);
                const bool voiced=hz>0 && a->f0>0 && b->f0>0 && sample(p.voiced,t/r.stepSeconds,1.)>=.5;
                const auto tone=clock.tone(t);
                if(tonal) {
                    if(!voiced) continue;
                    const int n=std::min({a->sinu->nhar,b->sinu->nhar,int(lp.a_mvf/std::max(hz,1.))});
                    if(n<1) continue;
                    const double formant=std::clamp(sample(p.formantSemitones,t/r.stepSeconds,0.),-24.,24.);
                    float amp[400],phase[400];
                    if(!hachi_k1_harmonics(layer.get(),int(c.i),int(c.j),c.f,c.lerp(a->f0,b->f0),hz,n,
                                           axis.get(),tone.data(),formant,amp,phase))
                        throw std::runtime_error("K1: harmonic mapping failed");
                    harmonics[k].add(amp,phase,n,hz,gain);
                } else {
                    auto* base=a->f0>0?a:b;
                    auto* frame=llsm_create_frame(0,lp.a_nhare,lp.a_nnos,lp.a_nnosband);
                    llsm_copy_nosframe(frame->noise,base->noise);
                    frame->f0=voiced?float(hz):0.f;
                    if(voiced) hachi_k1_noise_edits(frame->noise,base,noiseAxis.get(),tone.data());
                    const float lnGain=float(std::log(std::max(1.e-10,gain)));
                    for(int j=0;j<lp.a_nnos;++j) frame->noise->spec[j]+=lnGain;
                    weight[k]+=gain;
                    auto*& dst=noise->frames[k];
                    if(!dst) dst=frame;
                    else {
                        mergeNoise(*dst->noise,*frame->noise,gain/weight[k]);
                        if(voiced) dst->f0=frame->f0;
                        llsm_delete_frame(frame);
                    }
                }
            }
        }
    }
    result.harmonic.resize(samples);
    result.noise.resize(samples);
    if(!noise) return result;
    std::vector<float> carrier(nn);
    for(int i=0;i<nn;++i) {
        auto*& f=noise->frames[i];
        if(!f) {
            f=llsm_create_frame(0,lp.a_nhare,lp.a_nnos,lp.a_nnosband);
            f->f0=0;
            std::fill_n(f->noise->spec,lp.a_nnos,-24.f);
        }
        if(i && f->f0>0) carrier[i]=float(carrier[i-1]+f->f0*noiseHop/fs*2*M_PI);
    }
    llsm_layer0_phaseshift(noise.get(),carrier.data());
    Audio output(llsm_layer0_synthesize(lp,noise.get()),llsm_delete_output);
    if(!output || !output->y_nos || output->ny<samples) throw std::runtime_error("K1: noise synthesis failed");
    std::vector<llsm_frame*> frames(nh);
    for(int i=0;i<nh;++i) frames[i]=&harmonics[i].frame;
    llsm_layer0 group{};
    group.conf.nfrm=nh;
    group.conf.nhop=hop;
    group.frames=frames.data();
    if(!wcs_continuous_harmonics(&group,fs,result.harmonic.data(),samples))
        throw std::runtime_error("K1: continuous synthesis failed");
    for(int i=0;i<samples;++i) {
        const int k=i/noiseHop;
        if(weight[k] || weight[k+1]) result.noise[i]=output->y_nos[i];
        if(!std::isfinite(result.harmonic[i]) || !std::isfinite(result.noise[i]))
            throw std::runtime_error("K1: non-finite synthesis");
    }
    return result;
}
}
