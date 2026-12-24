"""Classify the HAMOOD source tree without importing workers or launching models."""
import ast
import json
from pathlib import Path

root = Path(__file__).resolve().parents[1]
folder = root / 'tools/hamood_audio'
groups = {
    'runtime': 'worker.py tempo_worker.py kara2.py kara2.cmd kara2-model.json',
    'support': 'client.py licenses/UVR-NOTICE.txt vendor/BTC-ISMIR19/LICENSE vendor/BTC-ISMIR19/btc_model.py vendor/BTC-ISMIR19/run_config.yaml',
    'offline-plan': 'arrange_continuous_harmony.py',
    'verification': 'verify_kara2_portable.py',
}


def audit():
    roles = {name: role for role, names in groups.items() for name in names.split()}
    unknown = {p.name for p in folder.glob('*.py')} - roles.keys()
    if unknown:
        raise ValueError(f'Unclassified scripts: {sorted(unknown)}')
    for name, role in roles.items():
        path = folder / name
        if not path.is_file() or not path.stat().st_size:
            raise ValueError(f'Missing input: {name}')
        if not path.is_file() or path.suffix != '.py':
            continue
        tree = ast.parse(path.read_text(encoding='utf-8-sig'), filename=str(path))
        modules = set()
        for node in ast.walk(tree):
            if isinstance(node, ast.Import):
                modules.update(i.name for i in node.names)
            elif isinstance(node, ast.ImportFrom) and node.module:
                modules.add(node.module)
        if role == 'runtime':
            forbidden = {mod for mod in modules if roles.get(mod+'.py') in ('offline-plan','verification') or mod.startswith('recheck_chorus_')}
            if forbidden:
                raise ValueError(f'{name} imports trial code: {forbidden}')
        print(role, name)
        if role == 'offline-plan' and not modules <= {'argparse','json','math','pathlib'}:
            raise ValueError('Offline planner must not load checkpoints or start external applications')
        if role == 'verification':
            required = {n.args[0].value for n in ast.walk(tree) if isinstance(n, ast.Call)
                        and isinstance(n.func, ast.Attribute) and n.func.attr == 'add_argument'
                        and n.args and isinstance(n.args[0], ast.Constant)
                        and any(k.arg == 'required' and isinstance(k.value, ast.Constant) and k.value.value is True for k in n.keywords)}
            if not {'--runtime','--input','--output'} <= required:
                raise ValueError('Verification must use explicit runtime, source and output arguments')
            if any(isinstance(n,ast.Constant) and isinstance(n.value,str) and ':/' in n.value for n in ast.walk(tree)):
                raise ValueError('Fixed drive in portable verification')
    meta = json.loads((folder/'kara2-model.json').read_text(encoding='utf-8-sig'))
    kara = (folder/'kara2.py').read_text(encoding='utf-8')
    if meta['file'] not in kara or meta['sha256'] not in kara:
        raise ValueError('KARA2 model description and worker disagree')
    if 'getSiblingFile("worker.py")' not in (root/'juce/src/HamoodAudio.h').read_text(encoding='utf-8'):
        raise ValueError('Review HAMOOD worker location')
    print('runtime and notice paths verified; no external weights or licenses validated')


if __name__ == '__main__':
    audit()
