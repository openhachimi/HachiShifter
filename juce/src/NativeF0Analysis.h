#pragma once
#include "NativeSourceTimeMap.h"
#include "backend/AudioFileReader.h"
#include <juce_dsp/juce_dsp.h>
#include <complex>

namespace hachi::nativeF0
{
inline float toMidi(double hz) { return float(69.+12.*std::log2(hz/440.)); }
inline double toHz(float midi) { return 440.*std::exp2((midi-69.)/12.); }

inline NativeF0Curve measured(const NoteData& n)
{
    NativeF0Curve out;
    if ((n.sourceF0 ? n.sourceF0->wasUnpitched : n.nativeUnpitched) || n.sourceMidiCenter<0 || n.durationSeconds<=0) return out;
    for (auto& p:n.contour)
    {
        const auto x=std::clamp(p.timeSeconds/n.durationSeconds,0.,1.);
        const auto midi=p.voiced ? n.sourceMidiCenter+p.relativeCents*.01f : 0.f;
        if (!out.points.empty() && out.points.back().x==x) out.points.back().midi=midi;
        else out.points.push_back({x,midi});
    }
    return out;
}

// A short, bounded search on the decoded original. Rank correlation peaks
// using their harmonic series, so a missing fundamental need not be the
// loudest bin. A later multiple of a near-identical period is penalised.
struct Probe
{
    static constexpr int size=2048;
    juce::dsp::FFT fft{11};
    std::vector<std::complex<float>> frame=std::vector<std::complex<float>>(size),spectrum=frame;
    std::vector<double> energy=std::vector<double>(size);
    std::vector<float> power=std::vector<float>(size);
    float measure(const std::vector<float>& pcm,double rate,int centre,float guide=0.f)
    {
        const auto n=std::min(int(pcm.size()),int(.060*rate));
        if (n<rate*.012 || centre<0 || centre>=int(pcm.size())) return 0;
        const int begin=std::clamp(centre-n/2,0,int(pcm.size())-n);
        double average=0;
        for(int i=0;i<n;++i) average+=pcm[begin+i];
        average/=n;
        std::fill(frame.begin(),frame.end(),std::complex<float>{});
        for(int i=0;i<n;++i)
        {
            const float value=float(pcm[begin+i]-average);
            frame[i]=value; energy[i+1]=energy[i]+double(value)*value;
        }
        const int a=std::max(0,centre-begin-int(.004*rate));
        const int b=std::min(n,centre-begin+int(.004*rate));
        double localSum=0;
        for (int i=a;i<b;++i) localSum+=frame[i].real();
        if (b<=a || energy[n]<n*1.e-8
            || energy[b]-energy[a]-localSum*localSum/(b-a)<std::max(1.e-7,energy[n]*.0005)) return 0;
        fft.perform(frame.data(),spectrum.data(),false);
        for (int i=0;i<size;++i) { power[i]=std::norm(spectrum[i]); spectrum[i]=power[i]; }
        fft.perform(spectrum.data(),frame.data(),true);
        const auto corr=[&](int lag) {
            const double den=std::sqrt(energy[n-lag]*(energy[n]-energy[lag]));
            return den>1.e-10 ? frame[lag].real()/den : 0.;
        };
        double best=-1.,midi=0.;
        const int limit=std::min(n/2,int(std::ceil(rate/55.)));
        for (int j=std::max(2,int(rate/1600.));j<=limit;++j)
        {
            const double c=corr(j);
            if (c<(guide>0?.28:.46)) continue;
            const double l=corr(j-1),r=corr(j+1);
            if (l>=c || r>c) continue;
            const double lag=j+std::clamp(.5*(l-r)/(l-2*c+r),-.5,.5);
            const double hz=rate/lag;
            if(hz<55 || hz>1600) continue;
            const auto pitch=toMidi(hz);
            if (guide>0 && std::abs(pitch-guide)>1.5f) continue;
            double harmonics=0.,total=0.;
            for(int h=1;h*hz<rate*.46 && h<=12;++h)
            {
                const int bin=int(std::round(h*hz*size/rate));
                const int side=std::max(2,int(std::round(hz*.40*size/rate)));
                const auto peak=std::max({power[bin-1],power[bin],power[bin+1]});
                harmonics+=peak; total+=peak+.5*(power[bin-side]+power[bin+side]);
            }
            const double contrast=harmonics/std::max(total,1.e-12);
            if (contrast<.64 && c<.73 && guide<=0) continue;
            const auto score=c+.18*contrast-.055*std::log2(lag)
                -(guide>0?.045*std::abs(pitch-guide):0.);
            if (score>best) {best=score;midi=pitch;}
        }
        return float(midi);
    }
};

struct Result { NativeF0Curve curve; juce::String error; };

// Use the clip's actual crop, consonant map and time handles. Never analyse
// the preceding or following syllable to supply a missing periodic carrier.
inline Result analyse(const ClipData& audio,const NoteData& n,NativeF0Mode mode,
                      const NativeF0Curve& guide={})
{
    auto failure=[](const char* message){return Result{{},juce::String::fromUTF8(message)};};
    if (!(n.durationSeconds>0 && n.durationSeconds<=600.)) return failure("请先切分较长的录音，再修正单个音节。");
    const auto raw=measured(n);
    const auto map=nativeSourceTimeMap(audio);
    const auto time=[&](double x){return audio.sourceOffsetSeconds+
        nativeSourceTimeAt(map,n.startSeconds+x*n.durationSeconds);};
    juce::AudioFormatManager formats; formats.registerBasicFormats();
    auto reader=backend::createAudioReader(formats,audio.sourceFile);
    if(!reader || !(reader->sampleRate>=8000 && reader->sampleRate<=384000))
        return failure("无法读取该音节的原始录音。");
    const auto rate=reader->sampleRate;
    const auto first=std::max<juce::int64>(0,std::llround(time(0)*rate));
    const auto end=std::min<juce::int64>(reader->lengthInSamples,std::llround(time(1)*rate));
    if(end<=first || end-first>rate*600.) return failure("请检查音节的录音范围。");
    const int step=std::max(1,int(std::round(rate/12000.)));
    const int block=step*2048;
    juce::AudioBuffer<float> buffer(2,block);
    std::vector<float> pcm;
    for (auto start=first;start<end;start+=block)
    {
        const auto count=int(std::min<juce::int64>(end-start,block));
        if(!reader->read(&buffer,0,count,start,true,true) || backend::audioReaderFailed(*reader))
            return failure("音频解码未完成，请稍后重试。");
        for (int i=0;i+step<=count;i+=step)
        {
            float sum=0;
            for(int j=i;j<i+step;++j) sum+=buffer.getSample(0,j)+buffer.getSample(1,j);
            pcm.push_back(sum/(2.f*step));
        }
    }
    const auto probeAt=[&](double x){return int(std::llround((time(x)*rate-first)/step));};
    Probe probe;
    const int steps=std::max(2,int(std::ceil(n.durationSeconds/.005)));
    NativeF0Curve out{mode,false,{}};
    auto& knots=out.points;
    for (int i=0;i<=steps;++i)
    {
        const double x=double(i)/steps;
        knots.push_back({x,raw.at(x)});
    }
    int changes=0;
    const auto measure=[&](int i,float hint){
        const auto x=knots[i].x;
        const auto pos=n.startSeconds+x*n.durationSeconds;
        if(pos<0 || pos>audio.durationSeconds || pcm.empty()) return 0.f;
        return probe.measure(pcm,rate/step,std::clamp(probeAt(x),0,int(pcm.size())-1),hint);
    };
    if(mode==NativeF0Mode::gaps)
    {
        for(int i=1;i<steps;++i)
        {
            if(knots[i].midi || !knots[i-1].midi) continue;
            const int left=i-1;
            while(i<=steps && !knots[i].midi) ++i;
            if(i>steps || (i-left)*n.durationSeconds/steps>.125
                || std::abs(knots[i].midi-knots[left].midi)>5) continue;
            for(int j=left+1;j<i;++j)
            {
                const auto hint=knots[left].midi+(knots[i].midi-knots[left].midi)*float(j-left)/(i-left);
                if (measure(j,hint)>0) {knots[j].midi=hint; ++changes;}
            }
        }
    }
    else
    {
        for(int i=0;i<=steps;++i)
        {
            auto& k=knots[i];
            const auto hint=mode==NativeF0Mode::manual?guide.at(k.x):0.f;
            const auto m=measure(i,hint);
            if (mode==NativeF0Mode::manual)
            {
                k.midi=m>0?m:(k.midi>0?hint:0.f);
                if(k.midi>0) ++changes;
            }
            else if(m>0 && (!k.midi || std::abs(std::abs(m-k.midi)-12)<.7f))
            {k.midi=m;++changes;}
        }
    }
    if(!changes) return failure(mode==NativeF0Mode::gaps ? "未找到两侧都有音高且具有周期的短断点。"
        : "未找到可修复的周期，已保留当前模式。可尝试手动指定源 F0。");
    return {std::move(out),{}};
}
}
