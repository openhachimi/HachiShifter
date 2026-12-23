"""Offline two-voice planning from explicit note-local evidence, without model or editor access."""
import argparse
import json
import math
from pathlib import Path


CONSONANCE = (0., -1.45, -.65, .48, .48, .32, -1.3, .32, .32, .32, -.45, -1.45)


def number(value, low, high):
    if type(value) not in (int, float) or not low <= value <= high or not math.isfinite(value):
        raise ValueError(f'Expected finite value in {low}..{high}')
    return value


def evidence(note, pitch, field):
    return number(note.get('evidence', {}).get(str(pitch), {}).get(field, 0.), 0., 1.)


def emission(n, q, lower):
    b = evidence(n, q, 'quantile')
    occupancy = evidence(n, q, 'occupancy')
    score = 3 * min(1., max(0., (b - .115) / .5)) + .65 * min(occupancy, .8)
    below = max(evidence(n, q - 12, 'quantile'), evidence(n, q - 19, 'quantile'))
    if below > .3 and below > b * .85:
        score -= .45
    score += CONSONANCE[abs(q - round(n['midi'])) % 12]
    score += .4 * evidence(n, q, 'chord') + .35 * evidence(n, q, 'support')
    ratio = (evidence(n, q, 'mean') + .03) / (evidence(n, q, 'lead') + .03)
    score -= .25 * max(0., 1. - ratio)
    if lower is None:
        score -= .018 * abs(q - 53)
    else:
        interval = (q - lower) % 12
        score -= .6 if interval == 0 else .45 if interval in (1, 2, 6, 10, 11) else 0.
    return score


def solve(notes, lower=None):
    parents, scores = [], {}
    for i, n in enumerate(notes):
        p = round(n['midi'])
        lo, hi = (p - 19, p - 2) if lower is None else (p + 2, p + 12)
        candidates = range(max(0, lo), min(127, hi) + 1)
        if not candidates:
            raise ValueError('No legal harmony interval for ' + n['id'])
        previous = notes[i - 1]
        weight = .25 if n['start_seconds'] - previous['start_seconds'] - previous['duration_seconds'] > .4 else 1.
        current, parent = {}, {}
        for q in candidates:
            value = emission(n, q, None if lower is None else lower[i])
            if scores:
                def transition(r):
                    d = abs(r - q)
                    return scores[r] - weight * (.065 * min(d, 12) + .055 * max(d - 5, 0) ** 1.3)
                best = max(scores, key=transition)
                parent[q] = best
                value += transition(best)
            current[q] = value
        scores = current
        parents.append(parent)
    path = [max(scores, key=scores.get)]
    for parent in reversed(parents[1:]):
        path.append(parent[path[-1]])
    path.reverse()
    # A brief gap between identical supported pitches is not evidence for a
    # one-semitone excursion. Only bridge it when the lead also stays put.
    for i in range(1, len(path)-1):
        n = notes[i]
        pitch = path[i-1]
        if (not n.get('evidence') and n['duration_seconds'] <= .31 and path[i+1] == pitch
                and notes[i-1]['midi'] == n['midi'] == notes[i+1]['midi']
                and notes[i+1]['start_seconds'] - notes[i-1]['start_seconds'] - notes[i-1]['duration_seconds'] < .7
                and all(evidence(notes[j],pitch,'quantile') >= .23 and evidence(notes[j],pitch,'occupancy') >= .2
                        for j in (i-1,i+1))):
            path[i] = pitch
    return path


def arrange(notes):
    if not isinstance(notes, list) or not notes:
        raise ValueError('Expected a nonempty note list')
    seen = set()
    for note in notes:
        ident = note['id']
        if not isinstance(ident, str) or not ident.strip() or ident in seen:
            raise ValueError('Missing or duplicate note ID')
        seen.add(ident)
        number(note['start_seconds'], 0, 1e9)
        number(note['duration_seconds'], .001, 1e6)
        number(note['midi'], 0, 127)
    notes = sorted(notes, key=lambda n: n['start_seconds'])
    lower = solve(notes)
    voices = {}
    for kind, path in [('main', lower), ('upper', solve(notes, lower))]:
        rows = []
        for n, q in zip(notes, path):
            b, occ = evidence(n, q, 'quantile'), evidence(n, q, 'occupancy')
            supported = b >= .23 and occ >= .2
            keep = kind == 'main' or (b >= .28 and occ >= .28 and (q - round(n['midi'])) % 12 != 0)
            rows.append(dict(source_note_id=n['id'], start=n['start_seconds'], end=n['start_seconds'] + n['duration_seconds'],
                             lyric=n.get('label', ''), source_midi=n['midi'], target_midi=q, score=b, occupancy=occ,
                             provenance='audio_supported_arrangement' if supported else 'composed_connection', keep=keep))
        if kind == 'upper':
            original = [r['keep'] for r in rows]
            for i in range(1, len(rows) - 1):
                r = rows[i]
                if (not original[i] and original[i-1] and original[i+1] and r['end']-r['start'] <= .31
                        and rows[i+1]['start']-rows[i-1]['end'] < .7
                        and max(abs(r['target_midi']-rows[j]['target_midi']) for j in (i-1, i+1)) <= 4):
                    r.update(keep=True, provenance='composed_connection')
        kept = []
        for n, row in zip(notes, rows):
            if not row['keep']:
                continue
            q, dur = row['target_midi'], n['duration_seconds']
            prev = kept[-1] if kept else None
            incoming = prev['target_midi'] if prev and row['start']-prev['end'] < .22 else q
            settle = min(.06, dur * .25)
            points = [(0., max(q-5, min(q+5, incoming))), (settle, q)]
            contour = n.get('contour', [])
            rel = max(settle + .03, .09)
            while contour and rel < dur - .035:
                closest = min(contour, key=lambda c: abs(c['time_seconds'] - rel))
                cents = number(closest.get('rendered_target_cents', 0), -1e6, 1e6)
                points.append((rel, max(0., min(127., q + max(-.45, min(.45, cents / 100)) * .5))))
                rel += .09
            points.append((dur, q))
            row['pitch_curve'] = [dict(time_seconds=x, midi=y) for x, y in points]
            kept.append(row)
        voices[kind] = kept
    return dict(voices=voices, exact_original_restoration=False, curve_clock='note_local_seconds')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--input', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    data = json.loads(args.input.read_text(encoding='utf-8-sig'))
    text = json.dumps(arrange(data['notes']), ensure_ascii=False, allow_nan=False, indent=2)
    with args.output.open('x', encoding='utf-8') as stream:
        stream.write(text + '\n')
