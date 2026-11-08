import json, glob, os, sys, numpy as np, soundfile as sf, librosa
def comb(y,sr,midi,frame_s=0.005):
    y=y.mean(1) if y.ndim>1 else y; n_fft=2048; hop=256
    S=np.abs(librosa.stft(y.astype(np.float32),n_fft=n_fft,hop_length=hop))**2; f=librosa.fft_frequencies(sr=sr,n_fft=n_fft)
    band=(f>=4000)&(f<8000); vals=[]
    for j in range(S.shape[1]):
        k=int(j*hop/sr/frame_s)
        if k>=len(midi) or midi[k]<=0: continue
        f0=440*2**((midi[k]-69)/12); col=S[band,j]; ff=f[band]
        if col.sum()<=0: continue
        d=np.abs(ff/f0-np.round(ff/f0))*f0; on=d<0.15*f0
        vals.append(col[on].sum()/col.sum())
    return np.median(vals) if len(vals)>3 else np.nan
for name in sys.argv[1:]:
    R=[]
    for rq in sorted(glob.glob(name+'/*_req.json')):
        i=os.path.basename(rq)[:5]; r=json.load(open(rq,encoding='utf-8'))
        sm=np.array(r['source_midi']); tm=np.array(r['target_midi']); v=(sm>0)&(tm>0)
        if v.sum()<10: continue
        x,sr=sf.read(f'{name}/{i}_in.wav'); o,_=sf.read(f'{name}/{i}_out.wav')
        mp=np.array(r['time_map']) if r['time_map'] else None
        # 输入用源音高（按时间映射到输入时间轴）
        t=np.arange(len(sm))*0.005
        if mp is not None and len(mp)>1:
            src_t=np.interp(t,mp[:,0],mp[:,1]); n_in=int(len(x)/sr/0.005)+1; sm_in=np.zeros(n_in)
            for k in range(len(sm)):
                kk=int(src_t[k]/0.005)
                if 0<=kk<n_in: sm_in[kk]=sm[k]
            for k in range(1,n_in):
                if sm_in[k]==0 and sm_in[k-1]>0: sm_in[k]=sm_in[k-1]
        else: sm_in=sm
        ci,co=comb(x,sr,sm_in),comb(o,sr,tm)
        R.append((float(np.median(tm[v]-sm[v])),ci,co))
    R=np.array(R); R=R[np.isfinite(R).all(1)]
    print(f'== {name}: 4-8kHz 落在谐波上的能量比例（随机≈0.30，纯谐波→1）')
    for lab,m in (('|移调|<=2',abs(R[:,0])<=2),('2<|移调|<=6',(abs(R[:,0])>2)&(abs(R[:,0])<=6)),('|移调|>6',abs(R[:,0])>6)):
        if m.sum(): print(f'   {lab} n={m.sum()}: 输入 {np.median(R[m,1]):.2f} → 输出 {np.median(R[m,2]):.2f}')
