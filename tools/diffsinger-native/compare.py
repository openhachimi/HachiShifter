"""Compare native DiffSinger with the reference Python bridge, request by request.

usage: compare.py requests <banks folder> <new requests.json>
       compare.py reference <bridge.py> <packages> <requests.json> <new folder>
       compare.py diff <reference folder> <native folder> <requests.json>

The reference steps run in the packaged Python with the bridge's own packages.
The native folder comes from: "HachiShifter Next.exe" --ds-native requests.json
<pronunciation-data> <new folder>
"""
import copy, json, math, sys
from pathlib import Path


def requests(banks):
    custom = dict(backend='cpu', device=0, quality='custom', acoustic_steps=7, pitch_steps=5, variance_steps=9, depth=.35)
    standard = dict(backend='cpu', device=0, quality='standard')

    def notes(lyrics, start=.4, length=.45, base=60):
        result, at = [], start
        for i, item in enumerate(lyrics):
            item = dict(lyric=item) if isinstance(item, str) else dict(item)
            at += item.pop('gap', 0)
            d = item.pop('length', length)
            result.append(dict(dict(id=str(i), start=round(at, 4), duration=d, midi=base + [0, 2, 4, 5, 7][i % 5], context='c1', audible=True), **item))
            at += d
        return result

    rows = []

    def add(name, bank, operation, items, **extra):
        rows.append(dict(dict(name=name, operation=operation, voicebank=str(banks / bank), vocoders='', language='zh', speaker='', dictionary='',
                              inference=standard, duration=6.0, notes=copy.deepcopy(items)), **extra))

    song = notes(['音', '乐', dict(lyric='很', gap=.1), '好', '听'])
    for bank in 'ABC':
        add('inspect', bank, 'inspect', [])
        add('timing', bank, 'timing', song)
        add('render', bank, 'render', song)
        add('render-custom-steps', bank, 'render', song, inference=custom)
        add('render-again', bank, 'render', song)
    lyrics = [['银', '行', '行', '走'], ['长', '大', '长', '度'], ['lǜ', 'nü3', 'lve4', 'ni3', 'nu:4'], ['ni', '+', 'hao', '-', dict(lyric='AP', gap=.2), 'R'],
              ["xi'an", '+2'], ['hello', '+2', 'world'], ['en/hachimi', '+2', '+3'], ['shifter', 'strengths'], ['[zh/n zh/i]', '你[zh/h zh/ao]'],
              ['ｎｉ', '好', '\u3000ta'], ['一', '丁', '点', '儿', '重', '庆', '重', '要', '了', '解', '为', '了']]
    for i, item in enumerate(lyrics):
        add(f'phonemize-{i}', 'A', 'phonemize', notes(item, length=.3))
        add(f'timing-{i}', 'A', 'timing', notes(item, length=.3))
    add('timing-user-dictionary', 'A', 'timing', notes(['哈', 'abc', 'x']), dictionary='# 注释\n哈 = ha\nabc = ni hao\nen/x = [en/z]\nx = AP')
    add('phonemize-pronunciation', 'A', 'phonemize', notes([dict(lyric='哈', pronunciation='zhong guo'), '+2', dict(lyric='嗯', pronunciation='en')]))
    for i, item in enumerate([['不存在xyz123'], ['+', 'ni'], ['ni', '+3'], ['ni', '+2'], ['[zh/none]'], ['ni[zh/n'], ['㐀㐁'], ['12']]):
        add(f'error-{i}', 'A', 'timing', notes(item))
    overlap = notes(['ni', 'hao', 'ma'])
    overlap[1]['start'] -= .1
    add('error-overlap', 'A', 'render', overlap)
    muted = copy.deepcopy(overlap)
    for n in muted[:2]:
        n['audible'] = False
    muted[2]['start'] += .5
    add('overlap-outside-scope', 'A', 'render', muted)
    add('error-short', 'A', 'timing', notes(['zhuang'], length=.011))
    add('error-missing-pitch', 'B', 'pitch', song)
    add('error-variance-none', 'B', 'parameters', song)
    add('error-dictionary', 'A', 'phonemize', song, dictionary='哈 ha')
    add('error-steps', 'A', 'inspect', [], inference=dict(custom, pitch_steps=0))

    long = notes(['春', '眠', '不', '觉', '晓', '+', dict(lyric='处', gap=.6), '处', '闻', '啼', '鸟', 'hello', '+2'], length=.37)
    for speaker in ('', 'embeds/dark'):
        add('pitch', 'A', 'pitch', long, speaker=speaker)
        add('pitch-retake', 'A', 'pitch', [dict(n, pitch=[[-.05, n['midi'] - .3], [.1, n['midi'] + .4], [n['duration'], n['midi']]]) for n in long], retake_ids=['2', '8'], speaker=speaker)
        add('parameters', 'A', 'parameters', long, speaker=speaker)
        add('parameters-retake', 'A', 'parameters', long, retake_ids=['3'], speaker=speaker)
        frozen = copy.deepcopy(long)
        frozen[1]['parameters'] = dict(ENE=[[0, -20], [.2, -35], [.37, -200]], TENC=[[0, 3], [.3, -4]])
        add('parameters-retake-frozen', 'A', 'parameters', frozen, retake_ids=['1', '2'], speaker=speaker)
        add('render-frozen', 'A', 'render', frozen, speaker=speaker)
    curves = copy.deepcopy(long)
    curves[0]['expressions'] = {'DS:DYN': [[0, 0], [.2, -60], [.37, 30]], 'DS:GENC': [[0, -40], [.3, 60]], 'DS:VELC': [[0, 80], [.3, 150]]}
    curves[3]['expressions'] = {'DS:ENE': [[0, 30]], 'DS:BREC': [[0, -30], [.3, 20]], 'DS:TENC': [[0, 50]], 'DS:VOIC': [[0, 20], [.2, 100]], 'DS:SHFC': [[0, 300]]}
    curves[8]['expressions'] = {'DS:CLR:embeds/soft': [[0, 40]], 'DS:CLR:embeds/power': [[0, 0], [.3, 80]], 'DS:PEXP': [[0, 20], [.3, 90]]}
    curves[10]['pitch'] = [[0, 67], [.1, 67.6], [.2, 66.4], [.37, 67]]
    curves[9]['audible'] = False
    for bank in 'AC':
        add('render-expressions', bank, 'render', curves, inference=custom)
        add('pitch-expressions', bank, 'pitch', curves)
        moved = copy.deepcopy(curves)
        moved[10]['pitch'][1][1] = 68.5
        add('render-partial-change', bank, 'render', moved, inference=custom)
        add('render-undo', bank, 'render', curves, inference=custom)
        add('error-retake', bank, 'parameters', long, retake_ids=['999'])
    add('parameters', 'C', 'parameters', long)
    add('error-retake-unsupported', 'C', 'parameters', long, retake_ids=['3'])
    unsupported = copy.deepcopy(song)
    unsupported[0]['expressions'] = {'DS:GENC': [[0, 10]]}
    add('error-expression', 'B', 'render', unsupported)
    unsupported[0]['expressions'] = {'DS:GENC': [[0, 0]], 'DS:SHFC': [[0, -200], [.2, 500]]}
    add('neutral-expression', 'B', 'render', unsupported)
    add('single-frame-edge', 'A', 'render', notes(['a'], start=0., length=.03), duration=.1)
    # Manual boundaries use the context hash returned by a previous result.
    add('timing-manual', 'A', 'timing', copy.deepcopy(song), manual_from='timing')
    add('render-manual', 'A', 'render', copy.deepcopy(song), manual_from='timing')
    add('timing-stale', 'A', 'timing', [dict(n, timing=dict(context='old', tokens=['x'], starts=[None])) for n in song])
    return rows


