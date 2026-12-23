#include "wcs_k0.h"
#include "../../src/backend/WcsAnalysisCache.h"
#include <more/Dsp/MsvcRand.h>
#include <more/Dsp/RuntimeModel.h>
#include <more/Dsp/SynthParams.h>
#include <more/Pitch/F0Range.h>
#include <more/Synth/BuildExcitation.h>
#include <more/Synth/GrainResynth.h>
#include <more/Synth/ModifyLmix.h>
#include <more/WaveAnalysis/WaveAnalyzer.h>
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include "timbre.h"

namespace hachi::wcs_k0 {
using namespace more;
namespace {
#include "merge.inc"
#include "analysis_cache.inc"

double checked(double v) {
    if (!std::isfinite(v)) throw std::runtime_error("Non-finite K0 input");
    return v;
}

struct Cursor {
    size_t lo, hi;
    double fraction;
    Cursor(double index, size_t n) {
        index = std::clamp(index, 0., double(n - 1));
        lo = size_t(index);
        hi = std::min(lo + 1, n - 1);
        fraction = index - lo;
    }
    double blend(double a, double b) const { return checked(a + (b - a) * fraction); }
};

double sample(const std::vector<float>& curve, double index, double fallback) {
    if (curve.empty()) return fallback;
    Cursor c(index, curve.size());
    return c.blend(curve[c.lo], curve[c.hi]);
}

// Interpolate voiced pitch in log Hz; never glide to/from zero across an unvoiced boundary.
float pitchAt(const Request& r, double index) {
    Cursor c(index, r.f0Hz.size());
    double a = checked(r.f0Hz[c.lo]), b = checked(r.f0Hz[c.hi]);
    double f = a > 0 && b > 0 ? std::exp(c.blend(std::log(a), std::log(b))) : (c.fraction < .5 ? a : b);
    return f <= 0 ? 0.f : float(std::clamp(f, 20., std::min(6000., .45 * r.sampleRate)));
}

llsm::Model analyze(const Part& p, int rate) {
    wave_analysis::AnalyzeOptions options;
    auto range = pitch::initPitchRange(float(options.hop) / rate);
    range.f0Min = 80.f;
    range.f0Max = 800.f;
    range.suppressSubharmonics = 0;
    const int padded = std::max(p.samples, rate / 10);
    // Match the pitch estimator's 8-kHz resampling and frame rounding exactly.
    const auto count8k = std::llround(double(padded) * (8000.f / rate));
    const int expected = int(double(count8k) * double(.000125000006f) / range.mixTime);
    acache::Key key("wcs-k0-v1");
    if (key.enabled()) {
        identifyK0(key,p,rate,options,range);
        acache::Reader in(key);
        llsm::Model cached;
        if (in && k0Fields(wcs_cache::Load{in},cached,options,rate,expected) && in.done())
            return cached;
    }
    audio::WaveData wav{rate, 1, {p.pcm, p.pcm + p.samples}};
    // Keep very short transients on their original clock; zero pad the analysis window only.
    wav.samples.resize(size_t(padded), 0.f);
    int n = 0;
    auto track = pitch::estimateF0Range(range, wav.samples.data(), int(wav.samples.size()), rate, &n);
    if (n < 2 || track.size() != size_t(n)) throw std::runtime_error("K0 pitch analysis failed");
    options.frameCountOverride = n;
    options.f0Track = &track;
    auto source = wave_analysis::analyzeWave(wav, options);
    if (source.frames.size() < 2 || !(source.params.timeStep > 0)) throw std::runtime_error("K0 spectral analysis failed");
    if (key.enabled()) {
        acache::Writer out;
        if (k0Fields(wcs_cache::Store{out},source,options,rate,expected)) out.save(key);
    }
    return source;
}

void alignCarrier(dsp::RuntimeFrame& f) {
    if (f.phase.empty()) return;
    const double base = f.phase.front();
    auto align = [base](std::vector<float>& phase) {
        for (size_t k=0; k<phase.size(); ++k)
            phase[k] = float(std::remainder(phase[k] - (k+1)*base, 6.283185307179586));
    };
    align(f.phase);
    for (auto& b : f.residual.blocks) align(b.phase);
}
}

std::vector<float> render(const Request& r) {
    const int rate = r.sampleRate;
    if (rate < 8000 || rate > 192000 || r.outputSamples < 1 || r.outputSamples > 0x1fffffff ||
        !(checked(r.stepSeconds) > 0.) || r.f0Hz.empty() || r.parts.empty())
        throw std::runtime_error("Invalid K0 timeline");
    const int hop = int(std::lround(rate * .0025));
    const double step = double(hop) / rate;
    const int count = (r.outputSamples + hop - 1) / hop + 1;
    const double end = double(r.outputSamples - 1) / rate;
    auto time = [&](int i) { return std::min(end, i * step); };
    std::vector<double> weights(count), gains(count);
    std::vector<float> shared(count);
    for (int i=0; i<count; ++i) shared[i] = pitchAt(r, time(i)/r.stepSeconds);
    dsp::RuntimeModel assembled;
    llsm::Model grains;
    grains.params.nfrm = count;
    grains.params.nhop = hop;
    grains.frames.resize(count);
    for (const auto& p : r.parts) {
        if (!p.pcm || p.samples < 1 || p.samples > 0x1fffffff) throw std::runtime_error("Invalid K0 PCM");
        int first = count, last = -1;
        for (int i=0; i<count; ++i) {
            const double t = time(i);
            gains[i] = std::max(0., p.gainAt ? checked(p.gainAt(t)) : sample(p.gain, t/r.stepSeconds, 1.));
            if (gains[i] > 0) { first = std::min(first,i); last = i; }
        }
        if (last < first) continue;
        bool silent = true;
        for (int i=0; i<p.samples; ++i) if (std::abs(checked(p.pcm[i])) >= 1.e-12) silent = false;
        if (silent) continue;
        const auto source = analyze(p, rate);
        // Map only the support of this part, with guard frames for pitch-run references.
        first = std::max(0, first-6);
        last = std::min(count-1, last+6);
        const int n = last-first+1;
        std::vector<float> positions(n), target(n), formants(n), roughness(n);
        std::vector<Controls> controls(n);
        std::vector<pitch::ShiftPitchParams::Voice> voice(n);
        for (int j=0; j<n; ++j) {
            const double t = time(first+j), x = t/r.stepSeconds;
            double s = p.sourceAt ? checked(p.sourceAt(t)) : sample(p.sourceSeconds,x,t);
            positions[j] = float(std::clamp(s,0.,double(p.samples-1)/rate)/source.params.timeStep);
            formants[j] = float(std::clamp(sample(p.formantSemitones,x,0.), -24.,24.));
            if (!p.controls.empty()) {
                Cursor c(x,p.controls.size());
                auto& a = controls[j];
                for (int k=0; k<12; ++k)
                    a[k] = float(std::clamp(c.blend(p.controls[c.lo][k],p.controls[c.hi][k]),k>=10?0.:-100.,100.));
                voice[j] = {a[7],a[8],a[9]};
                roughness[j] = a[11];
            }
        }
        auto mapped = synth::resampleFrameTimeline(source, positions, n, hop, float(step));
        for (int j=0; j<n; ++j)
            if (mapped.frames[j].f0 > 0 && sample(p.voiced,time(first+j)/r.stepSeconds,1.) >= .5)
                target[j] = shared[first+j];
        pitch::ShiftPitchParams shift;
        shift.voice = voice.data();
        synth::shiftPitchRuns(mapped, target, shift);
        for (int j=0; j<n; ++j) if (target[j]<=0) mapped.frames[j].f0=0;
        if (std::any_of(roughness.begin(), roughness.end(), [](float v){return v>0;}))
            synth::applyBandFloor(mapped,target,rate,0,roughness.data());
        applyTimbre(mapped,controls,formants);
        auto decoded = dsp::lmixToLv0Llsm(mapped);
        if (assembled.frames.empty()) {
            assembled = decoded;
            assembled.frames.clear();
            assembled.frames.resize(count);
            assembled.nfrm = count;
        }
        assembled.maxHarmonics = std::max(assembled.maxHarmonics,decoded.maxHarmonics);
        for (int j=0; j<n; ++j) {
            const int i = first+j;
            const double gain = gains[i];
            if (gain<=0) continue;
            auto& b = decoded.frames[j];
            if (r.parts.size()>1) alignCarrier(b);
            auto& grain = grains.frames[i];
            const double fraction = gain/(weights[i]+gain);
            grain.p2b += float(fraction*(mapped.frames[j].p2b-grain.p2b));
            grain.p2d += float(fraction*(mapped.frames[j].p2d-grain.p2d));
            if (!weights[i]) {
                for (float& v:b.amplitude) v*=float(gain);
                for (float& v:b.residual.env) v+=float(std::log(gain));
                b.opt.reset();
                assembled.frames[i] = std::move(b);
            } else mergeFrame(assembled.frames[i],b,gain,weights[i]);
            weights[i]+=gain;
        }
    }
    if (assembled.frames.empty()) return std::vector<float>(r.outputSamples);
    for (int i=0; i<count; ++i) if (!weights[i])
        assembled.frames[i].residual.env.assign(assembled.spectrumLen,-70.f);
    // Exactly one noise generator, harmonic phase clock and grain pass for the joined model.
    dsp::crtSrand(1);
    dsp::SynthParams params;
    dsp::initSynthParams(params,assembled.bandCount);
    auto excitation = synth::buildExcitation(rate,params.unknown40,params.unknown44,params.unknown48,params.unknown4C,assembled);
    auto y = synth::synthesizeWavee(excitation,grains);
    if (y.size()<size_t(r.outputSamples)) throw std::runtime_error("Truncated K0 synthesis");
    y.resize(r.outputSamples);
    for (int i=0; i<r.outputSamples; ++i) {
        if (!weights[i/hop] && !weights[i/hop+1]) y[i]=0;
        if (!std::isfinite(y[i])) throw std::runtime_error("Non-finite K0 output");
    }
    return y;
}
}
