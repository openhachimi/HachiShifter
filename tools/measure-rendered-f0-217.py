"""Offline FCPE measurement; mirrors FcpeAnalyzer mel/decode; no NN downloads.
Unlike native FcpeAnalyzer this diagnostic has no SourceVoicing post-mask; reports
confidence and RMS so callers can exclude silence explicitly.
"""
import argparse,sys,pathlib,json,math
import numpy as np
import soundfile as sf
def main(a):
    sys.path.append(a.packages);import onnxruntime as ort
    y,sr=sf.read(a.audio,dtype='float32');y=y.mean(axis=1) if y.ndim==2 else y
    x=np.interp(np.arange(round(len(y)*16000/sr))*sr/16000,np.arange(len(y)),y).astype(np.float32)
    def hmel(h):return np.where(h>=1000,15+np.log(np.maximum(h,1e-8)/1000)/(np.log(6.4)/27),h/(200/3))
    def mhz(m):return np.where(m>=15,1000*np.exp((m-15)*np.log(6.4)/27),m*(200/3))
    hz=mhz(np.linspace(hmel(np.array(0)),hmel(np.array(8000)),130));f=np.arange(513)*16000/1024
    w=np.maximum(0,np.minimum((f[None,:]-hz[:-2,None])/(hz[1:-1,None]-hz[:-2,None]),(hz[2:,None]-f[None,:])/(hz[2:,None]-hz[1:-1,None])))*(2/(hz[2:]-hz[:-2]))[:,None]
    padded=np.pad(x,(432,432),mode='reflect'); frames=np.lib.stride_tricks.sliding_window_view(padded,1024)[::160];win=np.hanning(1024).astype(np.float32);mel=np.empty((len(frames),128),dtype=np.float32);rms=np.empty(len(frames))
    for start in range(0,len(frames),1000):
        z=frames[start:start+1000];mag=np.abs(np.fft.rfft(z*win,axis=1));mel[start:start+len(z)]=np.log(np.maximum(1e-9,mag@w.T));rms[start:start+len(z)]=np.sqrt(np.mean(z*z,axis=1))
    opts=ort.SessionOptions();opts.intra_op_num_threads=4;s=ort.InferenceSession(a.model,sess_options=opts,providers=['CPUExecutionProvider']);out=[];conf=[]
    cmin=1200*np.log2(32.7/10);cmax=1200*np.log2(1975.5/10)
    for core in range(0,len(mel),3000):
        lo=max(0,core-128);hi=min(len(mel),core+3000+128);v=s.run(None,{s.get_inputs()[0].name:mel[lo:hi][None,:,:]})[0][0];v=v[core-lo:min(core+3000,len(mel))-lo];best=np.argmax(v,axis=1);cs=np.linspace(cmin,cmax,v.shape[1]);
        for r,b in zip(v,best):
            inds=np.arange(max(0,b-4),min(len(r),b+5));weight=r[inds].sum();cc=(cs[inds]*r[inds]).sum()/weight if weight>1e-9 else 0.;out.append(69+12*np.log2((10*2**(cc/1200))/440) if weight>1e-9 else 0.);conf.append(float(r[b]))
    t=np.arange(len(out))*.01+.005;np.savez_compressed(a.out,time=t,midi=out,confidence=conf,rms=rms[:len(out)]);print(json.dumps(dict(frames=len(out),voiced=sum(c>.05 for c in conf),out=a.out)))
if __name__=='__main__':
    p=argparse.ArgumentParser();p.add_argument('audio');p.add_argument('out');p.add_argument('--model',default='G:/HachiShifter-0.2.4-Windows-x64/models/fcpe/fcpe.onnx');p.add_argument('--packages',default='G:/HachiShifter-0.2.4-Windows-x64/engines/diffsinger/packages');main(p.parse_args())