def manual(request, result):
    """Move every editable boundary of the earlier result, some beyond their neighbours."""
    rows = [r for r in result['phonemes'] if r['id']]
    for k, note in enumerate(request['notes']):
        own = [r for r in rows if r['id'] == note['id']]
        note['timing'] = dict(context=own[0]['context'], tokens=own[0]['tokens'],
                              starts=[None if (i + k) % 3 == 0 else r['start'] - note['start'] + (-.02 if k % 2 else .7) for i, r in enumerate(own)])


def run_reference(script, packages, source, out):
    import importlib.util
    sys.path.insert(0, str(packages))
    spec = importlib.util.spec_from_file_location('bridge', script)
    bridge = importlib.util.module_from_spec(spec)
    sys.modules['bridge'] = bridge
    spec.loader.exec_module(bridge)
    import soundfile as sf
    out.mkdir()
    items = json.loads(source.read_text('utf-8'))
    runtime, done = bridge.runtime.Runtime(bridge.Bank), {}
    for i, request in enumerate(items):
        if request.get('manual_from'):
            manual(request, done[request['voicebank'], request['manual_from']])
        wav = (out / str(i)).with_suffix('.wav')
        try:
            bank, _ = runtime.prepare(request)
            result = bridge.execute(request, out / f'{i}.json', bank)
        except Exception as error:
            result = dict(ok=False, error=str(error))
        done.setdefault((request['voicebank'], request['name']), result)
        (out / f'{i}.json').write_text(json.dumps(result, ensure_ascii=False), 'utf-8')
        if wav.exists():
            sf.read(str(wav), dtype='float32')[0].tofile(str(wav.with_suffix('.f32')))
    source.write_text(json.dumps(items, ensure_ascii=False, indent=1), 'utf-8')  # manual timing resolved
    print('reference requests', len(items))


