"""Offline adapter tests: no installation, model loading, audio synthesis or GUI."""
import hashlib
import json
from pathlib import Path
import sys
import tempfile
import types
import unittest
from unittest.mock import patch

import candidate_export
import candidate_layout
import voice_presets as presets


def parse(text):
    return text[:-1], text[-1]


with patch.dict(sys.modules, candidate_audio=types.SimpleNamespace(parse_pinyin=parse)):
    import candidate_sentences as contexts


class Offline(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name) / '离线样本'
        self.root.mkdir()
        mock = patch.object(contexts, 'readings', lambda c: {'行': ('xing2', 'hang2'), '型': ('xing2',)}.get(c, ()))
        mock.start()
        self.addCleanup(mock.stop)

    def test_alignment(self):
        args = ('xing2', '行', 'xing2', 1, lambda c, i: (c, 0))
        self.assertEqual(contexts.prepare_contexts(*args, lambda _: [('行与型', 2)]), [('行与型', 2, 'xing2')])
        self.assertIsNone(contexts.prepare_contexts(*args, lambda _: None))
        with self.assertRaises(ValueError):
            contexts.prepare_contexts(*args, lambda _: [('行与型', 1)])
        self.assertEqual(contexts.targets('行行', ('hang', '2'), 'hang2'), {0:'hang2', 1:'hang2'})

    def test_history_order_and_gaps(self):
        directory = self.root / '2026-xing-2'
        directory.mkdir()
        for index, duration in [('bad', 1), (9, 1), (10, -1), (11, 2)]:
            row = dict(index=index, kind='短句', text=f'{index}行', input_pinyin='xing2',
                       reading='xing2', target_index=len(str(index)), duration=duration)
            (directory / f'row-{index}.json').write_text(json.dumps(row), encoding='utf-8')
        defaults = [('型', 0, 'xing2')] * 3
        self.assertEqual(contexts.previous_contexts(self.root, ('xing','2'), defaults),
                         [('9行', 1, 'xing2'), defaults[1], ('11行', 2, 'xing2')])
        self.assertEqual(contexts.previous_contexts(self.root, ('xing','4'), defaults), defaults)

    def test_candidate_adapters(self):
        for module in (candidate_layout, candidate_export):
            original = '\n'.join(a for a, _ in module.PATCHES)
            upgraded = module.upgrade(original)
            self.assertEqual(module.upgrade(upgraded), upgraded)
            with self.assertRaises(ValueError):
                module.upgrade('unrelated UI')
        self.assertIn('target.open("xb")', upgraded)
        self.assertIn('source=Path(r["raw"])', upgraded)

    def test_preset_identity(self):
        path = self.root / 'source/indextts/infer_v2_5.py'
        path.parent.mkdir(parents=True)
        path.write_bytes(b'fixture')
        opts = ['cpu', False, False, False, False]
        self.assertEqual(presets.digest(path), hashlib.sha256(b'fixture').hexdigest())
        signature = presets.portable_signature(self.root, opts)
        self.assertTrue(presets.compatible(self.root, {'portable_signature':signature}, opts))
        path.write_bytes(b'different fixture')
        self.assertFalse(presets.compatible(self.root, {'portable_signature':signature}, opts))
        with self.assertRaises(ValueError):
            presets.read_preset(self.root, '../invalid')

    def test_preset_settings(self):
        meta = dict(schema=1, engine='IndexTTS-2.5', name='示例', created='fixture',
                    reference='reference.wav', options=['cpu', False, False, False, False])
        with patch.dict(sys.modules, studio_engine=types.SimpleNamespace(DEVICES=['cpu'])):
            presets.validate_meta(meta)
            for delta in (dict(name='\n'), dict(reference='reference../wrong.wav'), dict(options=['cpu',1,2,3,4])):
                with self.assertRaises(ValueError):
                    presets.validate_meta({**meta, **delta})

    def test_sources(self):
        folder = Path(__file__).parent
        for src in folder.glob('*.py'):
            compile(src.read_bytes(), str(src), 'exec')
        self.assertTrue((folder / 'wuzhongshengyou.png').read_bytes().startswith(b'\x89PNG\r\n\x1a\n'))
        self.assertTrue((folder / 'wuzhongshengyou.ico').read_bytes().startswith(b'\x00\x00\x01\x00'))


if __name__ == '__main__':
    unittest.main(verbosity=2)
