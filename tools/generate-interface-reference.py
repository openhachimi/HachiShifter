"""Generate a source navigation inventory, not an ABI parser or runtime benchmark."""
from pathlib import Path
import argparse
import hashlib
import json
import re

ROOT = Path(__file__).resolve().parents[1]
SRC = ROOT / 'juce/src'
HEADERS = {
    'ProjectModel.h': 'ProjectModel',
    'AudioEngine.h': 'AudioEngine',
    'SampleSettings.h': 'SampleSettings',
    'AccompanimentTempo.h': 'AccompanimentTempoTask',
    'backend/AnalysisService.h': 'AnalysisService',
    'backend/RenderService.h': 'RenderService',
    'backend/UtauRenderer.h': 'UtauRenderer',
    'backend/NsfHifiganRenderer.h': 'NsfHifiganRenderer',
    'backend/DiffSingerRenderer.h': 'DiffSingerRenderer',
    'backend/McpServer.h': 'McpServer',
    'backend/LiveMcpBridge.h': 'LiveMcpBridge',
    'ProjectRecovery.h': 'ProjectRecovery',
    'CommunityDatasetIO.h': 'CommunityDatasetIO',
    'MaterialAnnotationSession.h': 'MaterialAnnotationSession',
    'MaterialPronunciationCatalog.h': 'MaterialPronunciationCatalog',
    'ProjectMaterialRegistration.h': 'ProjectMaterialRegistration',
    'OttoMaterialIO.h': 'OttoMaterialIO',
    'JapaneseAutoAnnotation.h': 'JapaneseAutoAnnotation',
    'backend/MelodyneImporter.h': 'MelodyneImporter',
    'backend/UstImporter.h': 'UstImporter',
    'backend/UstxImporter.h': 'UstxImporter',
    'backend/Mld3Renderer.h': 'Mld3Renderer',
    'backend/Mld5Renderer.h': 'Mld5Renderer',
    'backend/WorldRenderer.h': 'WorldRenderer',
    'backend/WcsNativeRenderer.h': 'WcsNativeRenderer',
    'backend/JapanesePhonemeAsr.h': 'JapanesePhonemeAsr',
    'backend/TifaJapaneseAligner.h': 'TifaJapaneseAligner',
    'I18n.h': 'I18n',
    'NativeMaterialWaveformEditor.h': 'NativeMaterialWaveformEditor',
    'OtoWaveformEditorComponent.h': 'OtoWaveformEditorComponent',
    'MainComponent.h': 'MainComponent',
    'PianoRollComponent.h': 'PianoRollComponent',
}

def mask_comments(text):
    return re.sub(r'//[^\n]*|/\*[\s\S]*?\*/',
                  lambda m: re.sub(r'[^\n]', ' ', m[0]), text)

def methods(text, cls):
    clean = mask_comments(text)
    start = re.search(r'\bclass\s+' + cls + r'\b[^;{]*\{', clean).end()
    i = begin = start
    depth, parens, public = 1, 0, False
    found = []
    def record(end):
        raw = clean[begin:end].strip()
        if not public or re.match(r'(?:struct|class|enum|using|typedef)\b', raw):
            return
        raw = re.sub(r'\[\[.*?\]\]', '', raw, flags=re.S).strip()
        match = re.search(r'(~?[A-Za-z_]\w*)\s*\(', raw)
        if not match:
            return
        name = match[1]
        if name in {'function', 'decltype', 'sizeof', 'if', 'for'}:
            return
        pos = begin + len(clean[begin:end]) - len(clean[begin:end].lstrip())
        found.append(dict(name=name, line=text.count('\n', 0, pos)+1,
                          signature=' '.join(raw.split())))
    while i < len(clean) and depth:
        if depth == 1 and parens == 0:
            access = re.match(r'(public|private|protected)\s*:', clean[i:])
            if access:
                public = access[1] == 'public'
                i += access.end(); begin = i
                continue
        c = clean[i]
        if depth == 1:
            if c == '(':
                parens += 1
            elif c == ')':
                parens -= 1
            elif c == ';' and parens == 0:
                record(i); begin = i+1
            elif c == '{' and parens == 0:
                record(i)
        if c == '{':
            depth += 1
        elif c == '}':
            depth -= 1
            if depth == 1 and parens == 0:
                begin = i+1
        i += 1
    return found

def link(rel, line):
    return f'[{rel}:{line}](../juce/src/{rel}#L{line})'

def esc(text):
    return text.replace('|', '\\|').replace('\n', ' ')

