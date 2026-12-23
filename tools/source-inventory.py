"""Export or compare the exact bytes in a verified migration tree, not HEAD."""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import sys

from migration_history import git, require, verify


def snapshot(repo, history, layer):
    chain = verify(history)
    require(0 <= layer <= len(chain['layers']), 'Unknown layer')
    tree = chain['layers'][layer-1]['after'] if layer else chain['root']
    listing = git(repo, 'ls-tree', '-rz', tree).split(b'\0')[:-1]
    records = []
    # One subprocess, using bounded reads even for bundled pronunciation data.
    with subprocess.Popen(['git','-C',str(repo),'cat-file','--batch'],
                          stdin=subprocess.PIPE, stdout=subprocess.PIPE) as batch:
        try:
            for entry in listing:
                meta, path = entry.split(b'\t', 1)
                mode, kind, oid = meta.split()
                require(kind == b'blob', 'Unexpected non-file entry')
                batch.stdin.write(oid+b'\n');batch.stdin.flush()
                actual, typ, size = batch.stdout.readline().split()
                require(actual == oid and typ == kind, 'Unexpected object')
                remaining = int(size)
                sha = hashlib.sha256()
                while remaining:
                    chunk = batch.stdout.read(min(remaining, 1048576))
                    require(chunk, 'Truncated object')
                    sha.update(chunk);remaining -= len(chunk)
                require(batch.stdout.read(1) == b'\n', 'Invalid object terminator')
                records.append(dict(path=path.decode('utf-8'),mode=mode.decode(),blob=oid.decode(),
                                    bytes=int(size),sha256=sha.hexdigest()))
        finally:
            batch.stdin.close()
        require(batch.wait()==0,'Object reader failed')
    return dict(scope='migration-tree-not-release',base=chain['base'],layer=layer,tree=tree,
                file_count=len(records),total_bytes=sum(r['bytes'] for r in records),files=records)


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('history',type=Path)
    parser.add_argument('layer',type=int)
    parser.add_argument('output',type=Path)
    parser.add_argument('--repo',type=Path,default=Path(__file__).resolve().parents[1])
    parser.add_argument('--check',action='store_true')
    args=parser.parse_args()
    repo=args.repo.resolve();output=args.output.resolve()
    require(not output.is_relative_to(repo),'Keep generated evidence outside the source tree')
    result=snapshot(repo,args.history.resolve(),args.layer)
    if args.check:
        require(json.loads(output.read_text('utf-8'))==result,'Source inventory mismatch')
    else:
        with output.open('x',encoding='utf-8',newline='\n') as stream:
            json.dump(result,stream,indent=2,ensure_ascii=False);stream.write('\n')
    print(result['layer'],result['tree'],result['file_count'],result['total_bytes'])


if __name__=='__main__':
    main()
