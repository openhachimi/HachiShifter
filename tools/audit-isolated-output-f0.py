#!/usr/bin/env python3
"""Cross-check FCPE on an isolated --render-native-seam PCM export (NumPy only).

The second estimator uses no score or target-pitch prior. Overlap windows are
reported separately, not discarded to make a grade look better. Neither an
estimator disagreement nor an octave jump alone establishes a renderer fault.
"""
import argparse
from bisect import bisect_left
import hashlib
import json
import math
import wave
from collections import defaultdict
from pathlib import Path

import numpy as np


def load_pcm(path):
    with wave.open(str(path), 'rb') as stream:
        rate = stream.getframerate()
        channels = stream.getnchannels()
        width = stream.getsampwidth()
        data = stream.readframes(stream.getnframes())
    if width == 3:
        v = np.frombuffer(data, np.uint8).reshape(-1, 3).astype(np.int32)
        p = v[:, 0] | (v[:, 1] << 8) | (v[:, 2] << 16)
        p = (p ^ 0x800000) - 0x800000
    elif width in (2, 4):
        p = np.frombuffer(data, dtype=f'<i{width}')
    else:
        raise ValueError(f'Unsupported PCM sample width: {width}')
    return rate, p.reshape(-1, channels).mean(axis=1) / (1 << (8 * width - 1))


def estimate_period(rate, pcm, at):
    """48-ms normalized difference/periodicity on raw PCM, 65–1250 Hz.

    Use the earliest peak within 90% of the best peak to avoid mistaking
    repeated copies of a shorter period for a lower fundamental. This can
    still prefer a strong harmonic or miss fast-moving/multi-source frames.
    """
    centre = round(at * rate)
    half = round(.024 * rate)
    if centre < half or centre + half > len(pcm):
        return None, None, None
    x = pcm[centre - half:centre + half].copy()
    rms = float(np.sqrt(np.mean(x*x)))
    level = 20 * math.log10(max(rms, 1.e-12))
    x -= x.mean()
    if level < -55 or not np.any(x):
        return None, None, level
    size = 1 << (2*len(x)-1).bit_length()
    fft = np.fft.rfft(x, size)
    corr = np.fft.irfft(fft * fft.conj(), size)
    high = min(len(x) - 2, int(rate / 65))
    lo = max(2, int(rate / 1250))
    if high <= lo:
        return None, None, level
    lags = np.arange(high + 2)
    energy = np.r_[0., np.cumsum(x*x)]
    denom = energy[len(x)-lags] + energy[-1] - energy[lags]
    nsdf = 2 * corr[:high+2] / np.maximum(denom, 1.e-16)
    peaks = [i for i in range(lo, high+1) if nsdf[i] >= nsdf[i-1] and nsdf[i] > nsdf[i+1]]
    if not peaks:
        return None, None, level
    best = max(nsdf[i] for i in peaks)
    if best < .65:
        return None, float(best), level
    i = next(i for i in peaks if nsdf[i] >= max(.65, .9 * best))
    curve = nsdf[i-1] - 2*nsdf[i] + nsdf[i+1]
    delta = .5 * (nsdf[i-1] - nsdf[i+1]) / curve if abs(curve) > 1.e-10 else 0.
    return 69 + 12 * math.log2(rate / ((i + delta) * 440)), float(nsdf[i]), level


def stats(values):
    if not values:
        return {'n': 0}
    x = np.asarray(values)
    return {'n': len(x), 'median': float(np.median(x)),
            'absMedian': float(np.median(abs(x))), 'absP95': float(np.percentile(abs(x), 95)),
            'absMax': float(np.max(abs(x)))}


