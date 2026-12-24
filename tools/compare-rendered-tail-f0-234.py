"""Read-only F0 comparison of two renders at ordinary-note tails.

Autocorrelation on a short window, reported per 10 ms frame. This is a coarse
check of the RENDERED pitch, not a listening or articulation acceptance test.
"""
import argparse
import json
import math
import struct
import sys


def read_wav_mono(path):
    with open(path, 'rb') as handle:
        data = handle.read()
    if data[:4] != b'RIFF' or data[8:12] != b'WAVE':
        raise SystemExit('not a RIFF/WAVE file: ' + path)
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
        step, unpack, scale = 2 * channels, '<h', 32768.0
    elif bits == 24:
        step, scale = 3 * channels, 8388608.0
        unpack = None
    elif bits == 32 and fmt[3] == 3:  # IEEE float (WAVE_FORMAT_IEEE_FLOAT)
        step, unpack, scale = 4 * channels, '<f', 1.0
    else:
        raise SystemExit('unsupported sample format bits=%d' % bits)
    total = len(payload) // step
    samples = [0.0] * total
    for i in range(total):
        if unpack is None:
            offset = i * step
            raw = (payload[offset] | (payload[offset + 1] << 8) | (payload[offset + 2] << 16))
            if raw >= 0x800000:
                raw -= 0x1000000
            value = float(raw)
        else:
            value = struct.unpack_from(unpack, payload, i * step)[0]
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
    energy = sum(v * v for v in centred)
    if energy <= 1e-9:
        return None
    min_lag = max(2, int(rate / high))
    max_lag = min(len(centred) - 2, int(rate / low))
    best_lag, best = 0, -1.0
    for lag in range(min_lag, max_lag + 1):
        acc = 0.0
        for i in range(len(centred) - lag):
            acc += centred[i] * centred[i + lag]
        acc /= (len(centred) - lag)
        if acc > best:
            best, best_lag = acc, lag
    if best_lag <= 0 or best <= 0:
        return None
    return rate / best_lag


def midi_of(hz):
    return 69.0 + 12.0 * math.log2(hz / 440.0) if hz and hz > 0 else None


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('baseline')
    parser.add_argument('compared')
    parser.add_argument('output')
    parser.add_argument('--region', action='append', default=[],
                        help='name:start:end in absolute seconds')
    args = parser.parse_args()
    a, rate_a = read_wav_mono(args.baseline)
    b, rate_b = read_wav_mono(args.compared)
    if rate_a != rate_b or len(a) != len(b):
        raise SystemExit('renders differ in rate or length; not comparable')
    rows = []
    for spec in args.region:
        name, start, end = spec.split(':')
        start, end = float(start), float(end)
        worst, total, frames = 0.0, 0.0, 0
        step = 0.010
        t = start
        while t + 0.040 <= end + 1e-9:
            fa = midi_of(f0_at(a, rate_a, t))
            fb = midi_of(f0_at(b, rate_b, t))
            if fa is not None and fb is not None:
                delta = abs(fa - fb) * 100.0
                worst = max(worst, delta)
                total += delta
                frames += 1
            t += step
        rows.append(dict(name=name, start=start, end=end, frames=frames,
                         meanAbsDeltaCents=(total / frames) if frames else None,
                         maxAbsDeltaCents=worst))
    result = dict(schema='hachi.rendered-tail-f0.v1', baseline=args.baseline,
                  compared=args.compared, sampleRate=rate_a, regions=rows,
                  note='Autocorrelation F0 difference only; not a listening acceptance test.')
    with open(args.output, 'w', encoding='utf-8') as handle:
        json.dump(result, handle, indent=2)
    for row in rows:
        print('%-10s frames=%4d mean=%8.2fc max=%9.2fc' % (
            row['name'], row['frames'],
            row['meanAbsDeltaCents'] or 0.0, row['maxAbsDeltaCents']))
    return 0


if __name__ == '__main__':
    sys.exit(main())
