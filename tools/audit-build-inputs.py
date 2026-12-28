"""Offline source and notice inventory. Never configure, fetch, build or install."""
import argparse
import hashlib
from pathlib import Path
import re

ROOT = Path(__file__).resolve().parents[1]
JUCE = ROOT / 'juce'
LICENSE_ROOTS = ['juce/third_party', 'juce/assets', 'juce/engines', 'third_party', 'tools/hamood_audio']


def inventory():
    cmake = (JUCE / 'CMakeLists.txt').read_text('utf-8')
    sources = set(re.findall(r'^\s*((?:src|third_party)/[\w./+-]+\.(?:h|hpp|inc|c|cpp|mm))\s*\)?\s*$', cmake, re.M))
    required = {'src/backend/'+name+'.cpp' for name in ('Mld5Renderer','Mld3Renderer','Mld3SourceFrontend',
                'WcsNativeRenderer','WcsNonLoopFeatures','NsfHifiganRenderer','DiffSingerRenderer')}
    required.update({'src/backend/PsolaRenderer.cpp', 'src/backend/PsolaRenderer.h'})
    if not required <= sources:
        raise ValueError(f'Missing build sources: {required-sources}')
    if 'llsm2renderer' in cmake.lower() or any((JUCE/'src/backend').glob('Llsm2Renderer.*')):
        raise ValueError('Standalone renderer returned: Llsm2Renderer')
    if (ROOT/'reverse').exists():
        raise ValueError('Excluded research tree returned')
    for dep in ('world','ciglet','libllsm2','wcs_k0','wcs_k1','mld5-re'):
        if f'add_subdirectory(third_party/{dep}' not in cmake:
            raise ValueError('Missing subdirectory: '+dep)
        sources.add(f'third_party/{dep}/CMakeLists.txt')
    for unit in ('WcsNativeRenderer','WcsNonLoopFeatures'):
        if '#include <llsm.h>' not in (JUCE/f'src/backend/{unit}.cpp').read_text('utf-8'):
            raise ValueError('Review shared analysis dependency: '+unit)
    for target in ('llsm','hachi_mld5_re','hachi_wcs_k0','hachi_wcs_k1','world::core'):
        if not re.search(r'^\s*'+re.escape(target)+r'\s*$',cmake,re.M):
            raise ValueError('Missing link target: '+target)
    mld = (JUCE/'third_party/mld5-re/CMakeLists.txt').read_text('utf-8')
    if any(flag not in config for config in (cmake,mld) for flag in ('/fp:strict','-fno-fast-math','-ffp-contract=off')):
        raise ValueError('Review MLD5 floating point options')
    sources.update('third_party/mld5-re/'+p for p in re.findall(r'src/[\w./]+\.cpp',mld))
    sources.add('third_party/mld3-melodic/m3_periodic_renderer.h')
    entries = {'juce/'+p:'build' for p in sources}
    entries['LICENSE']='notice'
    for directory in LICENSE_ROOTS:
        for p in (ROOT/directory).rglob('*'):
            if p.is_file() and re.search(r'license|notice|copying',p.name,re.I):
                entries[p.relative_to(ROOT).as_posix()]='notice'
    for path in ('juce/third_party/wcs_native/NOTICE.md','juce/third_party/wcs_k1/LICENSE-GPL-3.0.txt',
                 'juce/third_party/time_handles/LICENSE','juce/third_party/libllsm2/LICENSE',
                 'tools/hamood_audio/licenses/UVR-NOTICE.txt','tools/hamood_audio/vendor/BTC-ISMIR19/LICENSE',
                 'third_party/hifisampler/LICENSE','third_party/openutau/LICENSE.txt'):
        if path not in entries:raise ValueError('Missing notice: '+path)
    for path in ('tools/hamood_audio/kara2.py','tools/hamood_audio/worker.py','tools/hamood_audio/tempo_worker.py',
                 'juce/third_party/ciglet/readme.md','juce/CMakeLists.txt','resources/lang/translations.tsv'):
        entries[path]='support'
    rows=['kind\tpath\tsha256']
    for path,kind in sorted(entries.items()):
        content=(ROOT/path).read_bytes()
        if not content:raise ValueError('Empty input: '+path)
        rows.append(f'{kind}\t{path}\t{hashlib.sha256(content).hexdigest()}')
    return '\n'.join(rows)+'\n'


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--write',action='store_true',help='Refresh the reviewed source snapshot')
    args=parser.parse_args();target=ROOT/'docs/build-inputs.tsv';report=inventory()
    if args.write:target.write_text(report,encoding='utf8',newline='\n')
    if not target.is_file() or target.read_text('utf8')!=report:
        raise SystemExit('Inventory changed. Review the diff, then refresh with --write.')
    for kind in ('build','notice','support'):print(kind,report.count('\n'+kind+'\t'))
