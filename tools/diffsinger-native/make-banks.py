"""Synthetic DiffSinger voicebanks for the native/reference comparison.

Not a voice: random but fixed weights, wired so that every model input changes
the output. Test environment only (needs the `onnx` package).

usage: make-banks.py <bridge folder> <real vocoder.onnx> <new output folder>
"""
import json, sys
from pathlib import Path
import numpy as np
import onnx
from onnx import TensorProto as T, helper as h, numpy_helper as nh

bridge, vocoder, out = map(Path, sys.argv[1:4])
sys.path.insert(0, str(bridge / 'pronunciation-data'))
from pypinyin import pinyin_dict
from pypinyin.style._utils import replace_symbol_to_no_symbol
out.mkdir(parents=True)
H = 16


class Graph:
    def __init__(self, seed):
        self.nodes, self.inits, self.inputs, self.outputs = [], [], [], []
        self.rng, self.count = np.random.default_rng(seed), 0

    def name(self):
        self.count += 1
        return f't{self.count}'

    def const(self, value, dtype=np.float32):
        n = self.name()
        self.inits.append(nh.from_array(np.asarray(value, dtype), n))
        return n

    def weight(self, *shape, scale=.3):
        return self.const(self.rng.normal(0, scale, shape))

    def input(self, name, kind, shape):
        self.inputs.append(h.make_tensor_value_info(name, kind, shape))
        return name

    def op(self, kind, *inputs, **attrs):
        n = self.name()
        self.nodes.append(h.make_node(kind, list(inputs), [n], **attrs))
        return n

    def output(self, value, name, kind=T.FLOAT):
        self.nodes.append(h.make_node('Identity', [value], [name]))
        shape = [None] * (3 if name in ('encoder_out', 'mel') else 2)
        self.outputs.append(h.make_tensor_value_info(name, kind, shape))

    def real(self, value):
        return self.op('Cast', value, to=T.FLOAT)

    def column(self, value):  # [1,T] -> [1,T,1]
        return self.op('Unsqueeze', self.real(value), self.const([2], np.int64))

    def mix(self, base, value, scale=1.):  # add a learned projection of a [1,T] condition
        scaled = self.op('Mul', self.column(value), self.const([scale]))
        return self.op('Add', base, self.op('MatMul', scaled, self.weight(1, H)))

    def scalar(self, base, value, scale):  # sampling settings must matter too
        return self.op('Add', base, self.op('Mul', self.real(value), self.const([scale])))

    def frames(self, durations, like):  # length regulator: phoneme index of each frame
        length = self.op('Gather', self.op('Shape', like), self.const(1, np.int64))
        axis = self.op('Range', self.const(0, np.int64), length, self.const(1, np.int64))
        ends = self.op('CumSum', self.op('Squeeze', durations, self.const([0], np.int64)), self.const(0, np.int64))
        passed = self.op('GreaterOrEqual', self.op('Unsqueeze', axis, self.const([1], np.int64)), ends)
        return self.op('ReduceSum', self.op('Cast', passed, to=T.INT64), self.const([1], np.int64), keepdims=0)

    def save(self, path):
        model = h.make_model(h.make_graph(self.nodes, 'g', self.inputs, self.outputs, self.inits), opset_imports=[h.make_opsetid('', 17)])
        model.ir_version = 9
        onnx.checker.check_model(model)
        path.parent.mkdir(parents=True, exist_ok=True)
        onnx.save(model, str(path))


def linguistic(path, tokens, seed, words, languages):
    g = Graph(seed)
    ids = g.input('tokens', T.INT64, [1, 'n'])
    x = g.op('Gather', g.weight(tokens, H), ids)
    if words:
        div, dur = g.input('word_div', T.INT64, [1, 'w']), g.input('word_dur', T.INT64, [1, 'w'])
        ratio = g.op('Div', g.real(dur), g.real(div))
        index = g.op('Unsqueeze', g.frames(div, ids), g.const([0], np.int64))
        x = g.mix(x, g.op('GatherElements', ratio, index, axis=1), .02)
    else:
        x = g.mix(x, g.input('ph_dur', T.INT64, [1, 'n']), .02)
    if languages:
        x = g.op('Add', x, g.op('Gather', g.weight(8, H), g.input('languages', T.INT64, [1, 'n'])))
    g.output(g.op('Tanh', x), 'encoder_out')
    g.output(g.op('Equal', ids, g.const([0], np.int64)), 'x_masks', T.BOOL)
    g.save(path)


