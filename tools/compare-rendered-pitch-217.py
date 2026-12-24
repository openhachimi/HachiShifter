"""Compare existing same-material rendered F0 vs score; read only."""
import pathlib,runpy,argparse,json,numpy as np
m=runpy.run_path(str(pathlib.Path(__file__).with_name('diagnose-native-pitch-217.py')))
def stat(x):
    v=np.asarray(x);return None if len(v)==0 else dict(count=len(v),medianAbsCents=float(np.median(abs(v))),p95AbsCents=float(np.percentile(abs(v),95)),maximumAbsCents=float(max(abs(v))),over100=int(sum(abs(v)>100)),over600=int(sum(abs(v)>600)),nearOctave=int(sum(abs(abs(v)-1200)<150)))
def main(a):
    t=m['load'](a.project);track=next(x for x in t['c'] if x['type']=='Track' and x['p']['name']=='Main1');notes=[(cl['p']['startSeconds']+n['p']['startSeconds'],n['p']) for cl in track['c'] if cl['type']=='Clip' for n in cl['c'] if n['type']=='Note' and n['p'].get('sourcePitchMeasured') and n['p'].get('pronunciationKind')!='transition'];out={}
    for key,path in [('utau',a.utau),('mod100',a.mod100)]:
        p=np.load(path);tm=p['time'];mi=p['midi'];good=(p['confidence']>.05)&(p['rms']>1e-4)&np.isfinite(mi);whole=[];attack=[];body=[];rows=[]
        for start,n in notes:
            local=tm-start;mask=good&(local>=0)&(local<n['durationSeconds']);err=(mi[mask]-n['midiNote'])*100;at=mask&(local<=min(.05,.3*n['durationSeconds']));bo=mask&(local>=.2*n['durationSeconds'])&(local<=.8*n['durationSeconds']);ea=(mi[at]-n['midiNote'])*100;eb=(mi[bo]-n['midiNote'])*100;whole.extend(err);attack.extend(ea);body.extend(eb);rows.append(dict(id=n['id'],label=n['label'],time=start,score=n['midiNote'],whole=stat(err),attack=stat(ea),body=stat(eb)))
        out[key]=dict(allNominal=stat(whole),attack=stat(attack),body=stat(body),notes=rows)
    out['caveat']='FCPE frontend mirror, no SourceVoicing postmask; filtered confidence>.05,RMS>1e-4; source-selected ordinary nominal windows only. Score-relative not imported target PB-relative; not listening acceptance.';pathlib.Path(a.out).write_text(json.dumps(out,indent=2),encoding='utf-8')
if __name__=='__main__':
    p=argparse.ArgumentParser();p.add_argument('project');p.add_argument('utau');p.add_argument('mod100');p.add_argument('out');main(p.parse_args())