def inline_commands(main):
    clean = mask_comments(main)
    test = r'arguments\[0\]\s*==\s*"(--[a-z][a-z0-9-]*)"'
    guard = re.compile(r'\bif\s*\(\s*(?:(?:arguments\.size\(\)\s*(==|>=|>)\s*(\d+)|!\s*arguments\.isEmpty\(\))\s*&&\s*)?'
                       r'\(?\s*((?:arguments\[0\]\s*==\s*"--[a-z0-9-]+"\s*(?:\|\|\s*)?)+)')
    entries = {}
    for m in guard.finditer(clean):
        count = int(m[2] or 1) + int(m[1]=='>')
        body = re.match(r'\s*\)+\s*\{\s*setApplicationReturnValue\(\s*arguments\.size\(\)\s*>=\s*(\d+)\s*&&',clean[m.end():m.end()+200])
        # An unguarded comparison inside another dispatch (e.g. OTTO folder
        # migration) selects an implementation, not a second registration.
        if not m[1] and 'isEmpty' not in m[0] and not body: continue
        if body: count = max(count,int(body[1]))
        for name in re.findall(test,m[3]):
            if name in entries: raise ValueError('Duplicate command: '+name)
            position = m.start(3) + m[3].index('"'+name+'"')
            entries[name] = dict(file='Main.cpp',line=clean.count('\n',0,position)+1,
                                 min_args=count-1,exact=m[1]=='==')
    missing = set(re.findall(test,clean))-entries.keys()
    if not entries or missing: raise ValueError(f'Unindexed command guards: {sorted(missing)}')
    return dict(sorted(entries.items()))

def delegated_commands():
    entries = {}
    for rel in ('NativeAutoMaterialDiagnostics.cpp','NativeSeamDiagnostics.cpp','backend/Mld3SourceFrontend.cpp'):
        text = mask_comments((SRC/rel).read_text(encoding='utf-8-sig',errors='surrogateescape'))
        for m in re.finditer(r'\b(?:arguments|args)\[0\]\s*(?:==|!=)\s*"(--[a-z0-9-]+)"|\{\s*"(--smoke-[a-z0-9-]+)"\s*,\s*run\w+',text):
            name=m[1] or m[2]
            if name.startswith('--mld3-frontend-') and rel!='backend/Mld3SourceFrontend.cpp':continue
            if name in entries and name in ('--prepare-native-auto-material-library','--build-native-compatible-variants'):continue
            if name in entries:raise ValueError('Duplicate delegated command: '+name)
            exact=False
            if m[2]: minimum=1
            elif name=='--build-native-compatible-variants':minimum=6
            else:
                guard=re.search(r'(?:arguments\.size\(\)|args\.size\(\)|argc|count)\s*(<|!=)\s*(\d+)',text[m.end():m.end()+450])
                if not guard:raise ValueError('Review delegated guard: '+name)
                minimum=int(guard[2])-1;exact=guard[1]=='!='
            entries[name]=dict(file=rel,line=text.count('\n',0,m.start())+1,min_args=minimum,exact=exact)
    return entries

