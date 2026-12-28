#include "PsolaRenderer.h"
#include "Mld5SourcePitchRecovery.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <random>
#include <span>

namespace hachi::backend
{
namespace
{
using Samples = std::vector<float>;
using Stop = std::function<bool()>;

// A single monotone target -> original-PCM clock. Analysis inverts it to
// look up FCPE controls, synthesis uses it forwards once, even during a bend.
struct Clock
{
    const std::vector<TimeMapPoint>& map;
    double rate, step;
    int input, output;

    double at(double sample, bool inverse = false) const
    {
        if (map.empty()) return inverse ? sample * output / input : sample * input / output;
        const auto x = [inverse](const auto& p) { return inverse ? p.sourceSeconds : p.targetSeconds; };
        const auto y = [inverse](const auto& p) { return inverse ? p.targetSeconds : p.sourceSeconds; };
        const auto seconds = sample / rate;
        auto b = std::upper_bound(map.begin(), map.end(), seconds,
            [&](double t, const auto& p) { return t < x(p); });
        if (b == map.begin()) return y(*b) * rate;
        if (b == map.end()) return y(map.back()) * rate;
        const auto& a = b[-1];
        return rate * std::lerp(y(a), y(*b), (seconds - x(a)) / (x(*b) - x(a)));
    }