def summarize(frames):
    fcpe = [100 * (f['fcpe'] - f['scoreMidi']) for f in frames if f['fcpe'] is not None]
    period = [100 * (f['periodMidi'] - f['scoreMidi']) for f in frames if f['periodMidi'] is not None]
    pairs = [f for f in frames if f['fcpe'] is not None and f['periodMidi'] is not None]
    difference = [100 * (f['fcpe'] - f['periodMidi']) for f in pairs]
    same = [f for f, d in zip(pairs, difference) if abs(d) <= 50]
    cents = lambda f: 100 * (f['fcpe'] - f['scoreMidi'])
    # Count independent agreement with a non-zero sustained excursion, too.
    matched_source = [f for f in same if f['sourceMidi'] is not None]
    expression = None
    if len(matched_source) >= 8:
        source = np.asarray([f['sourceMidi'] for f in matched_source]) * 100
        heard = np.asarray([f['fcpe'] for f in matched_source]) * 100
        src_std, out_std = float(source.std()), float(heard.std())
        if src_std > .1 and out_std > .1:
            expression = {'frames': len(heard), 'sourceStdCents': src_std,
                          'outputStdCents': out_std, 'corr': float(np.corrcoef(source, heard)[0, 1])}
    request_deltas = {
        name: stats([100 * (f[estimator] - f['preparedTargetMidi']) for f in same
                     if f.get('preparedTargetMidi') is not None])
        for name, estimator in (('agreedFcpeVsPreparedCents', 'fcpe'), ('agreedPeriodVsPreparedCents', 'periodMidi'))
    }
    # Keep raw estimates for forensics, but expose whether the reported error
    # survives a confidence check. Missing evidence must not read as 0 cents.
    strong_fcpe = [100 * (f['fcpe'] - f['scoreMidi']) for f in frames
                   if f['fcpe'] is not None and f['confidence'] >= .65]
    return {'frames': len(frames), 'fcpeVsScoreCents': stats(fcpe), 'periodVsScoreCents': stats(period),
            'fcpeConfidenceFloor': .65, 'confidentFcpeVsScoreCents': stats(strong_fcpe),
            'lowConfidenceFcpeFrames': len(fcpe) - len(strong_fcpe),
            **request_deltas,
            'fcpeVsPeriodCents': stats(difference), 'agreeWithin50Cents': len(same),
            'agreedVsScoreCents': stats([cents(f) for f in same]),
            'sourceAndOutputExpression': expression}


def prepared_lookup(samples, at):
    """Linear interpolation only within a witnessed voiced 5-ms frame pair."""
    times, pitches = samples
    i = bisect_left(times, at)
    if i < len(times) and abs(times[i] - at) < 1.e-7:
        return pitches[i]
    if not 0 < i < len(times) or pitches[i-1] is None or pitches[i] is None:
        return None
    span = times[i] - times[i-1]
    if span <= 0 or span > .005001:
        return None
    return pitches[i-1] + (pitches[i] - pitches[i-1]) * (at - times[i-1]) / span


