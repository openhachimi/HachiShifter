"""Read-only pitch diagnostics for JUCE ValueTree HJPX; never writes inputs."""
import argparse, struct, json, pathlib, statistics, math

class Reader:
    def __init__(self, data): self.data=data; self.pos=0
    def take(self,n):
        b=self.data[self.pos:self.pos+n]; self.pos+=n
        if len(b)!=n: raise ValueError('truncated project')
        return b
    def ci(self):
        n=self.take(1)[0]; v=int.from_bytes(self.take(n&127),'little'); return -v if n&128 else v
    def text(self):
        end=self.data.index(b'\0',self.pos); b=self.data[self.pos:end]; self.pos=end+1; return b.decode('utf-8')
    def var(self):
        n=self.ci()
        if not n:return None
        end=self.pos+n; kind=self.take(1)[0]
        if kind==1:v=struct.unpack('<i',self.take(4))[0]
        elif kind in (2,3):v=kind==2
        elif kind==4:v=struct.unpack('<d',self.take(8))[0]
        elif kind==5:v=self.take(n-1).rstrip(b'\0').decode('utf-8')
        elif kind==6:v=struct.unpack('<q',self.take(8))[0]
        elif kind==7:v=[self.var() for _ in range(self.ci())]
        elif kind==8:v=self.take(n-1)
        else:v=None
        self.pos=end;return v
    def tree(self):
        typ=self.text(); props={}
        for _ in range(self.ci()):
            key=self.text(); props[key]=self.var()
        children=[self.tree() for _ in range(self.ci())]
        return {'type':typ,'p':props,'c':children}

def load(path):
    r=Reader(pathlib.Path(path).read_bytes()); t=r.tree()
    if r.pos!=len(r.data): raise ValueError(('trailing bytes',r.pos,len(r.data)))
    return t

def outline(t, depth=0):
    if depth>3:return
    p={k:(f'<bytes:{len(v)}>' if isinstance(v,bytes) else v) for k,v in t['p'].items()}
    print(' '*depth,t['type'],json.dumps(p,ensure_ascii=False)[:7000])
    seen=set()
    for c in t['c']:
        if c['type'] not in seen: outline(c,depth+1);seen.add(c['type'])

def descendants(t, kind):
    for c in t['c']:
        if c['type']==kind:yield c
        yield from descendants(c,kind)

def stats(values):
    v=sorted(values)
    return None if not v else dict(count=len(v),median=statistics.median(v),p95=v[int((len(v)-1)*.95)],maximum=v[-1])

def report(t):
    rows=[]
    for track in (x for x in t['c'] if x['type']=='Track'):
        for parent in (x for x in track['c'] if x['type']=='Clip'):
            owners={x['p'].get('id'):x for x in descendants(parent,'Clip')}
            owners[parent['p']['id']]=parent
            for note in (x for x in parent['c'] if x['type']=='Note'):
                n=note['p']; owner=owners.get(n.get('clipPartId'),parent);o=owner['p']
                if not n.get('sourcePitchMeasured') or not o.get('sourceFile'):continue
                contour=[x['p'] for x in note['c'] if x['type']=='PitchPoint']
                nominal=[x['relativeCents'] for x in contour if x.get('voiced') and 0<=x['timeSeconds']<=n['durationSeconds']]
                inner=[x['relativeCents'] for x in contour if x.get('voiced') and n['durationSeconds']*.2<=x['timeSeconds']<=n['durationSeconds']*.8]
                rawnode=next((x for x in owner['c'] if x['type']=='NativeSourcePitchReference'),None)
                raw=[]
                if rawnode:
                    b=rawnode['p']['data']; count=struct.unpack_from('<i',b)[0];raw=[struct.unpack_from('<dff?',b,4+17*i) for i in range(count)]
                rawbody=[x[1] for x in raw if x[3] and n.get('nativeSourceStartSeconds',0)<=x[0]<=n.get('nativeSourceEndSeconds',0)]
                rows.append(dict(track=track['p']['name'],id=n['id'],label=n['label'],kind=n.get('pronunciationKind'),time=parent['p']['startSeconds']+n['startSeconds'],duration=n['durationSeconds'],score=n['midiNote'],center=n['sourceMidiCenter'],source=o['sourceFile'],sourceStart=n.get('nativeSourceStartSeconds'),sourceEnd=n.get('nativeSourceEndSeconds'),sourceTrend=n.get('nativeSourceTrendTranspose',False),voiced=len(nominal),medianResidualCents=statistics.median(nominal) if nominal else None,innerMedianResidualCents=statistics.median(inner) if inner else None,rawRegionMedian=statistics.median(rawbody) if rawbody else None,rawPitchMinimum=min(rawbody) if rawbody else None,rawPitchMaximum=max(rawbody) if rawbody else None,attackMedianResidualCents=statistics.median([x['relativeCents'] for x in contour if x.get('voiced') and 0<=x['timeSeconds']<=min(.05,n['durationSeconds']*.3)]) if any(x.get('voiced') and 0<=x['timeSeconds']<=min(.05,n['durationSeconds']*.3) for x in contour) else None,peakResidualAbsCents=max([abs(x) for x in nominal],default=0),voicedOver600=sum(abs(x)>600 for x in nominal),voicedOver100=sum(abs(x)>100 for x in nominal),voicedNearOctave=sum(abs(abs(x)-1200)<150 for x in nominal)))
    ordinary=[r for r in rows if r['kind']!='transition' and r['innerMedianResidualCents'] is not None]
    return dict(schema='hachi.readonly.pitch-centering.v1',notes=rows,ordinaryStableResidualAbsCents=stats([abs(r['innerMedianResidualCents']) for r in ordinary]),ordinaryOver100Cents=sum(abs(r['innerMedianResidualCents'])>100 for r in ordinary),ordinaryOver600Cents=sum(abs(r['innerMedianResidualCents'])>600 for r in ordinary),ordinaryNearOctave=sum(abs(abs(r['innerMedianResidualCents'])-1200)<150 for r in ordinary),worst=sorted(ordinary,key=lambda r:abs(r['innerMedianResidualCents']),reverse=True)[:30])

if __name__=='__main__':
    ap=argparse.ArgumentParser();ap.add_argument('project');ap.add_argument('--out');a=ap.parse_args();t=load(a.project)
    if a.out:pathlib.Path(a.out).write_text(json.dumps(report(t),ensure_ascii=False,indent=2),encoding='utf-8')
    else:outline(t)