    bool valid() const
    {
        if (!(rate >= 8000 && rate <= 384000 && step >= .0001 * rate && step <= rate)
            || std::min(input, output) <= 0 || std::max(input, output) > 50000000 || map.size() == 1) return false;
        double t = -1, s = -1;
        for (auto p : map)
        {
            if (!(p.targetSeconds >= 0 && p.sourceSeconds >= 0 && p.targetSeconds > t && p.sourceSeconds > s
                && p.targetSeconds * rate <= output + 1.01 && p.sourceSeconds * rate <= input + 1.01)) return false;
            t = p.targetSeconds;
            s = p.sourceSeconds;
        }
        return true;
    }
};

double period(double midi, double rate)
{
    return rate / std::clamp(440. * std::exp2((midi - 69.) / 12.), 30., std::min(4000., rate * .45));
}

float sampleAt(std::span<const float> v, double pos)
{
    if (v.empty()) return 0;
    if (pos <= 0) return v.front();
    if (pos >= double(v.size()-1)) return v.back();
    const auto i = std::size_t(pos);
    return std::lerp(v[i], v[i+1], float(pos - double(i)));
}

// Same second-order high-pass as the original singer, with a lower corner
// for bass voices. Use one timing plan for all channels.
Samples filtered(const float* pcm, int count, double rate, double cutoff)
{
    Samples out(count);
    const double k = std::tan(std::numbers::pi * cutoff / rate);
    const double norm = 1. / (1. + std::numbers::sqrt2 * k + k*k);
    const double a1 = 2. * (k*k - 1.) * norm, a2 = (1. - std::numbers::sqrt2*k + k*k) * norm;
    double s1 = 0, s2 = 0;
    for (int i = 0; i < count; ++i)
    {
        double x = pcm[i] * norm, y = x + s1;
        s1 = s2 - 2.*x - a1*y;
        s2 = x - a2*y;
        out[i] = float(y);
    }
    return out;
}

struct Pulse { int centre; float strength; };
struct Grain
{
    int dst, src, radius;
    float step, weight;
};

// From a strong central excitation, follow periods in *both* directions.
// Each new pulse maximises waveform correlation near the expected interval.
// Never carry the search through a gap in the source's voicing.
Pulse follow(std::span<const float> x, int from, int sign, double p, int lo, int hi)
{
    const int expected = int(std::round(p));
    const int spread = int(p * .22), half = std::max(2, int(p * .5));
    const int limit = sign > 0 ? hi - 1 - from : from - lo;
    const int first = std::max(2, expected - spread), last = std::min(limit, expected + spread);
    if (first > last) return {-1, 0};
    const auto score = [&](int lag, int stride)
    {
        const int other = from + sign*lag;
        const int a = std::max({-half, lo-from, lo-other});
        const int b = std::min({half+1, hi-from, hi-other});
        if (b-a < half) return -1.;
        double xy = 0, xx = 0, yy = 0;
        for (int i = a; i < b; i += stride)
        {
            const double u = x[from+i], v = x[other+i];
            xy += u*v; xx += u*u; yy += v*v;
        }
        if (std::min(xx,yy) < 1.e-11) return 0.;
        const double d = (lag - p) / p;
        return xy / std::sqrt(xx*yy) - .4*d*d;
    };
    const int stride = std::max(1, expected / 96);
    int best = std::min(expected,last);
    double maximum = score(best,stride);
    for (int lag = first; lag <= last; lag += stride)
    {
        const auto value = score(lag,stride);
        if (value > maximum) { maximum = value; best = lag; }
    }
    if (stride > 1)
    {
        const auto end = std::min(last,best+stride);
        maximum = -2.;
        for (int lag = std::max(first,best-stride); lag <= end; ++lag)
        {
            const auto value = score(lag,1);
            if (value > maximum) { maximum = value; best = lag; }
        }
    }
    return {from + sign*best, float(std::clamp(maximum,0.,1.))};
}

std::vector<Pulse> findPulses(std::span<const float> x, const Clock& clock,
                               const Samples& f0, const Stop& stop)
{
    std::vector<Pulse> pulses;
    for (std::size_t i = 0; i < f0.size();)
    {
        if (f0[i] <= 0) { ++i; continue; }
        const auto begin = i;
        while (i < f0.size() && f0[i] > 0) ++i;
        const auto edge = [&](std::size_t j)
        {
            const double t = j == f0.size() ? clock.output : std::max(0.,(double(j)-.5)*clock.step);
            return std::clamp(int(std::round(clock.at(t))),0,clock.input);
        };
        const int lo = edge(begin), hi = edge(i);
        if (hi-lo < 4) continue;
        const auto cycle = [&](int pos)
        {
            const double index = std::clamp(clock.at(pos,true)/clock.step, double(begin), double(i-1));
            return period(sampleAt(f0,index),clock.rate);
        };
        const int middle = (lo+hi)/2;
        const int half = std::max(1,int(.5*cycle(middle)));
        int seed = middle;
        for (int j = std::max(lo,middle-half); j < std::min(hi,middle+half+1); ++j)
            if (std::abs(x[j]) > std::abs(x[seed])) seed = j;
        const auto start = pulses.size();
        pulses.push_back({seed,0});
        for (int sign : {-1,1})
        {
            int at = seed;
            auto previous = start;
            for (;;)
            {
                const auto point = follow(x,at,sign,cycle(at),lo,hi);
                if (point.centre < 0) break;
                pulses[previous].strength = std::max(pulses[previous].strength,point.strength);
                previous = pulses.size();
                pulses.push_back(point);
                at = point.centre;
                if ((pulses.size() & 255u) == 0 && stop()) return {};
            }
        }
        std::sort(pulses.begin()+std::ptrdiff_t(start),pulses.end(),
                  [](auto a,auto b){return a.centre < b.centre;});
    }
    return pulses;
}

// Gaussian smoothing is on the pulse or control grid, not the PCM grid.
void smooth(Samples& values, double sigma)
{
    if (values.size() < 2) return;
    const int radius = int(std::ceil(4*sigma));
    Samples weights(radius+1);
    for (int j=0; j<=radius; ++j) weights[j]=float(std::exp(-.5*j*j/(sigma*sigma)));
    Samples result(values.size());
    for (int i=0; i<int(values.size()); ++i)
    {
        double sum = 0, total = 0;
        for (int j=std::max(0,i-radius); j<=std::min(int(values.size())-1,i+radius); ++j)
        {
            const double weight=weights[std::abs(i-j)];
            sum+=values[j]*weight; total+=weight;
        }
        result[i]=float(sum/total);
    }
    values.swap(result);
}

// Only the phase clock bridges unvoiced spans; the voicing mask does not.
void fillGaps(Samples& pitch)
{
    int last = -1;
    for (int i=0; i<int(pitch.size()); ++i)
    {
        if (pitch[i]<=0) continue;
        for (int j=last+1;j<i;++j)
            pitch[j] = last<0 ? pitch[i] : std::lerp(pitch[last],pitch[i],float(j-last)/float(i-last));
        last=i;
    }
    if (last>=0) std::fill(pitch.begin()+last+1,pitch.end(),pitch[last]);
}

std::vector<Grain> plan(const Clock& clock, const Mld5FileRenderRequest& r,
                        const std::vector<Pulse>& pulses, const Samples& source, const Stop& stop)
{
    if (pulses.empty()) return {};
    auto target = r.targetMidi;
    fillGaps(target);
    Samples mask(source.size());
    for (std::size_t i=0;i<mask.size();++i) mask[i]=source[i]>0 ? 1.f : 0.f;
    Samples pitch = source;
    fillGaps(pitch);
    std::vector<Grain> grains;
    Samples weights;
    std::size_t nearest=0;
    const double scale=clock.rate/44100.;
    double phase = 1.;
    for (int i=0; i<clock.output; ++i)
    {
        if ((i & 65535)==0 && stop()) return {};
        const double frame = i/clock.step;
        const double outPeriod=period(sampleAt(target,frame),clock.rate);
        if (phase>=1.)
        {
            phase-=1.;
            const double pos=clock.at(i);
            while (nearest+1<pulses.size() && std::abs(pulses[nearest+1].centre-pos) <= std::abs(pulses[nearest].centre-pos))
                ++nearest;
            const auto point=pulses[nearest];
            const double inPeriod=period(sampleAt(pitch,frame),clock.rate);
            const double distance=std::abs(point.centre-pos)/inPeriod;
            const auto confidence=sampleAt(mask,frame)*point.strength;
            weights.push_back(float(std::clamp(2.-distance,0.,1.)*std::clamp((confidence-.26)*2.4,0.,1.)));
            const double ratio=std::exp2(std::clamp(double(sampleAt(r.formantSemitones,frame)),-36.,36.)/12.);
            // The original 46..355 samples at 44.1 kHz widen for low voices.
            const double size=std::max(inPeriod*1.01/ratio,outPeriod*.95);
            const double maximum=std::max(355.*scale, std::max(outPeriod,inPeriod)*1.05);
            grains.push_back({i,point.centre,int(std::round(std::clamp(size,46.*scale,maximum))),float(ratio),0});
        }
        phase+=1./outPeriod;
    }
    smooth(weights,1.17);
    for (std::size_t i=0;i<grains.size();++i) grains[i].weight=weights[i];
    return grains;
}

// Hann lobes, tabulated once. Non-integer source positions are only needed
// when the user explicitly changes formants.
float hann(int distance, int radius)
{
    static const auto table = []
    {
        std::array<float,4097> w{};
        for (int i=0;i<=4096;++i)
            w[i]=float(.5+.5*std::cos(std::numbers::pi*i/4096.));
        return w;
    }();
    return table[(std::abs(distance)*4096+radius/2)/radius];
}

void addVoiced(const Samples& x, int count, const std::vector<Grain>& grains,
               float* wet, Samples& den)
{
    std::fill(den.begin(),den.end(),0.f);
    for (const auto& g : grains)
    {
        if (g.weight < .004f) continue;
        const int start=std::max(-g.radius,-g.dst), end=std::min(count-g.dst,g.radius+1);
        for (int k=start; k<end; ++k)
        {
            const double pos=g.src+double(k)*g.step;
            if (pos<0 || pos>double(x.size()-1)) continue;
            const float w=hann(k,g.radius);
            wet[g.dst+k]+=w*(g.step == 1.f ? x[g.src+k] : sampleAt(x,pos));
            den[g.dst+k]+=w;
        }
    }
    for (int i=0; i<count; ++i) wet[i]/=std::max(.78f,den[i]);
}

// Moving energy on a sparse clock, to avoid an extra per-sample envelope.
Samples rms(std::span<const float> x, int stride, int length)
{
    Samples values;
    int a=0,b=0;
    double energy=0;
    for (int i=0;i<int(x.size());i+=stride)
    {
        while (b<std::min(int(x.size()),i+(length+1)/2))
        { const double v=x[b++]; energy+=v*v; }
        while (a<i-length/2)
        { const double v=x[a++]; energy-=v*v; }
        values.push_back(float(std::sqrt(std::max(0.,energy)/(b-a))));
    }
    return values;
}

void restoreEnergy(const Clock& clock, const Samples& x, float* wet)
{
    const auto stride=std::max(1,int(std::round(clock.rate*64./44100.)));
    const auto sourceStride=std::max(1,int(std::round(clock.rate*.005)));
    const auto envelope=rms(x,sourceStride,int(std::round(clock.rate*.018)));
    auto gain=rms({wet,std::size_t(clock.output)},stride,int(std::round(clock.rate*1151./44100.)));
    for (std::size_t i=0;i<gain.size();++i)
    {
        const auto src=clock.at(double(i)*stride)/sourceStride;
        gain[i]=std::clamp((sampleAt(envelope,src)+.009f)/(gain[i]+.009f),.72f,1.75f);
    }
    smooth(gain,9.);
    for (int i=0; i<clock.output; ++i) wet[i]*=sampleAt(gain,double(i)/stride);
}

// Keep attacks and air independent from pitch. A fixed seed shared by both
// channels makes repeated renders, preview and split exports deterministic.
void addNoise(const Clock& clock, const Samples& x, Samples& noise)
{
    std::fill(noise.begin(),noise.end(),0.f);
    const int hop=int(std::round(clock.rate*297./44100.));
    const int jitter=int(std::round(clock.rate*75./44100.));
    std::mt19937 rng(300);
    double previous=0;
    for (int i=0; i<clock.output+hop; i+=hop)
    {
        const auto pos=clock.at(std::min(i,clock.output));
        int centre=int(std::round(pos)) + std::max(0,i-clock.output);
        if (i>0 && i<=clock.output && pos-previous < .65*hop)
            centre+=int(rng()%unsigned(2*jitter+1))-jitter;
        previous=pos;
        centre=std::clamp(centre,0,clock.input+hop);
        for (int k=std::max(-hop,-i); k<std::min(hop,clock.output-i); ++k)
            noise[i+k]+=hann(k,hop)*x[std::clamp(centre+k,0,clock.input-1)];
    }
}

void combine(const std::vector<Grain>& grains, const float* air, float* total,
             float* separated, int count, bool preserve)
{
    std::size_t next=0;
    for (int i=0; i<count; ++i)
    {
        while (next<grains.size() && grains[next].dst<=i) ++next;
        float weight=0;
        if (next>0)
        {
            const auto& left=grains[next-1];
            weight=left.weight;
            if (next<grains.size())
            {
                const auto& right=grains[next];
                weight=std::lerp(weight,right.weight,float(i-left.dst)/float(right.dst-left.dst));
            }
        }
        const auto unvoiced=air[i]*(1.f-weight);
        total[i]=preserve ? air[i] : total[i]*weight + unvoiced;
        if (separated) separated[i]=unvoiced;
    }
}
} // namespace

juce::AudioBuffer<float> PsolaRenderer::render(const juce::AudioBuffer<float>& source,
    double rate, int samples, Mld5FileRenderRequest& r, juce::AudioBuffer<float>* noise,
    bool preserve, const std::function<bool()>& stop)
{
    const int n=source.getNumSamples(), channels=source.getNumChannels();
    const Clock clock {r.timeMap,rate,rate*r.framePeriodMs*.001,n,samples};
    if (!clock.valid() || channels<1 || (preserve && n!=samples)) return {};
    for (const auto* lane : {&r.sourceMidi,&r.targetMidi,&r.formantSemitones})
        if (!std::all_of(lane->begin(),lane->end(),[](float v){return std::isfinite(v);})) return {};
    if (r.targetMidi.empty()) r.targetMidi=r.sourceMidi;
    if (r.targetMidi.size()!=r.sourceMidi.size()) return {};
    // The current recovery API takes owning vectors. Only allocate the
    // mono input if a missing frame has a matching source and target hint.
    int mainChannel=0;
    for (int ch=1;ch<channels;++ch)
        if (source.getRMSLevel(ch,0,n)>source.getRMSLevel(mainChannel,0,n)) mainChannel=ch;
    const auto frames=r.sourceMidi.size();
    if (frames==r.mld5SourceMidiHint.size() && frames==r.mld5TargetMidiIntent.size())
    {
        Samples mono;
        constexpr auto limit=Mld5SourcePitchRecovery::maxFrames;
        for (std::size_t start=0;start<frames;start+=limit)
        {
            if (stop()) return {};
            const auto end=std::min(start+limit,frames);
            auto i=start;
            for (;i<end;++i)
                if (!r.sourceMidi[i] && !r.targetMidi[i] && r.mld5SourceMidiHint[i]>0 && r.mld5TargetMidiIntent[i]>0) break;
            if (i==end) continue;
            if (mono.empty()) mono.assign(source.getReadPointer(mainChannel),source.getReadPointer(mainChannel)+n);
            const auto slice=[&](const Samples& a){return Samples(a.begin()+start,a.begin()+end);};
            auto src=slice(r.sourceMidi), dst=slice(r.targetMidi);
            const double step=r.framePeriodMs*.001;
            const auto recovered=Mld5SourcePitchRecovery::recover(mono,rate,step,
                [&](double t){return clock.at((start*step+t)*rate)/rate;},
                slice(r.mld5SourceMidiHint),slice(r.mld5TargetMidiIntent),src,dst,{},true);
            for (const auto& point:recovered)
            {
                r.sourceMidi[start+point.index]=point.sourceMidi;
                r.targetMidi[start+point.index]=point.targetMidi;
            }
        }
    }

    auto f0=r.sourceMidi;
    double cutoff=100.;
    for (std::size_t i=0;i<f0.size();++i)
    {
        if (r.targetMidi[i]<=0) f0[i]=0;
        if (f0[i]>0) cutoff=std::min(cutoff,.65*rate/period(f0[i],rate));
    }
    auto reference=filtered(source.getReadPointer(mainChannel),n,rate,cutoff);
    const auto pulses=findPulses(reference,clock,f0,stop);
    if (stop()) return {};
    const auto grains=plan(clock,r,pulses,f0,stop);
    if (stop()) return {};
    juce::AudioBuffer<float> output(channels,samples);
    output.clear();
    if (noise) noise->setSize(channels,samples);
    Samples scratch(preserve ? 0 : samples);
    for (int ch=0;ch<channels;++ch)
    {
        float* out=output.getWritePointer(ch);
        const float* air=source.getReadPointer(ch);
        if (!preserve)
        {
            auto x=ch==mainChannel ? std::move(reference) : filtered(air,n,rate,cutoff);
            if (!grains.empty())
            {
                addVoiced(x,samples,grains,out,scratch);
                if (stop()) return {};
                restoreEnergy(clock,x,out);
            }
            addNoise(clock,x,scratch);
            air=scratch.data();
        }
        combine(grains,air,out,noise ? noise->getWritePointer(ch) : nullptr,samples,preserve);
        if (stop()) return {};
    }
    return output;
}
}