def encoder(g):
    x = g.input('encoder_out', T.FLOAT, [1, 'n', H])
    masks = g.input('x_masks', T.BOOL, [1, 'n'])
    return g.op('Mul', x, g.op('Unsqueeze', g.op('Sub', g.const([1.]), g.real(masks)), g.const([2], np.int64)))


def expand(g, x, durations, like):
    index = g.frames(durations, like)
    return g.op('Unsqueeze', g.op('Gather', g.op('Squeeze', x, g.const([0], np.int64)), index), g.const([0], np.int64))


def duration(path, seed, speakers):
    g = Graph(seed)
    x = encoder(g)
    x = g.mix(x, g.input('ph_midi', T.INT64, [1, 'n']), .01)
    if speakers:
        x = g.op('Add', x, g.input('spk_embed', T.FLOAT, [1, 'n', H]))
    y = g.op('Exp', g.op('MatMul', g.op('Tanh', x), g.weight(H, 1)))
    g.output(g.op('Mul', g.op('Squeeze', y, g.const([2], np.int64)), g.const([9.])), 'ph_dur_pred')
    g.save(path)


def pitch(path, seed, speakers):
    g = Graph(seed)
    x = encoder(g)
    dur, target = g.input('ph_dur', T.INT64, [1, 'n']), g.input('pitch', T.FLOAT, [1, 't'])
    x = expand(g, x, dur, target)
    x = g.mix(x, g.input('expr', T.FLOAT, [1, 't']))
    if speakers:
        x = g.op('Add', x, g.input('spk_embed', T.FLOAT, [1, 't', H]))
    midi, notes = g.input('note_midi', T.FLOAT, [1, 'k']), g.input('note_dur', T.INT64, [1, 'k'])
    rest = g.input('note_rest', T.BOOL, [1, 'k'])
    index = g.op('Unsqueeze', g.frames(notes, target), g.const([0], np.int64))
    base = g.op('Add', g.op('GatherElements', midi, index, axis=1), g.op('Mul', g.op('GatherElements', g.real(rest), index, axis=1), g.const([.25])))
    x = g.mix(x, g.op('Sub', target, base), .1)
    y = g.op('Squeeze', g.op('MatMul', g.op('Tanh', x), g.weight(H, 1)), g.const([2], np.int64))
    y = g.scalar(g.op('Add', base, y), g.input('steps', T.INT64, [1]), .001)
    # Deliberately ignores part of the lock, as some real exports do.
    keep = g.op('Mul', g.op('Sub', g.const([1.]), g.real(g.input('retake', T.BOOL, [1, 't']))), g.const([.01]))
    g.output(g.op('Add', y, keep), 'pitch_pred')
    g.save(path)


def variance(path, seed, names, speakers, retake):
    g = Graph(seed)
    x = encoder(g)
    dur, target = g.input('ph_dur', T.INT64, [1, 'n']), g.input('pitch', T.FLOAT, [1, 't'])
    x = g.mix(expand(g, x, dur, target), target, .02)
    if retake:
        for name in names:
            x = g.mix(x, g.input(name, T.FLOAT, [1, 't']), .03)
        x = g.op('Add', x, g.op('MatMul', g.real(g.input('retake', T.BOOL, [1, 't', len(names)])), g.weight(len(names), H)))
    if speakers:
        x = g.op('Add', x, g.input('spk_embed', T.FLOAT, [1, 't', H]))
    x = g.scalar(g.op('Tanh', x), g.input('steps', T.INT64, [1]), .001)
    for name in names:
        y = g.op('Squeeze', g.op('MatMul', x, g.weight(H, 1)), g.const([2], np.int64))
        centre, width = (0., 3.) if name == 'tension' else (-30., 8.)
        g.output(g.op('Add', g.op('Mul', y, g.const([width])), g.const([centre])), name + '_pred')
    g.save(path)


