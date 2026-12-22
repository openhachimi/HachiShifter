"""Timing in seconds. Source marks [head_ms, tail_ms] are local to the trimmed WAV."""
import math


def schedule(plan, durations):
    bpm = float(plan["bpm"])
    origin = float(plan["offset_seconds"])
    gap = float(plan.get("gap_ms", 8)) / 1000
    if not 0 < bpm < 1000 or not 0 <= origin < math.inf or not 0 <= gap < math.inf:
        raise ValueError("Invalid tempo, beat origin or gap")
    rows = []
    for i, (key, beat, beats, midi) in enumerate(plan["events"]):
        if key not in plan.get("marks_ms", {}):
            raise ValueError(f"{key}: mark vowel onset and protected tail in marks_ms first")
        length = durations[key]
        head, tail = (float(ms)/1000 for ms in plan["marks_ms"][key])
        if not math.isfinite(length) or not 0 < head < length-tail < length:
            raise ValueError(f"{key}: source marks must leave three positive regions")
        at = origin + beat*60/bpm
        start = at-head
        if not math.isfinite(at) or start < 0:
            raise ValueError(f"{key}: increase offset_seconds to leave room for the first consonant")
        if not 0 < beats < math.inf or not 0 <= midi <= 127:
            raise ValueError(f"{key}: invalid gate or MIDI")
        if rows and at <= rows[-1]["at"]:
            raise ValueError("Use increasing beats and one voice per track")
        rows.append(dict(track=0, index=i, key=key, label=plan["cuts"][key][3],
                         beat=beat, midi=midi, at=at, start=start, gate=beats*60/bpm,
                         src=[head, length-head-tail, tail]))
    if not rows:
        raise ValueError("Empty score")
    for i, row in enumerate(rows):
        head, body, tail = row["src"]
        # Lock the next onset first. A shorter gate leaves its original rest intact.
        release = row["gate"]
        if i+1 < len(rows):
            release = min(release, rows[i+1]["start"] - gap - row["at"])
        end_len = tail * max(.93, min(1.065, 1+.057*(release/(body+tail)-1)))
        stable = release - end_len
        guard = min(.022 if row["label"] in ("啾","丘","钱") else .015,
                    .135*body, .14*stable)
        if stable-guard < .035 or body-guard < .02 or guard < .003:
            raise ValueError(f"Beat {row['beat']} ({row['key']}): little vowel left. "
                             "Check marks, use a shorter sample, adjust the gate or merge one attack.")
        ratio = (stable-guard)/(body-guard)
        if ratio > 4 or ratio < .3:
            print(f"Review beat {row['beat']}: sustained region scales by {ratio:.2f}x")
        row.update(dst=[head, stable, end_len], guard=guard, duration=head+release,
                   source_knots=[0., head, head+guard, head+body, head+body+tail],
                   target_knots=[0., head, head+guard, head+stable, head+release])
    return rows


def pitch(row):
    """Absolute MIDI control points at note-local seconds, including the consonant."""
    head, body, tail = row["dst"]
    t = body+tail
    midi = row["midi"]
    points = [(0., -.50), (head, -.34), (head+min(.043, .245*t), .10)]
    if t < .265:
        points += [(head+.54*t, .01), (head+.77*t, -.02)]
    else:
        points.append((head+min(.097, .35*t), .008))
        if t > .42:
            v = .135
            while v < t-.057:
                depth = .026+.104*min(1., (v-.125)/.31)
                points.append((head+v, depth*math.sin(2*math.pi*5.38*(v-.122))-.013))
                v += .0465
        else:
            points += [(head+.53*t, -.034), (head+.71*t, .038)]
    # Keep the final fall after the previous point on short gates with long tails.
    end = head+t
    drop = min(tail*.61, .052, .8*(end-points[-1][0]))
    points += [(end-drop, -.04), (end, -.4)]
    return [(x, midi+y) for x, y in points]


if __name__ == "__main__":
    import argparse
    import json
    from pathlib import Path

    cli = argparse.ArgumentParser(description="Plan timing from annotated cuts without rendering audio")
    cli.add_argument("plan", type=Path)
    cli.add_argument("output", type=Path, help="New JSON file in an existing working directory")
    args = cli.parse_args()
    try:
        plan = json.loads(args.plan.read_text(encoding="utf-8-sig"))
        lengths = {}
        for key, *_ in plan["events"]:
            _, start, end, label = plan["cuts"][key]
            if not 0 <= start < end or not isinstance(label, str) or not label.strip():
                raise ValueError(f"{key}: invalid cut or label")
            lengths[key] = end-start
        rows = schedule(plan, lengths)
        payload = json.dumps(rows, ensure_ascii=False, indent=2, allow_nan=False)
        with args.output.open("x", encoding="utf-8") as f:
            f.write(payload)
    except (OSError, KeyError, TypeError, ValueError, OverflowError) as exc:
        cli.error(str(exc))
    print(f"Planned {len(rows)} events from declared cut lengths. No audio was measured.")
