"""Replay immutable adjacent migration patches in a NEW checkout only. Python 3.10+."""
import argparse
import csv
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import tempfile

BASE = '6c9180a0a2de38332e24ec9b077dfa63112778f8'
ROOT = '0298f240875ff1257a7baa836f01f522800ccfb8'


def require(ok, message):
    if not ok:
        raise SystemExit(message)


def digest(path):
    h = hashlib.sha256()
    with path.open('rb') as stream:
        for chunk in iter(lambda: stream.read(1048576), b''):
            h.update(chunk)
    return h.hexdigest()


def git(repo, *args, index=None):
    env = {k: v for k, v in os.environ.items() if not k.startswith('GIT_')}
    if index:
        env['GIT_INDEX_FILE'] = str(index)
    return subprocess.check_output(['git', '-C', str(repo), '-c', 'core.autocrlf=false',
                                    '-c', 'core.whitespace=cr-at-eol', *args], env=env)


def text(repo, *args, index=None):
    return git(repo, *args, index=index).decode().strip()


def verify(history):
    require(digest(history/'protected.tsv')=='0562655c83ce5ba8ddcb85f1d1a59b95e906551946bc227495f97b38534fc419','Changed voice contract')
    manifest = json.loads((history/'manifest.json').read_text(encoding='utf8'))
    require(manifest['base'] == BASE and manifest['root'] == ROOT, 'Wrong baseline')
    require(digest(history/'baseline.bundle') == manifest['bundle_sha256'] == '9dc5ee2919ae' 'aadb95248c1ea6ffbe75a475046131d9f1a35dabfc3f48f5f667', 'Bad bundle')
    previous = ROOT
    for i, row in enumerate(manifest['layers'], 1):
        key = f'{i:02d}'
        require(row['id'] == key and row['before'] == previous and
                re.fullmatch('[0-9a-f]{40}', row['after']), 'Broken chain '+key)
        for ext in ['patch', 'tsv']:
            path = history/(key+'.'+ext)
            require(digest(path) == row[ext+'_sha256'], 'Bad checksum '+path.name)
        previous = row['after']
    return manifest


def transition(repo, history, row, reverse=False, index=None):
    initial, expected = row['before'], row['after']
    if reverse:
        initial, expected = expected, initial
    require(text(repo, 'write-tree', index=index) == initial, 'Unexpected starting tree')
    args = ['apply', '--cached' if index else '--index', '--whitespace=nowarn']
    if reverse:
        args.append('-R')
    patch = str(history/(row['id']+'.patch'))
    git(repo, *args, '--check', patch, index=index)
    git(repo, *args, patch, index=index)
    require(text(repo, 'write-tree', index=index) == expected, 'Wrong result '+row['id'])
    if not index:
        git(repo, 'diff', '--exit-code', '--quiet')
        require(not git(repo, 'ls-files', '--others', '-z'), 'Unexpected untracked files')
    print('reverse' if reverse else 'forward', row['id'], expected, flush=True)


def replay(history, manifest, target, stop, roundtrip):
    require(not target.exists() and not target.is_symlink(), 'Destination must not exist')
    require(0 <= stop <= len(manifest['layers']), 'Unknown layer')
    target.mkdir(parents=True, exist_ok=False)
    git(target, 'clone', '--quiet', '--single-branch', '--branch', '0.31',
        '-c', 'core.autocrlf=false', '-c', 'push.default=nothing', str(history/'baseline.bundle'), '.')
    git(target, 'switch', '--detach', '--quiet', BASE)
    require(text(target,'write-tree') == ROOT, 'Invalid baseline tree')
    rows = manifest['layers'][:stop]
    for row in rows:
        transition(target, history, row)
    if roundtrip:
        for row in reversed(rows):
            transition(target, history, row, True)
        require(not git(target, 'status', '--porcelain'), 'Not clean after rollback')
    print('Verified checkout:', target, text(target,'write-tree'))


