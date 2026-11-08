import json, glob, os, sys, numpy as np, soundfile as sf, librosa
BANDS=[(0,1000),(1000,2500),(2500,4000),(4000,6000),(6000,9000)]
def prof(x,sr):
    x=x.mean(1) if x.ndim>1 else x
    S=np.abs(librosa.stft(x.astype(np.float32),n_fft=1024,hop_length=256))**2; f=librosa.fft_frequencies(sr=sr,n_fft=1024)
    e=S.sum(0); keep=e>e.max()*0.01
    if keep.sum()<3: return None
    S=S[:,keep]; tot=S.sum()
    b=[10*np.log10(S[(f>=lo)&(f<hi)].sum()/tot+1e-12) for lo,hi in BANDS]
    hf=S[(f>=4000)&(f<8000)]; flat=float(np.mean(np.exp(np.mean(np.log(hf+1e-12),0))/(np.mean(hf,0)+1e-12)))
    return np.array(b), flat
for name in sys.argv[1:]:
    rows=[]
    for rq in sorted(glob.glob(name+'/*_req.json')):
        i=os.path.basename(rq)[:5]; r=json.load(open(rq,encoding='utf-8'))
        x,sr=sf.read(f'{name}/{i}_in.wav'); o,_=sf.read(f'{name}/{i}_out.wav')
        if len(o)<sr*0.06: continue
        pi,po=prof(x,sr),prof(o,sr)
        if pi is None or po is None: continue
        sm=np.array(r['source_midi']); tm=np.array(r['target_midi']); v=(sm>0)&(tm>0)
        shift=float(np.median(tm[v]-sm[v])) if v.any() else 0
        mp=np.array(r['time_map']) if r['time_map'] else np.array([[0,0],[1,1]]); stretch=(mp[-1,1]-mp[0,1])/max(1e-6,mp[-1,0]-mp[0,0])
        rows.append((shift,stretch,*(po[0]-pi[0]),pi[0][3],po[0][3],pi[1],po[1]))
    R=np.array(rows)
    print(f'== {name} requests {len(R)}  shift median {np.median(R[:,0]):+.1f}  stretch(src/tgt) median {np.median(R[:,1]):.2f}')
    print('   输出-输入 各频段能量占比变化(dB):', '  '.join(f'{lo//1000}-{hi/1000:g}k:{np.median(R[:,2+k]):+.1f}' for k,(lo,hi) in enumerate(BANDS)))
    print('   4-6kHz 占比 输入 %.1f dB  输出 %.1f dB；高频平坦度(越低越像纯谐波) 输入 %.2f 输出 %.2f'%(np.median(R[:,7]),np.median(R[:,8]),np.median(R[:,9]),np.median(R[:,10])))
    for lab,m in (('移调>+6',R[:,0]>6),('移调<=+2',R[:,0]<=2)):
        if m.any(): print('   %s n=%d：4-6k 变化 %+.1f dB，平坦度 输入 %.2f→输出 %.2f'%(lab,m.sum(),np.median(R[m,5]),np.median(R[m,9]),np.median(R[m,10])))
