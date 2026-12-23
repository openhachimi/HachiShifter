"""Source-only checks: never launch editor commands from the catalog."""
import json
import re
import runpy
from pathlib import Path

tools = runpy.run_path(str(Path(__file__).with_name('generate-interface-reference.py')))
index = json.loads((tools['ROOT']/'docs/interface-audit-inventory.json').read_bytes())
main = (tools['SRC']/'Main.cpp').read_text(encoding='utf8')
lines = main.splitlines()
commands = index['application_commands']
assert {k for k,v in commands.items() if v['file']=='Main.cpp'} == set(re.findall(r'arguments\[0\]\s*==\s*"(--[a-z0-9-]+)"',main))-{'--list-commands'}
sources={rel:(tools['SRC']/rel).read_text('utf8',errors='surrogateescape').splitlines() for rel in {r['file'] for r in commands.values()}}
for name, entry in commands.items():
    assert '"'+name+'"' in sources[entry['file']][entry['line']-1], name
for name, minimum, exact in [('--migrate-otto-folder',1,False),('--export-otto-folder',1,False),
                             ('--inspect-piano-project',2,False),('--render-project-mld3-smooth',2,False),
                             ('--smoke-duplicate-track',1,False),('--smoke-clip-length',1,False),
                             ('--smoke-mld5-live-view',2,False),('--smoke-reference-layered-real-project',3,False),
                             ('--smoke-ds-scope',1,True),('--mcp-live-background',0,False),
                             ('--build-native-compatible-variants',6,False),('--smoke-cvvc-position',1,False),
                             ('--render-native-seam',4,False),('--mld3-frontend-rows',2,False)]:
    assert (commands[name]['min_args'],commands[name]['exact']) == (minimum,exact)
for invalid in ['if(arguments[0]=="--unknown"){}', 'if(arguments.size()==2&&arguments[0]=="--a"){}'*2]:
    try: tools['inline_commands'](invalid)
    except ValueError: continue
    raise AssertionError('Invalid dispatch silently accepted')
assert {'moveTrackBefore','duplicateClips','setMaterialBrowserState','duplicateTrack'} <= {r['name'] for r in index['interfaces']['ProjectModel']}
assert {'Mld3Renderer','Mld5Renderer','WcsNativeRenderer','NativeMaterialWaveformEditor','OtoWaveformEditorComponent'} <= index['interfaces'].keys()
assert not {'Llsm2Renderer','PsolaRenderer'} & index['interfaces'].keys()
print('Checked inline command locations, guards, duplicate rejection, and migrated boundaries')