def acoustic(path, tokens, seed, curves, speakers, languages, legacy):
    g = Graph(seed)
    ids, dur, f0 = g.input('tokens', T.INT64, [1, 'n']), g.input('durations', T.INT64, [1, 'n']), g.input('f0', T.FLOAT, [1, 't'])
    x = g.op('Gather', g.weight(tokens, H), ids)
    if languages:
        x = g.op('Add', x, g.op('Gather', g.weight(8, H), g.input('languages', T.INT64, [1, 'n'])))
    x = g.mix(expand(g, x, dur, f0), f0, .002)
    for name, scale in curves.items():
        x = g.mix(x, g.input(name, T.FLOAT, [1, 't']), scale)
    if speakers:
        x = g.op('Add', x, g.input('spk_embed', T.FLOAT, [1, 't', H]))
    x = g.op('Tanh', x)
    if legacy:
        x = g.scalar(g.scalar(x, g.input('depth', T.INT64, [1]), .0002), g.input('speedup', T.INT64, [1]), .001)
    else:
        x = g.scalar(g.scalar(x, g.input('depth', T.FLOAT, [1]), .1), g.input('steps', T.INT64, [1]), .001)
    g.output(g.op('Sub', g.op('Mul', g.op('MatMul', x, g.weight(H, 128)), g.const([.8])), g.const([1.6])), 'mel')
    g.save(path)


# ---- phonemes and dictionaries --------------------------------------------------
initials = 'zh ch sh b p m f d t n l g k h j q x r z c s y w'.split()
syllables = sorted({replace_symbol_to_no_symbol(p) for v in pinyin_dict.pinyin_dict.values() for p in v.split(',')} | {'lv', 'nv'})
split = {}
for s in syllables:
    if not s.isascii() or not set(s) & set('aeiouv'):  # interjections such as hm, ng
        continue
    onset = next((i for i in initials if s.startswith(i) and len(s) > len(i)), '')
    split[s] = ([onset] if onset else []) + [s[len(onset):]]
finals = sorted({v[-1] for v in split.values()})
arpa = 'aa ae ah ao aw ay b ch d dh eh er ey f g hh ih iy jh k l m n ng ow oy p r s sh t th uh uw v w y z zh'.split()
arpa_vowels = 'aa ae ah ao aw ay eh er ey ih iy ow oy uh uw'.split()
multilingual = ['SP', 'AP'] + ['zh/' + p for p in initials + finals] + ['en/' + p for p in arpa]
multilingual = list(dict.fromkeys(multilingual))


def dictionary(path, entries, vowels, phones):
    lines = ['symbols:'] + [f'- {{symbol: "{p}", type: {"vowel" if p in vowels else "stop"}}}' for p in phones]
    lines += ['entries:'] + [f'- grapheme: "{k}"\n  phonemes: [{", ".join(chr(34) + p + chr(34) for p in v)}]' for k, v in entries.items()]
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text('\n'.join(lines) + '\n', encoding='utf-8')


def config(root, **values):
    root.mkdir(parents=True, exist_ok=True)
    (root / 'dsconfig.yaml').write_text('\n'.join(f'{k}: {json.dumps(v)}' for k, v in values.items()) + '\n', encoding='utf-8')


def bank_vocoder(root):
    folder = root / 'dsvocoder'
    folder.mkdir(parents=True)
    # Some editor vocoders already expose the DiffSinger layout [1,T,128].
    model = onnx.load(str(vocoder))
    mel = next(i for i in model.graph.input if i.name == 'mel')
    if mel.type.tensor_type.shape.dim[2].dim_value != 128:
        for node in model.graph.node:
            node.input[:] = ['mel_bins_first' if i == 'mel' else i for i in node.input]
        model.graph.node.insert(0, h.make_node('Transpose', ['mel'], ['mel_bins_first'], perm=[0, 2, 1]))
        mel.CopyFrom(h.make_tensor_value_info('mel', T.FLOAT, [1, 'frames', 128]))
    onnx.save(model, str(folder / 'model.onnx'))
    (folder / 'vocoder.yaml').write_text('name: test\nmodel: model.onnx\nsample_rate: 44100\nhop_size: 512\nwin_size: 2048\nfft_size: 2048\n'
                                         'num_mel_bins: 128\nmel_fmin: 40\nmel_fmax: 16000\nmel_base: e\nmel_scale: slaney\npitch_controllable: true\n', encoding='utf-8')