def append(history, manifest, repo, label, expected):
    # No commit, checkout, reset or staging in the source repository.
    require(text(repo,'rev-parse','HEAD') == BASE and text(repo,'rev-parse','0.31') == BASE,
            'Unexpected HEAD or upstream ref')
    require(text(repo,'branch','--show-current') == 'migration/native-276', 'Wrong branch')
    require(not git(repo,'diff','--cached','--name-only'), 'Real index must be clean')
    with (history/'protected.tsv').open(encoding='utf-8-sig') as f:
        for item in csv.DictReader(f,delimiter='\t'):
            require(digest(repo/item['path'])==item['sha256'],'Protected change: '+item['path'])
    layers = manifest['layers']
    key = f'{len(layers)+1:02d}'
    before = layers[-1]['after'] if layers else ROOT
    with tempfile.TemporaryDirectory() as tmp:
        idx = Path(tmp)/'temp.index'
        git(repo,'read-tree',BASE,index=idx)
        git(repo,'add','-A','--','.',index=idx)
        after = text(repo,'write-tree',index=idx)
        require(not git(repo,'ls-tree','-r',after,'reverse'), 'Unexpected reverse files')
        if after==before:
            print('No changes',after)
            return
        if subprocess.run(['git','-C',str(repo),'cat-file','-e',before+'^{tree}'],
                          stderr=subprocess.DEVNULL).returncode:
            rebuild=Path(tmp)/'rebuild.index'
            git(repo,'read-tree',BASE,index=rebuild)
            for row in layers:
                transition(repo,history,row,index=rebuild)
        git(repo,'diff','--check',before,after)
        changes = git(repo,'diff','--no-renames','--raw','--no-abbrev','-z',before,after).split(b'\0')[:-1]
        records=[]
        for meta,path in zip(changes[::2],changes[1::2]):
            oldmode,newmode,old,new,status=meta.decode().split()
            records.append([key,status,path.decode('utf8'),oldmode[1:],newmode,old,new])
            print(status,path.decode('utf8'))
        print('Candidate:',key,before,'->',after,flush=True)
        if not expected:
            return
        require(expected == after, 'Candidate changed; review again')
        patch=history/(key+'.patch'); table=history/(key+'.tsv')
        with patch.open('xb') as out:
            out.write(git(repo,'diff','--no-textconv','--no-ext-diff','--no-renames','--full-index','--binary',before,after))
        with table.open('x',newline='',encoding='utf-8-sig') as out:
            writer=csv.writer(out,delimiter='\t')
            writer.writerow(['layer','change','path','old_mode','new_mode','old_blob','new_blob'])
            writer.writerows(records)
        row=dict(id=key,title=label,before=before,after=after,files=len(records),
                 patch_sha256=digest(patch),tsv_sha256=digest(table))
        transition(repo,history,row,True,idx)
        transition(repo,history,row,False,idx)
        layers.append(row)
        staged=history/('manifest-'+key+'.json')
        with staged.open('x',encoding='utf8') as out:
            json.dump(manifest,out,ensure_ascii=False,indent=2)
        # Keep the old manifest and publish only after the two tree checks.
        with (history/('before-'+key+'.json')).open('xb') as out:
            out.write((history/'manifest.json').read_bytes())
        os.replace(staged, history/'manifest.json')


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('history',type=Path)
    subs=parser.add_subparsers(dest='command',required=True)
    subs.add_parser('list')
    for command in ['restore','roundtrip']:
        sub=subs.add_parser(command);sub.add_argument('target',type=Path);sub.add_argument('--to',type=int)
    sub=subs.add_parser('append');sub.add_argument('repo',type=Path);sub.add_argument('label');sub.add_argument('--expect')
    args=parser.parse_args();folder=args.history.resolve();manifest=verify(folder)
    if args.command=='list':
        for row in manifest['layers']:
            print(row['id'],row['title'],row['files'],row['after'])
    elif args.command=='append':
        append(folder,manifest,args.repo.resolve(),args.label,args.expect)
    else:
        replay(folder,manifest,args.target.absolute(),len(manifest['layers']) if args.to is None else args.to,args.command=='roundtrip')
