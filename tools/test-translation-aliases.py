"""Offline synthetic catalog contracts; no installed translations are opened."""
from pathlib import Path
import runpy
from tempfile import TemporaryDirectory

tools=runpy.run_path(str(Path(__file__).with_name('audit-ui-translations.py')))
read=tools['catalog_data']
header='key\tzh-CN\tzh-TW\tja-JP\tko-KR\ten-US'
with TemporaryDirectory() as folder:
    path=Path(folder)/'test.tsv'
    path.write_text(header+'\tnote\taliases\n# ignored\n\n'
                    'z\t新\t繁\t日\t韓\tEdited\t\t["shared","a"]\n'
                    'a\t甲\t乙\t日\t韓\tA\t\t["shared","old"]\n'
                    'a\tduplicate\tB\tC\tD\tE\t\t[]\n'
                    'bad\tA\tB\tC\tD\tE\t\twrong\n'
                    'q\\x\tA\tB\tC\tD\tE\t\t[]\n',encoding='utf8')
    rows,aliases,duplicates,invalid,conflicts,shadows=read(path)
    assert len(rows)==4 and rows['a']['zh-CN']=='甲' and duplicates==['a'] and invalid==[7]
    assert aliases['a']==aliases['old']==aliases['shared']=='a' and 'Edited' not in aliases
    assert conflicts=={'shared':['a','z']} and shadows=={'a':['z']} and r'q\x' in rows
    path.write_text(header+'\nlegacy\t旧\t舊\t日\t韓\tOld\n',encoding='utf8')
    assert read(path)[1]=={'legacy':'legacy','旧':'legacy','Old':'legacy'}
    path.write_text(header+'\tnote\taliases\n'
                    'z\t后段\t後段\t後の素材\t뒤 소재\tLater\t\t["shared","a","kept"]\n'
                    'a\t稍后\t稍後\t後で\t나중에\tLater\t\t["shared"]\n',encoding='utf8')
    candidate,report=tools['unique_aliases'](path)
    assert len(report)==2 and all(x['owner']=='a' and len(x['different_languages'])==4 for x in report)
    before=read(path)[1];path.write_bytes(candidate)
    assert read(path)[1]==before and before['kept']=='z' and read(path)[4:]==({},{})
    assert tools['unique_aliases'](path)==(candidate,[])
print('alias contracts passed')
