"""Synthetic note and evidence checks only. No project, model, or audio I/O."""
from pathlib import Path
import json
import runpy
import subprocess
import sys
import tempfile

module = Path(__file__).parent / 'hamood_audio/arrange_continuous_harmony.py'
arrange = runpy.run_path(str(module))['arrange']
support = dict(quantile=.85, occupancy=.8, mean=.6, chord=.9, support=.9)
notes = [dict(id=str(i), midi=60, start_seconds=3+i*.25, duration_seconds=.25,
              evidence={'55':support, '64':support} if i!=1 else {},
              contour=[dict(time_seconds=.12, rendered_target_cents=95)]) for i in range(3)]
before = json.dumps(notes)
result = arrange(notes[::-1])
assert not result['exact_original_restoration'] and json.dumps(notes)==before
for kind, expected in [('main',55), ('upper',64)]:
    rows = result['voices'][kind]
    assert [r['source_note_id'] for r in rows] == ['0','1','2']
    assert [r['target_midi'] for r in rows] == [expected]*3
    assert [r['provenance'] for r in rows] == ['audio_supported_arrangement','composed_connection','audio_supported_arrangement']
    for row in rows:
        curve = row['pitch_curve']
        assert curve[0]['time_seconds']==0 and curve[-1]['time_seconds']==.25
        assert all(a['time_seconds']<b['time_seconds'] for a,b in zip(curve,curve[1:]))
        assert all(abs(p['midi']-expected)<.226 for p in curve)
assert not arrange([notes[1]])['voices']['upper']
for invalid in ([], [notes[0]]*2, [dict(notes[0],duration_seconds=0)], [dict(notes[0],midi=float('nan'))]):
    try: arrange(invalid)
    except ValueError: continue
    raise AssertionError('Invalid input was accepted')
with tempfile.TemporaryDirectory() as temp:
    source, target = Path(temp)/'notes.json',Path(temp)/'result.json'
    source.write_text(json.dumps({'notes':notes}),encoding='utf8')
    cmd=[sys.executable,'-B',str(module),'--input',str(source),'--output',str(target)]
    subprocess.run(cmd,check=True)
    assert json.loads(target.read_text('utf8'))==result
    target.write_text('preserve',encoding='utf8')
    assert subprocess.run(cmd,stderr=subprocess.DEVNULL).returncode and target.read_text('utf8')=='preserve'
print('Offline arrangement, provenance, local clocks and overwrite refusal passed')
