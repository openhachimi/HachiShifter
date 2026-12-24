"""Test the compiled stdio proxy against a private mailbox, never a user window."""
import json
import os
from pathlib import Path
import subprocess
import sys
import threading
import time
import uuid


def main(exe, root, shell):
    root.mkdir()
    script = Path(__file__).resolve().parents[2] / 'tools/HachiAI.ps1'
    session = uuid.uuid4().hex
    box = root / 'HachiShifter-MCP' / session
    inbox, out = box / 'in', box / 'out'
    inbox.mkdir(parents=True)
    out.mkdir()
    env = dict(os.environ, TEMP=str(root), TMP=str(root), HACHI_TEST_SETTINGS_DIR=str(root/'settings'))
    records, seen = [], set()

    def publish():
        (box/'session.json').write_text(json.dumps(dict(session_id=session, heartbeat_ms=int(time.time()*1000))))

    def run(cmd, payload=b''):
        proc = subprocess.run(cmd, input=payload, env=env, capture_output=True, timeout=20)
        if proc.returncode:
            raise RuntimeError(proc.stderr.decode('utf-8', 'replace'))
        return proc.stdout

    publish()
    if [x['session_id'] for x in json.loads(run([exe,'--mcp-list-sessions']))] != [session]:
        raise RuntimeError('Expected only the isolated fixture session')
    for mode in ['--mcp-live-background','--mcp-live']:
        publish()
        run([exe,mode,'--session='+session], b'{"jsonrpc":"2.0","method":"notifications/initialized","background":false}\n')
        path, = set(inbox.glob('*.json')) - seen
        seen.add(path)
        records.append([mode,json.loads(path.read_bytes())['request']['background']])

    def mock():
        while len(seen)<6:
            for path in set(inbox.glob('*.json'))-seen:
                if len(path.stem)!=32:
                    continue
                msg=json.loads(path.read_bytes())['request']
                seen.add(path)
                bg=msg.get('background',False)
                records.append([msg['method'],bg])
                result={} if msg['method']=='initialize' else {'content':[{'type':'text','text':'mock-background' if bg else 'mock-interactive'}]}
                tmp=out/'reply.tmp'
                tmp.write_text(json.dumps({'jsonrpc':'2.0','id':msg['id'],'result':result}))
                tmp.rename(out/path.name)
            time.sleep(.02)

    threading.Thread(target=mock,daemon=True).start()
    for interactive in [False,True]:
        publish()
        cmd=[shell,'-NoProfile','-File',script,'editor_status','-Editor',exe,'-Session',session]
        response=run(cmd+(['-Interactive'] if interactive else []))
        if (b'mock-interactive' if interactive else b'mock-background') not in response:
            raise RuntimeError('Client mode mismatch')
    if [x[1] for x in records]!=[True,False,True,True,False,False]:
        raise RuntimeError(records)
    print(records)
    (root/'verified.json').write_text(json.dumps(records))


if __name__=='__main__':
    main(*(Path(arg).resolve() for arg in sys.argv[1:]))
