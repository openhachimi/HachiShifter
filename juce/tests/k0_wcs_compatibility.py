"""Headless integration test; never writes the source HJPX or source voicebank.
--capture is wcs_k0_capture.cpp compiled as a standalone Windows console tool.
"""
import argparse, hashlib, json, pathlib, queue, shutil, subprocess, threading

p=argparse.ArgumentParser()
for name in ('editor','baseline','engine','capture','project','voice','out'):
    p.add_argument('--'+name,required=True)
a=p.parse_args()
paths={k:pathlib.Path(v).resolve() for k,v in vars(a).items()}
out=paths['out'];out.mkdir(parents=True,exist_ok=True)
bank=out/'bank';bank.mkdir(exist_ok=True)
for f in paths['voice'].iterdir():
    if f.is_file() and (f.name.startswith(('xiang.','xiao.')) or f.name in ('oto.ini','prefix.map','moreconfig.txt','desc.mrq')):
        shutil.copy2(f,bank/f.name)
project_hash=hashlib.sha256(paths['project'].read_bytes()).hexdigest()
checks={};results={}
# The reconstructed backend's cold analysis and serialized warm model are not
# bit-identical. Warm both selected files once before comparing editor paths.
for name in ('xiang','xiao'):
    warm=subprocess.run([str(paths['engine']),str(bank/(name+'.wav')),str(out/(name+'-warm.wav')),
        'E3','180','K0','0','650','100','0','100','0','!102',''],capture_output=True,timeout=90)
    checks[name+'/analysis_warmup']=warm.returncode==0

class Client:
    def __init__(self,exe):
        self.p=subprocess.Popen([str(exe),'--mcp'],stdin=subprocess.PIPE,stdout=subprocess.PIPE,
            stderr=subprocess.DEVNULL,text=True,encoding='utf-8',creationflags=subprocess.CREATE_NO_WINDOW)
        self.q=queue.Queue();self.i=0
        def read():
            for line in self.p.stdout:self.q.put(line)
        threading.Thread(target=read,daemon=True).start();self.rpc('initialize',{})
    def rpc(self,method,params):
        self.i+=1;self.p.stdin.write(json.dumps(dict(jsonrpc='2.0',id=self.i,method=method,params=params))+'\n');self.p.stdin.flush()
        return json.loads(self.q.get(timeout=180))
    def call(self,name,args={}):
        r=self.rpc('tools/call',dict(name=name,arguments=args))
        if 'error' in r:raise RuntimeError(r)
        text=r['result']['content'][0]['text']
        try:value=json.loads(text)
        except ValueError:value=text
        return value
    def close(self):
        self.p.stdin.close();self.p.wait(timeout=15)

def run(label,editor,flags='K0',global_flags='HF2Mf100',curves=True,missing=False,mixed=False):
    d=out/label;d.mkdir(exist_ok=True)
    shutil.copy2(paths['capture'],d/'WCSNDM-capture.exe')
    shutil.copy2(paths['engine'],d/'WCSNDM.exe')
    if not missing:shutil.copy2(paths['engine'].parent/'WCSNDM-K0.exe',d/'WCSNDM-K0.exe')
    c=Client(editor)
    try:
        c.call('project_open',{'path':str(paths['project'])})
        snap=c.call('project_snapshot')
        track=next(t for t in snap['tracks'] if t['pitch_algorithm']=='utau')
        notes=[n for clip in track['clips'] for n in clip['notes']]
        note=next(n for n in notes if n['label']=='xiang' and 4<n['start_seconds']<6)
        previous=next(n for n in notes if n['label']=='xiao' and 4<n['start_seconds']<5)
        c.call('set_track',{'track_id':track['id'],'voicebank_directory':str(bank),'utau_global_flags':global_flags})
        c.call('set_note',{'note_id':note['id'],'utau_flags':flags,'flag_curve_enabled':curves})
        c.call('set_utau_resampler',{'path':str(d/'WCSNDM-capture.exe')})
        ids=[note['id']]
        if mixed:
            c.call('set_note',{'note_id':previous['id'],'utau_flags':'K2','flag_curve_enabled':False})
            ids.append(previous['id'])
        c.call('utau_render_selection',{'note_ids':ids})
        result=c.call('render_prepare',{'wait':True,'timeout_seconds':120})
        after=c.call('project_snapshot')
        retained=next(n for t in after['tracks'] for clip in t['clips'] for n in clip['notes'] if n['id']==note['id'])
        checks[label+'/stored_controls_retained']=retained['utau_flags']==flags and retained['flag_curves']==note['flag_curves']
        rows=[]
        for argfile in d.glob('*/argv.utf16'):
            args=argfile.read_bytes().decode('utf-16-le').splitlines();wav=argfile.parent/'render.wav'
            rows.append(dict(args=args,exit=int((argfile.parent/'exit.txt').read_text()),
                             wav=str(wav) if wav.exists() else None,
                             sha256=hashlib.sha256(wav.read_bytes()).hexdigest() if wav.exists() else None))
        results[label]=dict(result=result,captures=rows)
        print(label,result,flush=True)
        return result,rows
    finally:c.close()

