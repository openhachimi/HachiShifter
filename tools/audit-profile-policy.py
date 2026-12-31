"""Offline source-only audit. Never import the packager or open a runtime tree."""
import ast
import fnmatch
import json
from pathlib import Path
import re

ROOT = Path(__file__).resolve().parents[1]


def check(policy):
    if policy['schema'] != 1 or policy['profiles'] != ['full', 'light'] or policy['version_source'] != 'juce/CMakeLists.txt':
        raise ValueError('Unexpected profile contract')
    shared = policy['required_in_both']
    full = policy['required_in_full']
    omitted = [entry['path'] for entry in policy['exclude_components_in_light']]
    for paths in (shared + full, omitted, policy['preserve_model_roots']):
        if len(set(p.casefold() for p in paths)) != len(paths):
            raise ValueError('Duplicate policy path')
        for path in paths:
            if ':' in path or '\\' in path or any(part in ('', '.', '..') for part in path.split('/')):
                raise ValueError('Invalid relative path: ' + path)
    for path in shared + full:
        parts = path.casefold().split('/')
        if (any(part in policy['exclude_directory_names'] for part in parts[:-1]) or
                any(fnmatch.fnmatchcase(parts[-1],p.casefold()) for p in policy['exclude_file_patterns'])):
            raise ValueError('Required file excluded: ' + path)
    for entry in omitted:
        prefix = entry.casefold()
        if any(p.casefold()==prefix or p.casefold().startswith(prefix+'/') for p in shared):
            raise ValueError('Shared dependency excluded: ' + entry)
        if not any(p.casefold()==prefix or p.casefold().startswith(prefix+'/') for p in full):
            raise ValueError('Optional component has no full requirement: ' + entry)
    cmake=(ROOT/policy['version_source']).read_text('utf8')
    # Keep the default F0 model, its notice, the selectable fallback and
    # every file required by AnalysisService::isGameDirectory together.
    packs={'astraf0':('astraf0.onnx','LICENSE'),'fcpe':('fcpe.onnx',),
           'game/medium':('config.json','bd2dur.onnx','encoder.onnx','segmenter.onnx','estimator.onnx')}
    deployed=re.search(r'foreach\(analysis_pack\s+([^)]*)\)',cmake)
    for pack,names in packs.items():
        if not deployed or pack not in deployed[1].split() or 'models/'+pack.split('/')[0] not in policy['preserve_model_roots']:
            raise ValueError('Unclassified or undeployed analysis pack: '+pack)
        for name in names:
            if f'models/{pack}/{name}' not in shared:
                raise ValueError('Missing shared analysis input: '+pack+'/'+name)
    # DiffSinger inference is native; only its pronunciation data is deployed.
    data='engines/diffsinger/pronunciation-data'
    ds={f'{data}/{name}' for name in ('checkpoint20.npz','cmudict.dict','pypinyin/pinyin_dict.json','pypinyin/phrases_dict.json')}
    if not ds.issubset(shared) or f'"${{CMAKE_CURRENT_SOURCE_DIR}}/{data}"' not in cmake:
        raise ValueError('Missing DiffSinger pronunciation data')
    if any(p.startswith('engines/diffsinger/') and p.endswith('.py') for p in shared) or re.search(r'engines/diffsinger/\w+\.py"',cmake):
        raise ValueError('DiffSinger must not deploy Python')
    for path in shared:
        if path.startswith('engines/diffsinger/') and not (ROOT/'juce'/path).is_file():
            raise ValueError('Missing source: ' + path)
    for name in ('onnxruntime.dll','onnxruntime_providers_shared.dll','DirectML.dll','lang/translations.tsv'):
        if name not in shared or name not in cmake:raise ValueError('Missing shared resource: '+name)
    for root in policy['preserve_model_roots']:
        if root!='models/diffsinger' and not any(p.startswith(root+'/') for p in shared):
            raise ValueError('Missing model requirement: '+root)
    model=json.loads((ROOT/'tools/hamood_audio/kara2-model.json').read_text('utf8'))
    if 'engines/hamood/'+model['file'] not in full:raise ValueError('Missing KARA2 model')
    return len(shared),len(full),len(omitted),len(ds)


if __name__=='__main__':
    policy=json.loads((ROOT/'packaging/profiles.json').read_text('utf8'))
    source=ROOT/'tools/package-windows-profiles.py'
    ast.parse(source.read_text('utf8'),filename=str(source))
    print('shared, full requirements, light omissions, DS data inputs:',check(policy))
    for key,entry in [('required_in_both','../invalid'),('required_in_full',policy['required_in_both'][0]),
                      ('exclude_file_patterns','*.onnx'),('exclude_components_in_light',{'path':'engines/diffsinger'})]:
        try:check({**policy,key:policy[key]+[entry]})
        except ValueError:continue
        raise AssertionError('Invalid policy accepted: '+key)
    for key,entry in [('required_in_both','models/astraf0/LICENSE'),('required_in_both','models/astraf0/astraf0.onnx'),
                      ('preserve_model_roots','models/astraf0'),('required_in_both','models/game/medium/bd2dur.onnx'),
                      ('required_in_both','models/game/medium/config.json')]:
        try:check({**policy,key:[p for p in policy[key] if p!=entry]})
        except ValueError:continue
        raise AssertionError('Missing resource accepted: '+entry)
    print('9 negative policy checks passed')