def generate(verify=False):
    out = ['# 实际接口声明清单（自动生成）', '',
           '配套解读：[功能主入口与架构审计](AI_INTERFACE_ARCHITECTURE.md)。', '',
           f'这是源文件导航，不是承诺稳定的公共 SDK。仅枚举下列 {len(HEADERS)} 个边界类的公开方法，'
           '不把 private 函数、UI 回调、纯计算辅助函数或每个第三方函数算作产品接口。'
           '重载各列一行；诊断接口单独标记。源码行号为生成时位置。', '',
           '生成命令：`python -B tools/generate-interface-reference.py`，追加 `--verify-index` 只读核验。词法提取不是 C++ 编译器，'
           '不能用条目数证明所有业务路径正确；新增边界类时需更新脚本 HEADERS。', '']
    inventory = {}
    for rel, cls in HEADERS.items():
        rows = methods((SRC/rel).read_text(encoding='utf-8-sig'), cls)
        if not rows: raise ValueError('No public declarations: '+rel)
        inventory[cls] = rows
        out += [f'## {cls}（{len(rows)} 个声明）', '', '| 实际签名 | 类型 | 定义入口 |', '| --- | --- | --- |']
        for row in rows:
            kind = '诊断' if row['name'].startswith('diagnostic') else '生命周期' if row['name'].lstrip('~') == cls else '业务／适配'
            out.append(f"| `{esc(row['signature'])}` | {kind} | {link(rel, row['line'])} |")
        out.append('')
    out += ['## MCP 命令目录', '',
            'Headless 命令来自 `McpServer::diagnosticTools`；Live 复用它并叠加窗口命令，'
            '并非两套完整独立业务实现。Live 写操作另有 expected_revision、会话和草稿提交约束。'
            '字段类型／必填项以链接处 schema 为准；不是所有 GUI 功能都有 MCP 命令。', '',
            '| 命令 | 注册位置 | 源码描述 |', '| --- | --- | --- |']
    commands = {}
    for rel, prefix in [('backend/McpServer.cpp', 'makeTool'), ('MainComponentMcp.cpp', 'add')]:
        text = (SRC/rel).read_text(encoding='utf-8-sig')
        for m in re.finditer(r'\b'+prefix+r'\(\s*"([\w_]+)"\s*,\s*"([^"\n]*)"', text):
            name, description = m[1], m[2]
            line = text.count('\n', 0, m.start())+1
            commands[name] = dict(file=rel, line=line, description=description)
        if prefix == 'add':
            line = next(i for i, s in enumerate(text.splitlines(), 1) if 'for(const auto* name:{"hamood_preview"' in s)
            for name, desc in [('hamood_preview', '只读预览和声方案'), ('hamood_generate', '生成独立和声轨道，一次撤销')]:
                commands[name] = dict(file=rel, line=line, description=desc)
    live = json.loads((ROOT/'docs/mcp-live-tools.json').read_text(encoding='utf-8'))
    names = {t['name'] for t in live}
    if len(names)!=len(live) or names != commands.keys():
        raise ValueError(f'MCP catalog mismatch: {sorted(names ^ commands.keys())}')
    for name, row in commands.items():
        out.append(f"| `{name}` | {link(row['file'],row['line'])} | {esc(row['description'])} |")
    out += ['', '## 内联命令入口', '',
            '参数数目不计命令本身，为主程序及委托分支的静态数量条件，不保证输入有效。'
            '不含附加开关；不是运行通过清单，调用前仍须核对源码及副作用。', '',
            '| 命令 | 参数条件 | 分支位置 |', '| --- | --- | --- |']
    main = (SRC/'Main.cpp').read_text(encoding='utf-8-sig')
    entries = inline_commands(main)
    entries.pop('--list-commands')  # Discovery is not a runnable test case.
    delegated=delegated_commands()
    if entries.keys() & delegated.keys():raise ValueError('Overlapping dispatch: '+str(entries.keys() & delegated.keys()))
    entries=dict(sorted({**entries,**delegated}.items()))
    generated='// Generated by tools/generate-interface-reference.py; do not edit.\n'+''.join(
        f'{{"{name}", {row["min_args"]}, {str(row["exact"]).lower()}}},\n' for name,row in entries.items())
    table=SRC/'ApplicationCommandIndex.inc'
    if not table.exists() or table.read_bytes()!=generated.encode('utf8'):
        if verify:raise SystemExit('Stale command table; regenerate and rebuild')
        table.write_bytes(generated.encode('utf8'))
    flags = {name:row['line'] for name,row in entries.items()}
    for flag, row in entries.items():
        count = ('恰好 ' if row['exact'] else '至少 ') + str(row['min_args'])
        out.append(f'| `{flag}` | {count} | {link(row["file"],row["line"])} |')
    files = sorted((p for p in SRC.rglob('*') if p.suffix in {'.h','.cpp','.inc'} and 'tests' not in p.relative_to(SRC).parts and 'Smoke' not in p.name),key=lambda p:p.as_posix())
    metrics = []
    for p in files:
        data = p.read_bytes()
        metrics.append(dict(file=p.relative_to(ROOT).as_posix(), lines=len(data.splitlines()), bytes=len(data), sha256=hashlib.sha256(data).hexdigest()))
    out += ['', '## 范围与静态体量', '',
            f'扫描自有 `juce/src` 非测试 `.h/.cpp/.inc`：{len(metrics)} 个文件，'
            f'{sum(r["lines"] for r in metrics):,} 行（包括注释和空行）。不含 juce/third_party、tests 和名称带 Smoke 的包含单元。', '',
            '| 文件 | 行数 |', '| --- | --- |']
    for row in sorted(metrics, key=lambda r:r['lines'], reverse=True)[:15]:
        out.append(f'| [{row["file"]}](../{row["file"]}) | {row["lines"]:,} |')
    out += ['', '完整扫描指纹及接口条目：[interface-audit-inventory.json](interface-audit-inventory.json)。'
            '行数用于导航和识别职责集中，不是性能或质量评分。', '']
    data = dict(scope='source-navigation-not-runtime-benchmark', interfaces=inventory, mcp=commands, main_flags=flags, application_commands=entries, source_files=metrics)
    for filename, content in [('AI_API_REFERENCE.md','\n'.join(out)),('interface-audit-inventory.json',json.dumps(data,ensure_ascii=False,indent=2)+'\n')]:
        path=ROOT/'docs'/filename
        if verify:
            if path.read_text(encoding='utf8')!=content:raise SystemExit('Stale interface index: '+filename)
        else:path.write_text(content,encoding='utf8',newline='\n')
    print(json.dumps(dict(classes=len(inventory), declarations=sum(map(len,inventory.values())), project_model=len(inventory['ProjectModel']), mcp=len(commands), main_flags=len(flags), source_files=len(metrics), source_lines=sum(r['lines'] for r in metrics))))

if __name__ == '__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--verify-index',action='store_true')
    generate(parser.parse_args().verify_index)