old,rows=run('baseline',paths['baseline'])
checks['baseline_269_filtered']=isinstance(old,dict) and 'not applied' in old['backend'] and rows[0]['args'][5]=='K0'
fixed,rows=run('fixed',paths['editor'])
checks['fixed_external']=isinstance(fixed,dict) and 'native-fallback' not in fixed['backend']
checks['fixed_notice']=isinstance(fixed,dict) and 'not applied' not in fixed['backend']
checks['fixed_protocol']=len(rows)==1 and rows[0]['args'][5]=='K0Mf100' and len(rows[0]['args'])==17 and 'Mb:' in rows[0]['args'][16] and rows[0]['exit']==0
fixed_hash=rows[0]['sha256']
clean,rows=run('clean-reference',paths['editor'],global_flags='',curves=False)
checks['WCS_controls_effective']=len(rows)==1 and rows[0]['sha256']!=fixed_hash
for label,flags,expected in [('stretch','K0e','K0eMf100'),('first-K0','K0K2g12.5','K0g12.5Mf100')]:
    status,rows=run(label,paths['editor'],flags=flags)
    checks[label+'/external']=isinstance(status,dict) and 'native-fallback' not in status['backend']
    checks[label+'/protocol']=len(rows)==1 and rows[0]['args'][5]==expected and len(rows[0]['args'])==17 and rows[0]['exit']==0
for side,exe in [('old',paths['baseline']),('new',paths['editor'])]:
    status,rows=run('K2-'+side,exe,flags='K2K0')
    checks['K2-'+side+'/unchanged_arguments']=len(rows)==1 and rows[0]['args'][5]=='K2K0HF2Mf100' and len(rows[0]['args'])==17
checks['K2_pcm_unchanged']=results['K2-old']['captures'][0]['sha256']==results['K2-new']['captures'][0]['sha256']
status,rows=run('missing-backend',paths['editor'],missing=True,mixed=True)
checks['missing_no_fallback']=isinstance(status,str) and 'no native fallback used' in status and 'used native resampler fallback' not in status
checks['missing_K2_survives']=any(r['args'][5].startswith('K2') and r['exit']==0 and r['wav'] for r in rows)
checks['missing_K0_no_audio']=any(r['args'][5]=='K0Mf100' and r['exit']!=0 and r['wav'] is None for r in rows)
checks['project_unchanged']=hashlib.sha256(paths['project'].read_bytes()).hexdigest()==project_hash
report=dict(checks=checks,passed=sum(checks.values()),total=len(checks),failed=[k for k,v in checks.items() if not v],results=results)
(out/'verification.json').write_text(json.dumps(report,ensure_ascii=False,indent=2),'utf-8')
print('CHECKS',report['passed'],report['total'],report['failed'])
raise SystemExit(0 if all(checks.values()) else 1)
