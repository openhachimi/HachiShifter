"""Read an existing offline Windows CMake cache; never configure, fetch, or load DLLs."""
import argparse
import hashlib
from pathlib import Path
import re
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[1]
SNAPSHOT = ROOT / 'docs/external-inputs.tsv'
PACKAGES = {
    'JUCE': ('8.0.8', 'CMakeLists.txt', ['LICENSE.md',
             'modules/juce_audio_processors/format_types/VST3_SDK/LICENSE.txt',
             'modules/juce_core/zip/zlib/LICENSE', 'modules/juce_graphics/image_formats/pnglib/LICENSE',
             'modules/juce_graphics/unicode/sheenbidi/LICENSE']),
    'YAML_CPP': ('0.8.0', 'CMakeLists.txt', ['LICENSE']),
    'ONNXRUNTIME': ('1.22.0', 'Microsoft.ML.OnnxRuntime.DirectML.nuspec', ['LICENSE','ThirdPartyNotices.txt']),
    'DIRECTML_RUNTIME': ('1.15.4', 'Microsoft.AI.DirectML.nuspec', ['LICENSE.txt','LICENSE-CODE.txt','ThirdPartyNotices.txt']),
}
BINARIES = {
    'ONNXRUNTIME': ['runtimes/win-x64/native/onnxruntime.dll','runtimes/win-x64/native/onnxruntime_providers_shared.dll'],
    'DIRECTML_RUNTIME': ['bin/x64-win/DirectML.dll'],
}


def fingerprint(path):
    if not path.is_file() or not path.stat().st_size:
        raise ValueError(f'Missing or empty dependency: {path}')
    sha = hashlib.sha256()
    with path.open('rb') as stream:
        for block in iter(lambda:stream.read(1024*1024), b''):
            sha.update(block)
    return sha.hexdigest()


def inventory(build, output):
    # Windows toolchain comments can be in a system code page. Only decode
    # relevant fields, never silently replace bytes in a dependency path.
    raw=(build/'CMakeCache.txt').read_bytes()
    cache={k.decode('ascii'):v.decode('utf-8') for k,v in re.findall(
        rb'^(CMAKE_HOME_DIRECTORY|FETCHCONTENT_FULLY_DISCONNECTED|FETCHCONTENT_SOURCE_DIR_\w+|HACHI_ENABLE_ONNX_ANALYSIS):\w+=([^\r\n]*)',raw,re.M)}
    if Path(cache['CMAKE_HOME_DIRECTORY']).resolve() != (ROOT/'juce').resolve():
        raise ValueError('CMake cache belongs to another source tree')
    if cache['FETCHCONTENT_FULLY_DISCONNECTED']!='ON' or cache['HACHI_ENABLE_ONNX_ANALYSIS']!='ON':
        raise ValueError('Expected the offline ONNX build profile')
    cmake=(ROOT/'juce/CMakeLists.txt').read_text('utf-8')
    rows=['dependency\tversion\trole\trelative_path\tsha256']
    for name,(version,metadata,notices) in PACKAGES.items():
        directory=Path(cache['FETCHCONTENT_SOURCE_DIR_'+name])
        if not directory.is_absolute() or not directory.is_dir():
            raise ValueError(f'Expected absolute offline source for {name}')
        marker={'JUCE':'GIT_TAG ','YAML_CPP':'refs/tags/','ONNXRUNTIME':'set(HACHI_ORT_VERSION "','DIRECTML_RUNTIME':'Microsoft.AI.DirectML/'}[name]
        if marker+version not in cmake:raise ValueError(f'Changed CMake version for {name}')
        if metadata.endswith('.nuspec'):
            meta=ET.parse(directory/metadata).find('{*}metadata')
            if (meta.findtext('{*}id')!=Path(metadata).stem or meta.findtext('{*}version')!=version
                    or meta.findtext('{*}license')!=notices[0]):
                raise ValueError(f'Package metadata mismatch for {name}')
            if name=='ONNXRUNTIME' and not any(item.get('id')=='Microsoft.AI.DirectML' and item.get('version')==PACKAGES['DIRECTML_RUNTIME'][0] for item in meta.iter()):
                raise ValueError('DirectML dependency version mismatch')
        elif f'project({name} VERSION {version} ' not in (directory/metadata).read_text('utf-8'):
            raise ValueError(f'Unexpected project version for {name}')
        for role,paths in [('metadata',[metadata]),('notice',notices),('runtime',BINARIES.get(name,[]))]:
            for relative in paths:
                digest=fingerprint(directory/relative)
                if role=='runtime' and fingerprint(output/Path(relative).name)!=digest:
                    raise ValueError(f'Runtime copy mismatch: {relative}')
                rows.append('\t'.join((name,version,role,relative,digest)))
    return '\n'.join(rows)+'\n'


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('build',type=Path)
    parser.add_argument('output',type=Path,help='Isolated application output directory')
    parser.add_argument('--write',action='store_true',help='Record reviewed dependency fingerprints')
    args=parser.parse_args()
    report=inventory(args.build,args.output)
    if args.write:SNAPSHOT.write_text(report,encoding='utf8',newline='\n')
    if not SNAPSHOT.is_file() or SNAPSHOT.read_text('utf8')!=report:
        raise SystemExit('External inputs changed: review before refreshing the snapshot')
    print('Verified 4 offline package versions, 11 notices and 3 runtime copies')
