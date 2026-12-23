#!/usr/bin/env python3
"""Read-only catalog audit; emits JSON reports, never changes source/catalogs."""
import json,re,argparse
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
LIT=r'"((?:[^"\\]|\\.)*)"'
def cpp(value):
    try:return json.loads('"'+value+'"')
    except Exception:return value

def unescape(text):
    return re.sub(r'\\(.)',lambda m:{'n':'\n','r':'\r','t':'\t','\\':'\\'}.get(m[1],m[0]),text)

def catalog_data(catalog):
    lines=catalog.read_text(encoding='utf-8-sig').splitlines()
    header=lines[0].split('\t') if lines else []
    if header[:6]!=['key','zh-CN','zh-TW','ja-JP','ko-KR','en-US']:
        raise ValueError('Invalid translation header')
    rows={};duplicates=[];invalid=[];owners={}
    for line_no,line in enumerate(lines[1:],2):
        if not line.strip() or line.startswith('#'):continue
        cells=[unescape(x) for x in line.split('\t')]
        if len(cells)<6:invalid.append(line_no);continue
        row=dict(zip(header,cells));key=row['key']
        if not key:continue
        if key in rows:duplicates.append(key);continue
        if 'aliases' not in header:
            names=[row['zh-CN'],row['en-US']]
        else:
            try:
                names=json.loads(row.get('aliases') or '[]')
                if not isinstance(names,list) or any(not isinstance(x,str) for x in names):raise ValueError()
            except ValueError:
                invalid.append(line_no);names=[]
        row.setdefault('note','');row['aliases']=json.dumps(names,ensure_ascii=False,separators=(',',':'))
        rows[key]=row
        for name in names:
            if name:owners.setdefault(name,set()).add(key)
    resolved={key:key for key in rows}
    for name,keys in owners.items():resolved.setdefault(name,min(keys))
    conflicts={name:sorted(keys) for name,keys in owners.items() if len(keys)>1 and name not in rows}
    shadows={name:sorted(keys-{name}) for name,keys in owners.items() if name in rows and keys-{name}}
    return rows,resolved,duplicates,invalid,conflicts,shadows

def unique_aliases(catalog):
    """Return a lossless candidate, without rewriting the input or reordering rows."""
    rows,resolved,duplicates,invalid,conflicts,shadows=catalog_data(catalog)
    if duplicates or invalid or not rows:raise ValueError('Fix invalid rows before alias review')
    raw=catalog.read_bytes().decode('utf-8');lines=raw.splitlines(keepends=True)
    column=lines[0].rstrip('\r\n').split('\t').index('aliases')
    report=[]
    for alias in sorted(set(conflicts)|set(shadows)):
        winner=resolved[alias];others=sorted(set(conflicts.get(alias,shadows.get(alias,[])))-{winner})
        differing=[lang for lang in ('zh-CN','zh-TW','ja-JP','ko-KR','en-US') if any(rows[k][lang]!=rows[winner][lang] for k in others)]
        report.append(dict(alias=alias,owner=winner,removed=others,rule='explicit' if alias in rows else 'sorted',different_languages=differing))
    for i,line in enumerate(lines[1:],1):
        text=line.rstrip('\r\n');cells=text.split('\t')
        if len(cells)<=column or text.startswith('#'):continue
        key=unescape(cells[0]);names=json.loads(rows[key]['aliases'])
        kept=[name for name in names if name and resolved[name]==key]
        if names==kept:continue
        cells[column]=json.dumps(kept,ensure_ascii=False,separators=(',',':')).replace('\\','\\\\')
        lines[i]='\t'.join(cells)+line[len(text):]
    return ''.join(lines).encode('utf8'),report

def audit(catalog):
    keys,aliases,duplicates,invalid,conflicts,shadows=catalog_data(catalog)
    languages=['zh-CN','zh-TW','ja-JP','ko-KR','en-US']
    missing=[]
    for key,row in keys.items():
        blanks=[lang for lang in languages if not row.get(lang,'').strip()]
        if blanks:missing.append({'key':key,'missing':blanks,'row':row})
    src=(ROOT/'juce/src/I18n.cpp').read_text(encoding='utf-8')
    pattern=re.compile(r'\{\s*'+LIT+r'\s*,\s*\{\s*'+LIT+r'\s*,\s*'+LIT+r'\s*,\s*'+LIT+r'\s*,\s*'+LIT+r'\s*,\s*'+LIT+r'\s*\}\s*\}')
    embedded={cpp(m[0]):dict(zip(languages,[cpp(x) for x in m[1:]])) for m in pattern.findall(src)}
    absent=[{'key':key,'translations':value} for key,value in embedded.items() if key not in keys]
    requests={};pairs={}
    single=re.compile(r'(?<![\w.])(?:utf8|I18n::uiText|u|\w+\.text)\(\s*'+LIT+r'\s*\)')
    pair=re.compile(r'(?:materialText|(?:\b\w+\.)?tr|I18n::pairText)\(\s*'+LIT+r'\s*,\s*'+LIT)
    for path in sorted((ROOT/'juce/src').rglob('*')):
        if path.suffix not in ('.cpp','.h','.inc') or 'tests' in path.parts or path.name in ('I18n.cpp','UiLiterals.inc'):continue
        text=path.read_text(encoding='utf-8',errors='replace')
        for m in single.finditer(text):
            value=cpp(m.group(1))
            if value and value not in aliases:requests.setdefault(value,[]).append(f'{path.relative_to(ROOT)}:{text.count(chr(10),0,m.start())+1}')
        for m in pair.finditer(text):
            zh,en=map(cpp,m.groups())
            if en and en not in aliases:pairs.setdefault(en,{'zh-CN':zh,'en-US':en,'locations':[]})['locations'].append(f'{path.relative_to(ROOT)}:{text.count(chr(10),0,m.start())+1}')
    return dict(catalog=str(catalog),rows=len(keys),embedded_rows=len(embedded),duplicates=duplicates,invalid_lines=invalid,alias_conflicts=conflicts,explicit_key_shadows=shadows,missing_cells=missing,missing_embedded_keys=absent,unmapped_literal_requests=requests,unmapped_pairs=pairs)
if __name__=='__main__':
    p=argparse.ArgumentParser();p.add_argument('catalog',type=Path);p.add_argument('report',type=Path);args=p.parse_args()
    result=audit(args.catalog);args.report.parent.mkdir(parents=True,exist_ok=True);args.report.write_text(json.dumps(result,ensure_ascii=False,indent=2)+'\n',encoding='utf-8')
    print(json.dumps({k:(len(v) if isinstance(v,(list,dict)) else v) for k,v in result.items()},ensure_ascii=False,indent=2))
