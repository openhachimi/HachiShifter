"""Read-only: compare RENDERED tails against the ordinary note's own score pitch.

Score-anchored (absolute cents error), not merely old-versus-new. Coarse
autocorrelation F0; not a listening or articulation acceptance test.
"""
import argparse
import importlib.util
import json
import math
import struct
from pathlib import Path


def load_reader():
    spec = importlib.util.spec_from_file_location(
        'hjpx_reader', Path(__file__).with_name('diagnose-native-pitch-217.py'))
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def read_wav_mono(path):
    with open(path, 'rb') as handle:
        data = handle.read()
    if data[:4] != b'RIFF' or data[8:12] != b'WAVE':
        raise SystemExit('not a RIFF/WAVE file: ' + str(path))
    pos, fmt, payload = 12, None, None
    while pos + 8 <= len(data):
        cid = data[pos:pos + 4]
        size = struct.unpack('<I', data[pos + 4:pos + 8])[0]
        body = data[pos + 8:pos + 8 + size]
        if cid == b'fmt ':
            fmt = struct.unpack('<HHIIHH', body[:16])
        elif cid == b'data':
            payload = body
        pos += 8 + size + (size & 1)
    if fmt is None or payload is None:
        raise SystemExit('missing fmt/data chunk')
    channels, rate, bits = fmt[1], fmt[2], fmt[5]
    if bits == 16:
        step, scale, mode = 2 * channels, 32768.0, 'i16'
    elif bits == 24:
        step, scale, mode = 3 * channels, 8388608.0, 'i24'
    elif bits == 32 and fmt[3] == 3:
        step, scale, mode = 4 * channels, 1.0, 'f32'
    else:
        raise SystemExit('unsupported sample format bits=%d' % bits)
    total = len(payload) // step
    samples = [0.0] * total
    for i in range(total):
        offset = i * step
        if mode == 'i16':
            value = struct.unpack_from('<h', payload, offset)[0]
        elif mode == 'i24':
            raw = payload[offset] | (payload[offset + 1] << 8) | (payload[offset + 2] << 16)
            value = float(raw - 0x1000000 if raw >= 0x800000 else raw)
        else:
            value = struct.unpack_from('<f', payload, offset)[0]
        samples[i] = value / scale
    return samples, rate


def f0_at(samples, rate, seconds, span=0.040, low=60.0, high=1000.0):
    start = int(round(seconds * rate))
    count = int(round(span * rate))
    if start < 0 or count < 64 or start + count > len(samples):
        return None
    window = samples[start:start + count]
    mean = sum(window) / len(window)
    centred = [v - mean for v in window]
    if sum(v * v for v in centred) <= 1e-9:
        return None
    best_lag, best = 0, -1.0
    for lag in range(max(2, int(rate / high)), min(len(centred) - 2, int(rate / low)) + 1):
        acc = 0.0
        for i in range(len(centred) - lag):
            acc += centred[i] * centred[i + lag]
        acc /= (len(centred) - lag)
        if acc > best:
            best, best_lag = acc, lag
    return rate / best_lag if best > 0 and best_lag > 0 else None


def midi_of(hz):
    return 69.0 + 12.0 * math.log2(hz / 440.0) if hz else None


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('project')
    parser.add_argument('before_wav')
    parser.add_argument('after_wav')
    parser.add_argument('output')
    parser.add_argument('--note', action='append', required=True,
                        help='noteId:tail_start:tail_end in absolute seconds')
    args = parser.parse_args()

    tree = load_reader().load(args.project)
    score, origin = {}, {}
    for track in (t for t in tree['c'] if t['type'] == 'Track'):
        for clip in (c for c in track['c'] if c['type'] == 'Clip'):
            for note in (n for n in clip['c'] if n['type'] == 'Note'):
                score[note['p']['id']] = (note['p'].get('label'), note['p'].get('midiNote'))
                origin[note['p']['id']] = clip['p'].get('startSeconds', 0.0)

    before, rate_b = read_wav_mono(args.before_wav)
    after, rate_a = read_wav_mono(args.after_wav)
    if rate_a != rate_b or len(before) != len(after):
        raise SystemExit('renders differ in rate or length; not comparable')

    rows = []
    for spec in args.note:
        note_id, start, end = spec.split(':')
        start, end = float(start), float(end)
        target = score.get(note_id, (None, None))[1]
        row = dict(noteId=note_id, label=score.get(note_id, (None, None))[0],
                   scoreMidi=target, start=start, end=end, frames=0,
                   beforeMeanAbsCents=None, afterMeanAbsCents=None,
                   beforeMaxAbsCents=None, afterMaxAbsCents=None)
        tb = ta = 0.0
        wb = wa = 0.0
        frames = 0
        time = start
        while time + 0.040 <= end + 1e-9:
            mb = midi_of(f0_at(before, rate_b, time))
            ma = midi_of(f0_at(after, rate_a, time))
            if mb is not None and ma is not None and target is not None:
                db = abs(mb - target) * 100.0
                da = abs(ma - target) * 100.0
                tb += db
                ta += da
                wb = max(wb, db)
                wa = max(wa, da)
                frames += 1
            time += 0.010
        if frames:
            row.update(frames=frames, beforeMeanAbsCents=tb / frames,
                       afterMeanAbsCents=ta / frames,
                       beforeMaxAbsCents=wb, afterMaxAbsCents=wa)
        rows.append(row)

    result = dict(schema='hachi.rendered-tail-vs-score.v1', project=args.project,
                  before=args.before_wav, after=args.after_wav, sampleRate=rate_a,
                  notes=rows,
                  note='Score-anchored autocorrelation F0 error only; '
                       'not a listening or articulation acceptance test.')
    with open(args.output, 'w', encoding='utf-8') as handle:
        json.dump(result, handle, indent=2)
    for row in rows:
        if not row['frames']:
            print('%-10s no measurable frames' % row['label'])
            continue
        print('%-6s score=%-5s frames=%3d  before mean %7.1fc max %7.1fc -> after mean %6.1fc max %6.1fc'
              % (row['label'], row['scoreMidi'], row['frames'],
                 row['beforeMeanAbsCents'], row['beforeMaxAbsCents'],
                 row['afterMeanAbsCents'], row['afterMaxAbsCents']))
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