def embeddings(root, names, seed):
    for i, name in enumerate(names):
        path = root / (name + '.emb')
        path.parent.mkdir(parents=True, exist_ok=True)
        np.random.default_rng(seed + i).normal(0, .4, H).astype('<f4').tofile(path)


four = ['energy', 'breathiness', 'voicing', 'tension']
zh = {k: ['zh/' + p for p in v] for k, v in split.items()}


def modern(root, seed, retake, predicted=True):
    speakers = ['embeds/soft', 'embeds/power', 'embeds/dark']
    common = dict(phonemes='phonemes.json', languages='languages.json', use_lang_id=True, speakers=speakers, hidden_size=H,
                  sample_rate=44100, hop_size=512, use_continuous_acceleration=True)
    for folder in ('', 'dsdur', 'dspitch') + (('dsvariance',) if predicted else ()):
        base = root / folder
        base.mkdir(parents=True, exist_ok=True)
        (base / 'phonemes.json').write_text(json.dumps({p: i for i, p in enumerate(multilingual)}), encoding='utf-8')
        (base / 'languages.json').write_text(json.dumps(dict(zh=1, en=2)), encoding='utf-8')
        embeddings(base, speakers, seed)
    n = len(multilingual)
    acoustic(root / 'acoustic.onnx', n, seed, dict(gender=.5, velocity=.3, **(dict(energy=.02, breathiness=.02, voicing=.02, tension=.1) if predicted else {})), True, True, False)
    config(root, **common, acoustic='acoustic.onnx', vocoder='test', use_key_shift_embed=True, use_speed_embed=True,
           **{f'use_{k}_embed': predicted for k in four}, use_variable_depth=True, max_depth=.6,
           augmentation_args=dict(random_pitch_shifting=dict(range=[-5., 7.])), mel_base='10', num_mel_bins=128)
    linguistic(root / 'dsdur/linguistic.onnx', n, seed + 10, True, True)
    duration(root / 'dsdur/dur.onnx', seed + 11, True)
    config(root / 'dsdur', **common, linguistic='linguistic.onnx', dur='dur.onnx', predict_dur=True)
    linguistic(root / 'dspitch/linguistic.onnx', n, seed + 20, False, True)
    pitch(root / 'dspitch/pitch.onnx', seed + 21, True)
    config(root / 'dspitch', **common, linguistic='linguistic.onnx', pitch='pitch.onnx', use_expr=True, use_note_rest=True, predict_dur=False)
    if predicted:
        linguistic(root / 'dsvariance/linguistic.onnx', n, seed + 30, False, True)
        variance(root / 'dsvariance/variance.onnx', seed + 31, four, True, retake)
        config(root / 'dsvariance', **common, linguistic='linguistic.onnx', variance='variance.onnx', predict_dur=False,
               **{'predict_' + k: True for k in four})
    vowels = {'zh/' + p for p in finals}
    dictionary(root / 'dsdur/dsdict-zh.yaml', zh, vowels, [p for p in multilingual if p.startswith('zh/')])
    dictionary(root / 'dsdur/dsdict-en.yaml', dict(hello=['en/hh', 'en/ah', 'en/l', 'en/ow']), {'en/' + p for p in arpa_vowels}, [p for p in multilingual if p.startswith('en/')])
    bank_vocoder(root)


modern(out / 'A', 100, True)
modern(out / 'C', 300, False)
modern(out / 'D', 400, False, False)  # no parameter prediction

root = out / 'B'
root.mkdir()
plain = ['SP', 'AP'] + list(dict.fromkeys(initials + finals))
(root / 'phonemes.txt').write_text('\n'.join(plain) + '\n', encoding='utf-8')
acoustic(root / 'acoustic.onnx', len(plain), 200, {}, False, False, True)
config(root, phonemes='phonemes.txt', acoustic='acoustic.onnx', vocoder='test', use_variable_depth=True, max_depth=.4, mel_base='10')
dictionary(root / 'dsdict.yaml', split, set(finals), plain)
bank_vocoder(root)
print('banks', [p.name for p in out.iterdir()], 'syllables', len(split), 'phones', len(multilingual))
