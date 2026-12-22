"""Build portable Windows packages using the version source in packaging/profiles.json.

python tools/package-windows-profiles.py --runtime PATH --output PATH [--dry-run]
Default builds both full and light; source runtime is never modified.
"""
import argparse
import datetime
import fnmatch
import hashlib
import json
from pathlib import Path
import re
import zipfile
import ctypes
import sys

ROOT = Path(__file__).resolve().parents[1]

def inventory(runtime, policy, profile):
    omitted = [r['path'].casefold().rstrip('/') for r in policy['exclude_components_in_light']] if profile == 'light' else []
    required = policy['required_in_both'] + (policy['required_in_full'] if profile == 'full' else [])
    for rel in required:
        if not (runtime / rel).is_file():
            raise ValueError(f'{profile}: missing required component {rel}')
    allowed_roots = {p.split('/')[1].casefold() for p in policy['preserve_model_roots']}
    allowed_roots.update(r['path'].split('/')[1].casefold() for r in policy['exclude_components_in_light'] if r['path'].startswith('models/'))
    for child in (runtime / 'models').iterdir():
        if child.is_dir() and child.name.casefold() not in allowed_roots:
            raise ValueError(f'Classify new model directory in packaging/profiles.json first: {child.name}')
    files=[]
    for p in sorted(runtime.rglob('*')):
        if not p.is_file(): continue
        rel=p.relative_to(runtime).as_posix()
        parts=p.relative_to(runtime).parts
        if parts[0].casefold() in policy['exclude_directory_names']: continue
        if any(part.casefold() in ['__pycache__','.git'] for part in parts[:-1]): continue
        if any(fnmatch.fnmatch(p.name.casefold(), pattern.casefold()) for pattern in policy['exclude_file_patterns']): continue
        if any(rel.casefold()==x or rel.casefold().startswith(x+'/') for x in omitted): continue
        if p.is_symlink(): raise ValueError(f'Unexpected symlink: {p}')
        files.append((p,rel))
    included={rel.casefold() for _,rel in files}
    if any(rel.casefold() not in included for rel in required): raise ValueError('Policy excluded required components')
    return files

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--runtime',required=True,type=Path)
    parser.add_argument('--output',required=True,type=Path)
    parser.add_argument('--profile',choices=['both','full','light'],default='both')
    parser.add_argument('--dry-run',action='store_true')
    args=parser.parse_args()
    runtime=args.runtime.resolve();out=args.output.resolve()
    if out==runtime or runtime in out.parents: raise ValueError('Output must be outside runtime')
    policy_path=ROOT/'packaging/profiles.json'
    policy=json.loads(policy_path.read_text(encoding='utf-8'))
    version=re.search(r'project\(HachiShifterNext VERSION ([\d.]+)',(ROOT/policy['version_source']).read_text(encoding='utf-8')).group(1)
    if sys.platform=='win32':
        dll=ctypes.windll.version
        path=str(runtime/'HachiShifter Next.exe')
        size=dll.GetFileVersionInfoSizeW(path,None)
        if not size: raise ValueError('Cannot read EXE version resource')
        data=ctypes.create_string_buffer(size)
        if not dll.GetFileVersionInfoW(path,0,size,data): raise ValueError('Invalid EXE version resource')
        ptr=ctypes.c_void_p();length=ctypes.c_uint()
        if not dll.VerQueryValueW(data,'\\',ctypes.byref(ptr),ctypes.byref(length)): raise ValueError('Missing fixed version info')
        words=ctypes.cast(ptr,ctypes.POINTER(ctypes.c_uint32))
        actual=(words[2]>>16,words[2]&65535,words[3]>>16,words[3]&65535)
        expected=tuple(map(int,version.split('.')))
        if actual[:len(expected)]!=expected: raise ValueError(f'EXE {actual} differs from CMake {version}')
    profiles=policy['profiles'] if args.profile=='both' else [args.profile]
    plans=[(profile,inventory(runtime,policy,profile)) for profile in profiles]
    out.mkdir(parents=True,exist_ok=True)
    summaries=[]
    for profile,files in plans:
        name=f'HachiShifter-{version}-Windows-x64-{profile}-{datetime.date.today():%Y%m%d}'
        target=out/(name+'.zip')
        if target.exists() and not args.dry_run: raise FileExistsError(target)
        summary=dict(version=version,profile=profile,files=len(files),uncompressed_bytes=sum(p.stat().st_size for p,_ in files),policy_sha256=hashlib.sha256(policy_path.read_bytes()).hexdigest())
        if not args.dry_run:
            # Exclusive creation: an existing release is never truncated.
            with zipfile.ZipFile(target,'x',compression=zipfile.ZIP_DEFLATED,compresslevel=6,allowZip64=True) as z:
                manifest=[]
                for p,rel in files:
                    if rel == 'engines/hamood/runtime.json':
                        config=json.loads(p.read_text(encoding='utf-8-sig'))
                        config['python']='../python/python.exe'
                        payload=(json.dumps(config,ensure_ascii=False,indent=2)+'\n').encode('utf-8')
                        z.writestr(name+'/'+rel,payload)
                        size,digest=len(payload),hashlib.sha256(payload).hexdigest()
                    else:
                        z.write(p,name+'/'+rel)
                        with p.open('rb') as source:
                            size,digest=p.stat().st_size,hashlib.file_digest(source,'sha256').hexdigest()
                    manifest.append(dict(path=rel,bytes=size,sha256=digest))
                summary['uncompressed_bytes']=sum(entry['bytes'] for entry in manifest)
                info=dict(summary,files=manifest,omitted_components=policy['exclude_components_in_light'] if profile=='light' else [])
                z.writestr(name+'/package-manifest.json',json.dumps(info,ensure_ascii=False,indent=2))
                z.writestr(name+'/packaging-profiles.json',policy_path.read_bytes())
                z.writestr(name+'/PACKAGE-README.txt',f'HachiShifter {version} — {profile}\n启动 HachiShifter Next.exe。\n'+('完整版包含日语 ASR/TIFA、伴奏分析模型，以及“无中生有”的插件入口和安装工具。IndexTTS 工作台需独立部署。\n' if profile=='full' else '轻量版保留调音、分段、音高分析与合成引擎；不含“无中生有”插件、日语 ASR/TIFA、伴奏节拍/和弦/分离模型。\n需要日语标注时，可从同版本完整版复制 models/japanese_annotation，或在日语标注窗口选择完整模型目录。\n')+'日语标注入口：文件菜单，或素材文件夹/录音右键。先预览，再确认保存。\n各模型许可见对应目录；仅包括随软件配布的组件，不包括用户个人音源。\n')
            with zipfile.ZipFile(target) as z:
                bad=z.testzip()
                if bad: raise ValueError(f'Archive integrity failure: {bad}')
            summary.update(archive=str(target),compressed_bytes=target.stat().st_size,sha256=hashlib.file_digest(target.open('rb'),'sha256').hexdigest())
        summaries.append(summary)
        print(json.dumps(summary,ensure_ascii=False),flush=True)
    (out/('profiles-dry-run.json' if args.dry_run else 'profiles-release.json')).write_text(json.dumps(summaries,ensure_ascii=False,indent=2),encoding='utf-8')

if __name__=='__main__': main()