def run_diff(reference, native, source):
    import numpy as np
    items, failed, worst_value, worst_audio, spoken = json.loads(source.read_text('utf-8')), 0, 0., 0., 0
    ignored = {'runtime', 'disk_cache', 'request_id', 'sessions'}

    def walk(a, b, path):
        nonlocal worst
        if isinstance(a, dict) and isinstance(b, dict):
            for key in sorted((set(a) | set(b)) - ignored):
                if key not in a or key not in b:
                    yield f'{path}.{key} only in {"reference" if key in a else "native"}'
                else:
                    yield from walk(a[key], b[key], f'{path}.{key}')
        elif isinstance(a, list) and isinstance(b, list):
            if len(a) != len(b):
                yield f'{path} length {len(a)} / {len(b)}'
            else:
                for i, (x, y) in enumerate(zip(a, b)):
                    yield from walk(x, y, f'{path}[{i}]')
        elif isinstance(a, (int, float)) and isinstance(b, (int, float)) and not isinstance(a, bool) and not isinstance(b, bool):
            worst = max(worst, abs(a - b))
            if not math.isclose(a, b, rel_tol=2e-5, abs_tol=2e-4):
                yield f'{path} {a!r} / {b!r}'
        elif a != b:
            yield f'{path} {a!r} / {b!r}'

    for i, request in enumerate(items):
        worst = 0.
        a, b = (json.loads((f / f'{i}.json').read_text('utf-8-sig')) for f in (reference, native))
        problems = list(walk(a, b, '')) if a.get('ok') and b.get('ok') else []
        if bool(a.get('ok')) != bool(b.get('ok')):
            problems = [f'ok {a.get("ok")} / {b.get("ok")}: {a.get("error")} / {b.get("error")}']
        elif not a.get('ok') and a.get('error') != b.get('error'):
            problems = [f'error {a.get("error")!r} / {b.get("error")!r}']
        note = ''
        x, y = (np.fromfile(f / f'{i}.f32', '<f4') if (f / f'{i}.f32').exists() else None for f in (reference, native))
        if (x is None) != (y is None):
            problems.append('audio missing on one side')
        elif x is not None:
            if len(x) != len(y):
                problems.append(f'audio length {len(x)} / {len(y)}')
            else:
                delta, peak = float(np.abs(x - y).max()), float(np.abs(x).max())
                note, spoken, worst_audio = f' audio peak={peak:.4f} diff={delta:.2e}', spoken + 1, max(worst_audio, delta)
                if delta > 1e-3 * max(peak, .01) or peak < 1e-4:
                    problems.append(f'audio differs or silent: {note}')
        worst_value = max(worst_value, worst)
        failed += bool(problems)
        print(f'{"FAIL" if problems else "ok  "} {i:3} {Path(request["voicebank"]).name} {request["name"]:26} {"" if a.get("ok") else "(refused) "}values={worst:.2e}{note}')
        for p in problems[:6]:
            print('       ', p[:300])
    print(f'requests={len(items)} failed={failed} audio={spoken} worst_value={worst_value:.2e} worst_audio={worst_audio:.2e}')
    return failed


if __name__ == '__main__':
    mode, args = sys.argv[1], list(map(Path, sys.argv[2:]))
    if mode == 'requests':
        args[1].write_text(json.dumps(requests(args[0].resolve()), ensure_ascii=False, indent=1), 'utf-8')
    elif mode == 'reference':
        run_reference(*args)
    elif mode == 'diff':
        sys.exit(bool(run_diff(*args)))
    else:
        sys.exit(__doc__)