def measure(scope_dir, prepared_files=()):
    scope = json.loads((scope_dir / 'scope.json').read_text(encoding='utf-8-sig'))
    fcpe = json.loads((scope_dir / 'fcpe.json').read_text(encoding='utf-8-sig'))
    wav = scope_dir / 'render.wav'
    sha = hashlib.sha256(wav.read_bytes()).hexdigest()
    if sha.lower() != fcpe['sha256'].lower():
        raise ValueError('FCPE sidecar does not match render PCM')
    rate, pcm = load_pcm(wav)
    target = scope['finalTargetFrames']
    if len({f['track'] for f in target}) != 1:
        raise ValueError('Only single-track scope reports may be measured')
    notes = defaultdict(list)
    for f in target:
        notes[f['note']].append(f)
    prepared = {}
    for path in prepared_files:
        report = json.loads(path.read_text(encoding='utf-8-sig'))
        note_id = report['noteId']
        if report.get('schema') != 'hachi.prepared-owner-pitch.v1' or note_id not in notes or note_id in prepared:
            raise ValueError(f'Wrong, unknown or duplicate prepared note identity: {path}')
        if notes[note_id][0]['label'] != report['label']:
            raise ValueError(f'Prepared note label mismatch: {path}')
        by_time = {s['t']: s['targetMidi'] if s['voiced'] else None for s in report['samples']}
        times = sorted(by_time)
        if not times or times[-1] < notes[note_id][0]['time'] or times[0] > notes[note_id][-1]['time']:
            raise ValueError(f'Prepared request does not cover the scoped note: {path}')
        prepared[note_id] = (times, [by_time[t] for t in times])
    start = scope['rangeFrom']
    # Scope frames are on a 5-ms grid. Match at that grid's phase, not at WAV
    # absolute sample zero. Keep borderline overlaps in the separate seam bin.
    grid = defaultdict(list)
    for f in target:
        grid[round((f['time'] - start) / .005)].append(f)
    windows = [(h['from'], h['to']) for g in scope['routes'] for h in g['handovers']]
    by_note = defaultdict(list)
    for f in fcpe['frames']:
        t = f['time'] + start
        owner = grid.get(round(f['time'] / .005), [])
        if len(owner) != 1:
            continue
        ref = owner[0]
        sequence = notes[ref['note']]
        first, end = sequence[0]['time'], sequence[-1]['time'] + .005
        fully_scoped = first > start + .005 and end < scope['rangeTo'] - .005
        nominal_body = fully_scoped and first + .2*(end-first) <= t < first + .8*(end-first)
        in_handover = any(a <= t < b for a, b in windows)
        near_handover = any(a-.024 <= t < b+.024 for a, b in windows)
        pitch, strength, level = estimate_period(rate, pcm, f['time'])
        requested = prepared_lookup(prepared[ref['note']], t) if ref['note'] in prepared else None
        by_note[ref['note']].append({'t': t, 'scoreMidi': ref['scoreMidi'], 'body': nominal_body,
            'inHandover': in_handover, 'analysisTouchesHandover': near_handover,
            'sourceMidi': ref['sourceMidi'] if ref.get('sourceVoiced') else None,
            'preBudgetTargetMidi': ref['finalTargetMidi'], 'preparedTargetMidi': requested,
            'fcpe': f['midi'] if f['voiced'] else None, 'confidence': f['confidence'],
            'periodMidi': pitch, 'periodStrength': strength, 'rmsDbfs': level})
    results = []
    for note_id, frames in sorted(by_note.items(), key=lambda pair: pair[1][0]['t']):
        n = notes[note_id][0]
        results.append({'noteId': note_id, 'label': n['label'], 'scoreMidi': n['scoreMidi'],
                        'firstScopedFrame': n['time'], 'all': summarize(frames),
                        'bodyOutsideHandover': summarize([f for f in frames if f['body'] and not f['analysisTouchesHandover']]),
                        'handover': summarize([f for f in frames if f['inHandover']]), 'frames': frames})
    return {'schema': 'hachi.isolated-render-output-audit.v1', 'renderSHA256': sha,
            'projectSHA256': scope['sourceProjectSHA256'], 'rangeFrom': start, 'rangeTo': scope['rangeTo'],
            'trackId': target[0]['track'], 'fcpeInference': fcpe['inference'], 'notes': results}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('scope_dir', type=Path, nargs='?')
    parser.add_argument('output', type=Path, nargs='?')
    parser.add_argument('--prepared', action='append', default=[], type=Path,
                        help='Optional per-note --audit-native-prepared-pitch sidecar, from the same scoped render/settings')
    parser.add_argument('--self-test', action='store_true')
    args = parser.parse_args()
    if args.self_test:
        rate = 48000
        ts = np.arange(rate // 4) / rate
        for fundamental in (120., 380., 780.):
            angle = 2 * np.pi * fundamental * ts
            # The second harmonic can dominate; the waveform still repeats at f0.
            signal = .12 * np.sin(angle) + .24 * np.cos(2*angle) + .08 * np.sin(3*angle)
            midi, strength, _ = estimate_period(rate, signal, .125)
            expected = 69 + 12 * math.log2(fundamental / 440)
            if midi is None or abs(midi - expected) > .05 or strength < .95:
                raise AssertionError(f'{fundamental} Hz was estimated as MIDI {midi}')
        if estimate_period(rate, np.zeros_like(ts), .125)[0] is not None:
            raise AssertionError('Silence was classified as periodic')
        samples = ([1., 1.005, 1.010, 1.020], [60., 61., None, 63.])
        if (abs(prepared_lookup(samples, 1.0025) - 60.5) > 1.e-8
                or prepared_lookup(samples, 1.0075) is not None
                or prepared_lookup(samples, .999) is not None
                or prepared_lookup(([1., 1.020], [60., 61.]), 1.010) is not None):
            raise AssertionError('Prepared pitch interpolation crossed a gap or extended the owner')
        base = {'scoreMidi': 64., 'periodMidi': None, 'sourceMidi': None}
        uncertain = {**base, 'fcpe': 77., 'confidence': .07}
        trusted = {**base, 'fcpe': 64.2, 'confidence': .92}
        low = summarize([uncertain])
        mixed = summarize([uncertain, trusted])
        if (low['confidentFcpeVsScoreCents'] != {'n': 0}
                or mixed['lowConfidenceFcpeFrames'] != 1
                or mixed['fcpeVsScoreCents']['n'] != 2
                or mixed['confidentFcpeVsScoreCents']['n'] != 1
                or not math.isclose(mixed['confidentFcpeVsScoreCents']['median'], 20.)):
            raise AssertionError('FCPE confidence summary lost or misclassified evidence')
        print('Periodicity, prepared-request interpolation and confidence self-tests PASS')
        return
    if args.scope_dir is None or args.output is None:
        parser.error('scope_dir and output must both be supplied')
    result = measure(args.scope_dir, args.prepared)
    args.output.write_text(json.dumps(result, indent=2, ensure_ascii=False, allow_nan=False), encoding='utf-8')
    for note in result['notes']:
        body = note['bodyOutsideHandover']
        med = body['confidentFcpeVsScoreCents'].get('absMedian')
        lag = body['periodVsScoreCents'].get('absMedian')
        fcpe_display = 'unmeasured' if med is None else f'{med:.1f}c'
        period_display = 'unmeasured' if lag is None else f'{lag:.1f}c'
        print(f"{note['firstScopedFrame']:.3f} {note['label']}: body abs median confident FCPE={fcpe_display} period={period_display}; low-confidence FCPE frames={body['lowConfidenceFcpeFrames']}; raw agreement={body['agreeWithin50Cents']}/{body['frames']}")


if __name__ == '__main__':
    main()
