"""Compare the PCM from --check-mld-consonant-clocks using only stdlib."""
import csv, math, sys, wave, array, statistics as st
from pathlib import Path

root = Path(sys.argv[1])
failures=[]
rate = 48000

def rms(x):
    return math.sqrt(st.fmean(v*v for v in x))

def crossings(x):
    # Cycle frequency for voiced tones; zero-crossing rate / 2 for noise.
    edges = [i-a/(b-a) for i,(a,b) in enumerate(zip(x,x[1:])) if a <= 0 < b]
    return (len(edges)-1)*rate/(edges[-1]-edges[0]) if len(edges)>2 else 0

def peak(x):
    # Hann-windowed Goertzel search, independent of the engine pitch estimate.
    signal=[v*(.5-.5*math.cos(2*math.pi*i/(len(x)-1))) for i,v in enumerate(x)]
    def power(hz):
        coef=2*math.cos(2*math.pi*hz/rate)
        a=b=0.
        for v in signal: a,b=v+coef*a-b,a
        return a*a+b*b-coef*a*b
    mid=max(range(90,461,3),key=power)
    return max((mid+j/10 for j in range(-30,31)),key=power)

def measure(kind,engine,velocity):
    tag = f'{kind}-{engine}-{velocity}'
    with (root/(tag+'.csv')).open(encoding='utf-8-sig') as f:
        clock = [(float(p['target_seconds']),float(p['source_seconds'])) for p in csv.DictReader(f)]
    boundary = .24*2**((100-velocity)/100)
    assert len(clock)==3 and all(abs(a-c)<1e-7 and abs(b-d)<1e-7 for (a,b),(c,d) in zip(clock,[(0,.02),(boundary,.26),(.96,.98)]))
    with wave.open(str(root/(tag+'.wav'))) as f:
        assert (f.getnchannels(),f.getframerate(),f.getsampwidth())==(1,rate,2)
        x = array.array('h',f.readframes(f.getnframes()))
        if sys.byteorder!='little': x.byteswap()
    assert abs(len(x)-.96*rate)<=1
    def cut(a,b):return x[round(a*rate):round(b*rate)]
    start = cut(.035,boundary-.035)
    body = cut(boundary+.09,.86)
    # Find first sustained level change across the independent loud vowel.
    threshold = (rms(start)+rms(body))*.5
    onset = next((i for i in range(40,850) if all(rms(cut((i+j-5)/1000,(i+j+5)/1000))>threshold for j in (0,5,10))),None)
    assert onset is not None and min(rms(start),rms(body))>100
    return peak(start) if kind=='voiced' else crossings(start),peak(body),boundary*1000,onset

print('kind,engine,velocity,onset_rate_hz,varispeed_hz,vowel_hz,expected_ms,observed_ms,error_ms')
for kind in ['voiced','fricative']:
    for engine in ['mld3','mld5']:
        for velocity in [100,50,150]:
            hz,vowel,t,actual=measure(kind,engine,velocity)
            if velocity==100: base=hz
            print(f'{kind},{engine},{velocity},{hz:.2f},{base*240/t:.2f},{vowel:.2f},{t:.3f},{actual},{actual-t:.3f}')
            if (abs(actual-t)>10 or abs(vowel-300)>3 or abs(hz/base-1)>.05
                    or (kind=='voiced' and abs(hz-180)>2)
                    or (velocity!=100 and abs(hz-base)>=abs(hz-base*240/t))):
                failures.append((kind,engine,velocity))
if failures:
    raise SystemExit(f'Check the declared pitch target, time map and output: {failures}')
