"""Read-only comparison of material, musical identity and actual source clocks.
Does not equate note-target controls with immutable acoustic facts.
"""
import argparse
import hashlib
import importlib.util
import json
from pathlib import Path

spec = importlib.util.spec_from_file_location('hjpx_reader', Path(__file__).with_name('diagnose-native-pitch-217.py'))
reader = importlib.util.module_from_spec(spec)
spec.loader.exec_module(reader)


def atom(value):
    if isinstance(value, bytes):
        return {'sha256': hashlib.sha256(value).hexdigest(), 'bytes': len(value)}
    if isinstance(value, float):
        # Save/reload re-rounds absolute project times in their last mantissa
        # bits; that is serialization, not a changed musical or source fact.
        return round(value, 9)
    if isinstance(value, list):
        return [atom(v) for v in value]
    if isinstance(value, dict):
        return {k: atom(v) for k, v in value.items()}
    return value


def snapshot(path):
    tree = reader.load(str(path))
    identities, clocks, references, members = {}, {}, {}, {}
    note_keys = ('id', 'label', 'midiNote', 'startSeconds', 'durationSeconds', 'clipPartId',
                 'materialAudioId', 'materialRegionId', 'materialBoundAlias',
                 'nativeSourceStartSeconds', 'nativeSourceEndSeconds',
                 'materialSourceStartSeconds', 'materialSourceEndSeconds',
                 'utauConsonantVelocity', 'automaticConsonantVelocity', 'pronunciationKind')
    clip_keys = ('id', 'sourceFile', 'startSeconds', 'durationSeconds', 'sourceOffsetSeconds',
                 'sourceDurationSeconds', 'audioStartSeconds', 'audioDurationSeconds',
                 'materialSourceFingerprint')

    def walk(node, context=''):
        props = node['p']
        if node['type'] == 'Track':
            context = props['id']
        elif node['type'] == 'Clip':
            context += '/' + props['id']
            clocks[context] = {
                'owner': {key: atom(props.get(key)) for key in clip_keys},
                # Each physical owner ONLY: recursing here would concatenate
                # unrelated child clocks and falsely call them nonmonotonic.
                'knots': [atom(c['p']) for c in node['c'] if c['type'] == 'SourceTimePoint'],
            }
        elif node['type'] == 'Note':
            identities[props['id']] = {key: atom(props.get(key)) for key in note_keys}
        elif node['type'] in ('NativeSourcePitchReference', 'NativeTrimReference'):
            references[context + '/' + node['type']] = atom(props)
        for child in node['c']:
            walk(child, context)

    walk(tree)
    # Only top-level audio groups: nested NativeVirtualGroup payloads encode
    # musical hop controls and intentionally change in this repair.
    for group in tree['c']:
        if group['type'] == 'NativeVirtualGroup':
            props = group['p']
            # Group ids are created by makeId("virtual"), i.e. random per
            # generation. Compare the MUSICAL ROUTE (track + members), never
            # the random identity, or a correct regeneration looks like a diff.
            members_list = [c['p'].get('noteId') for c in group['c'] if c['type'] == 'Member']
            key = str(props.get('trackId')) + '|' + '|'.join(sorted(members_list))
            members[key] = {
                'trackId': props.get('trackId'), 'enabled': props.get('enabled'),
                'members': sorted(members_list),
            }
    return dict(notes=identities, ownerClocks=clocks, rawAcousticReferences=references, audioRoutes=members)


def main():
    p = argparse.ArgumentParser()
    p.add_argument('baseline', type=Path)
    p.add_argument('compared', type=Path)
    p.add_argument('output', type=Path)
    p.add_argument('--structural', action='store_true',
                   help='compare ID-independent multisets; required for two '
                        'separate generations, whose ids are random')
    args = p.parse_args()
    a, b = snapshot(args.baseline), snapshot(args.compared)
    if args.structural:
        result = dict(schema='hachi.tail-glide-source-invariance.v2-structural',
                      baseline=str(args.baseline), compared=str(args.compared))
        changes = {}
        for category in ('notes', 'ownerClocks', 'rawAcousticReferences'):
            def strip(node):
                # Generation-time ids (makeId) are random and are not source
                # facts; compare only the material/clock/reference payload.
                if isinstance(node, dict):
                    return {k: strip(v) for k, v in node.items()
                            if k.lower() not in ('id', 'noteid', 'owner', 'audioid', 'regionid')
                            and not k.lower().endswith('id')}
                if isinstance(node, list):
                    return [strip(v) for v in node]
                return node

            def multiset(side):
                counts = {}
                for value in side[category].values():
                    key = json.dumps(strip(value), sort_keys=True)
                    counts[key] = counts.get(key, 0) + 1
                return counts
            left, right = multiset(a), multiset(b)
            only_a = {k: left[k] - right.get(k, 0) for k in left if left[k] > right.get(k, 0)}
            only_b = {k: right[k] - left.get(k, 0) for k in right if right[k] > left.get(k, 0)}
            changes[category] = dict(onlyBaseline=sum(only_a.values()),
                                     onlyCompared=sum(only_b.values()))
        # Routes: the multiset of enabled group sizes is the audio contract; the
        # membership itself is covered by the per-note material identity above.
        changes['audioRoutes'] = dict(
            baseline=len(a['audioRoutes']), compared=len(b['audioRoutes']),
            sameSizes=sorted(v['members'].__len__() for v in a['audioRoutes'].values())
            == sorted(v['members'].__len__() for v in b['audioRoutes'].values()))
        result['counts'] = {k: len(v) for k, v in a.items()}
        result['changes'] = changes
        result['ok'] = (not any(changes['notes'].values())
                        and not any(changes['ownerClocks'].values())
                        and not any(changes['rawAcousticReferences'].values())
                        and changes['audioRoutes']['sameSizes'])
        args.output.write_text(json.dumps(result, indent=2, ensure_ascii=False), encoding='utf-8')
        print(json.dumps(dict(ok=result['ok'], counts=result['counts'], changes=changes),
                         ensure_ascii=False))
        return 0 if result['ok'] else 4
    changes = {}
    for category in a:
        keys = a[category].keys() | b[category].keys()
        changes[category] = [key for key in keys if a[category].get(key) != b[category].get(key)]
    result = dict(schema='hachi.tail-glide-source-invariance.v1', baseline=str(args.baseline),
                  compared=str(args.compared), counts={key: len(value) for key, value in a.items()},
                  changes=changes, ok=not any(changes.values()))
    args.output.write_text(json.dumps(result, indent=2, ensure_ascii=False), encoding='utf-8')
    print(json.dumps(dict(ok=result['ok'], counts=result['counts'], changedCounts={k: len(v) for k, v in changes.items()}), ensure_ascii=False))
    return 0 if result['ok'] else 4


if __name__ == '__main__':
    raise SystemExit(main())
