"""Read-only measured source/annotation/target diagnostics; no source asset writes."""
import runpy,pathlib,csv,re,bisect,statistics,json,argparse,math
m=runpy.run_path(str(pathlib.Path(__file__).with_name('diagnose-native-pitch-217.py')))
def quant(v):
    a=sorted(v)
    return None if not a else dict(count=len(a),median=statistics.median(a),p95=a[int(.95*(len(a)-1))],maximum=a[-1])
def midi(s):
    q=re.fullmatch(r'([A-G])([#b]?)(-?\d+)([+-]\d+(?:\.\d+)?)?',s)
    if not q:return None
    return (int(q[3])+1)*12+dict(C=0,D=2,E=4,F=5,G=7,A=9,B=11)[q[1]]+({'#':1,'b':-1}.get(q[2],0))+float(q[4] or 0)/100
def main(a):
    ann={}
    with open(a.annotations,encoding='utf-8-sig') as f:
        for r in csv.DictReader(f):
            end=0;seq=[]
            for n,d in zip(r['note_seq'].split(),r['note_dur'].split()):
                start=end;end+=float(d);seq.append((start,end,midi(n)))
            ann[r['name']]=seq
    t=m['load'](a.project); rows=[];points=[]
    for tr in (x for x in t['c'] if x['type']=='Track'):
        for parent in (x for x in tr['c'] if x['type']=='Clip'):
            owners={x['p'].get('id'):x for x in m['descendants'](parent,'Clip')};owners[parent['p']['id']]=parent
            for nt in (x for x in parent['c'] if x['type']=='Note'):
                n=nt['p'];o=owners.get(n.get('clipPartId'),parent)['p'];seq=ann.get(pathlib.Path(o.get('sourceFile','').replace('\\','/')).stem)
                if not seq or not n.get('sourcePitchMeasured'):continue
                owner=owners.get(n.get('clipPartId'),parent);clock=[(x['p']['targetSeconds'],x['p']['sourceSeconds']) for x in owner['c'] if x['type']=='SourceTimePoint'];clock.sort()
                def source(local):
                    z=n['startSeconds']-o['startSeconds']+local if owner is not parent else n['startSeconds']+local
                    if not clock:return o['sourceOffsetSeconds']+z
                    i=max(1,min(len(clock)-1,bisect.bisect_right([p[0] for p in clock],z)));x,y=clock[i-1];u,v=clock[i];return o['sourceOffsetSeconds']+y+(v-y)*(z-x)/(u-x)
                ps=[]
                for x in (x['p'] for x in nt['c'] if x['type']=='PitchPoint'):
                    local=x['timeSeconds']
                    if not x.get('voiced') or not 0<=local<=n['durationSeconds']:continue
                    s=source(local);ref=next((p for p in seq if p[0]<=s<p[1] and p[2] is not None),None)
                    p=dict(local=local,sourceSeconds=s,rawResidual=x['relativeCents'],slowResidual=x['withoutVibratoCents'],modulationResidual=x['relativeCents']-x['withoutVibratoCents'],annotation=ref[2] if ref else None,annotationErrorCents=(n['sourceMidiCenter']+x['relativeCents']/100-ref[2])*100 if ref else None)
                    ps.append(p);points.append((n.get('pronunciationKind')!='transition',p))
                if not ps:continue
                attack=[p for p in ps if p['local']<=min(.05,n['durationSeconds']*.3)];body=[p for p in ps if .2*n['durationSeconds']<=p['local']<=.8*n['durationSeconds']]
                med=lambda pp,key: statistics.median([p[key] for p in pp if p[key] is not None]) if any(p[key] is not None for p in pp) else None
                rows.append(dict(track=tr['p']['name'],id=n['id'],label=n['label'],kind=n.get('pronunciationKind'),time=parent['p']['startSeconds']+n['startSeconds'],center=n['sourceMidiCenter'],source=o['sourceFile'],sourceStart=n.get('nativeSourceStartSeconds'),sourceEnd=n.get('nativeSourceEndSeconds'),attackRaw=med(attack,'rawResidual'),attackSlow=med(attack,'slowResidual'),attackModulation=med(attack,'modulationResidual'),bodyRaw=med(body,'rawResidual'),bodyModulation=med(body,'modulationResidual'),bodyAnnotation=med(body,'annotation'),bodyRawAnnotationError=med(body,'annotationErrorCents'),centerAnnotationError=(n['sourceMidiCenter']-med(body,'annotation'))*100 if med(body,'annotation') is not None else None))
    ordinary=[r for r in rows if r['kind']!='transition'];vc=[r for r in rows if r['kind']=='transition'];op=[p for yes,p in points if yes];ap=[p for p in op if p['annotationErrorCents'] is not None]
    summary=dict(schema='hachi.pitch-drift.measurements.v1',project=a.project,ordinaryNotes=len(ordinary),transitionNotes=len(vc),ordinaryAttackRawAbsCents=quant([abs(r['attackRaw']) for r in ordinary if r['attackRaw'] is not None]),ordinaryAttackModulationAbsCents=quant([abs(r['attackModulation']) for r in ordinary if r['attackModulation'] is not None]),ordinaryBodyModulationAbsCents=quant([abs(r['bodyModulation']) for r in ordinary if r['bodyModulation'] is not None]),ordinarySourceCenterVsNoteSeqAbsCents=quant([abs(r['centerAnnotationError']) for r in ordinary if r['centerAnnotationError'] is not None]),ordinarySourceBodyVsNoteSeqAbsCents=quant([abs(r['bodyRawAnnotationError']) for r in ordinary if r['bodyRawAnnotationError'] is not None]),transitionSourceCenterVsNoteSeqAbsCents=quant([abs(r['centerAnnotationError']) for r in vc if r['centerAnnotationError'] is not None]),voicedPoints=len(op),voicedRawOver600=sum(abs(p['rawResidual'])>600 for p in op),voicedModulationOver600=sum(abs(p['modulationResidual'])>600 for p in op),voicedRawNearOctave=sum(abs(abs(p['rawResidual'])-1200)<150 for p in op),annotationComparedPoints=len(ap),rawVsAnnotationNearOctave=sum(abs(abs(p['annotationErrorCents'])-1200)<150 for p in ap),rows=rows)
    pathlib.Path(a.out).write_text(json.dumps(summary,indent=2,ensure_ascii=False),encoding='utf-8')
if __name__=='__main__':
    p=argparse.ArgumentParser();p.add_argument('project');p.add_argument('annotations');p.add_argument('out');main(p.parse_args())
