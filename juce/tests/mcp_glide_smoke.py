"""Exercise native virtual glides against a dedicated, isolated editor instance.

Usage: python mcp_glide_smoke.py <HachiShifter Next.exe> <new test directory>
"""
import hashlib
import json
import math
import os
from pathlib import Path
from queue import Queue
import struct
import subprocess
import sys
import threading
import time
import wave


def count(n):
    size = (n.bit_length() + 7) // 8
    return bytes([size]) + n.to_bytes(size, 'little')


def node(kind, props, children=()):
    """Minimal JUCE ValueTree fixture, so no GUI drag or real project is needed."""
    data = kind.encode() + b'\x00' + count(len(props))
    for key, value in props.items():
        if isinstance(value, bool):
            payload = b'\x02' if value else b'\x03'
        elif isinstance(value, int):
            payload = b'\x01' + struct.pack('<i', value)
        elif isinstance(value, float):
            payload = b'\x04' + struct.pack('<d', value)
        else:
            payload = b'\x05' + str(value).encode() + b'\x00'
        data += key.encode() + b'\x00' + count(len(payload)) + payload
    return data + count(len(children)) + b''.join(children)


def make_fixture(work):
    ids = ['first', 'second']
    virtual = node('NativeVirtualGroup', dict(id='pair', enabled=True),
                   [node('Member', dict(noteId=i)) for i in ids])
    clips = []
    rate = 44100
    for i, key in enumerate(ids):
        path = work / (key + '.wav')
        midi = 57. + 4 * i
        freq = 440 * 2 ** ((midi-69.) / 12.)
        with wave.open(str(path), 'wb') as audio:
            audio.setparams((1, 2, rate, 0, 'NONE', 'not compressed'))
            audio.writeframes(b''.join(struct.pack('<h', int(9400 * math.sin(2 * math.pi * t * freq/rate)))
                                       for t in range(rate//2)))
        knots = [node('PitchPoint', dict(timeSeconds=t, relativeCents=0., voiced=True)) for t in (0., .5)]
        if not i:
            knots += [node('PitchControlPoint', dict(timeSeconds=t, targetMidi=midi)) for t in (0., .5)]
        note = node('Note', dict(id=key, label=key, startSeconds=0., durationSeconds=.5,
                                 midiNote=midi, sourceMidiCenter=midi, sourcePitchMeasured=True,
                                 pitchSupportAuthored=not i), knots)
        clips.append(node('Clip', dict(id='clip-' + key, sourceFile=path, startSeconds=i*.5,
                                       sourceDurationSeconds=.5, durationSeconds=.5), [note]))
    track = node('Track', dict(id='lane', name='glide', trackType='hachi', compose=True,
                               pitchAlgorithm='mld5'), [virtual] + clips)
    project = work / 'glide.hjpx'
    project.write_bytes(node('HachiShifterProject', dict(version=19, nativeSchemaVersion=2,
                                                         wcsFlagDialect=3), [track]))
    return project


def session(work, exe, gui):
    deadline = time.monotonic()+50
    while time.monotonic() < deadline and gui.poll() is None:
        for path in (work/'HachiShifter-MCP').glob('*/session.json'):
            try:
                info = json.loads(path.read_text('utf-8-sig'))
            except (OSError, ValueError):
                continue
            if Path(info['executable']).resolve() == exe and path.parent.name == info['session_id']:
                return info['session_id']
        time.sleep(.1)
    raise RuntimeError('Isolated editor failed to publish its session')


def run(proxy, sid, project):
    replies = Queue()

    def reader():
        for line in proxy.stdout:
            replies.put(json.loads(line))

    threading.Thread(target=reader, daemon=True).start()
    seq = 0

    def rpc(method, params):
        nonlocal seq
        seq += 1
        request = dict(jsonrpc='2.0', id=seq, method=method, params=params)
        proxy.stdin.write(json.dumps(request) + '\n')
        proxy.stdin.flush()
        response = replies.get(timeout=50)
        assert response.get('id') == seq and 'result' in response, response
        return response['result']

    def call(tool, *, writing=False, reject='', **args):
        if writing:
            args.update(expected_revision=call('editor_status')['revision'])
        result = rpc('tools/call', dict(name=tool, arguments=dict(args, session_id=sid)))
        message = result['content'][0]['text']
        if reject:
            assert result.get('isError') and reject.lower() in message.lower(), (tool, message)
            return
        assert not result.get('isError'), (tool, message)
        try:
            return json.loads(message)
        except ValueError:
            return message

    def complete(value):
        if not isinstance(value, dict) or 'job_id' not in value:
            return value
        deadline = time.monotonic()+180.
        while time.monotonic() < deadline:
            result = call('editor_job_status', job_id=value['job_id'])
            if result['state'] != 'running':
                assert result['state'] == 'completed' and not result['result'].get('isError'), result
                message = result['result']['content'][0]['text']
                try:
                    return json.loads(message)
                except ValueError:
                    return message
            time.sleep(.1)
        raise RuntimeError('Audition timed out')

    rpc('initialize', {})
    assert call('editor_status')['session_id'] == sid
    complete(call('project_open', writing=True, path=str(project)))
    ids = ['first', 'second']
    call('editor_select', writing=True, note_ids=ids[:1])
    inspected = call('native_tuning_inspect')
    assert inspected['groups'][0]['group_id'] == 'pair' and not inspected['groups'][0]['fully_selected']
    params = dict(document_id=inspected['document_id'], group_id='pair', writing=True)
    call('native_glide_preview', **params, reject='exactly this group')
    call('editor_select', writing=True, note_ids=ids)
    initial = call('native_tuning_inspect')
    assert initial['groups'][0]['fully_selected']
    call('native_glide_preview', **params, reject='replace_controls')
    call('native_glide_preview', **params, replace_controls=True, amplitude=0., reject='amplitude')
    print('PASS group identity, selection, manual curve and bounds protection', flush=True)
    plan = call('native_glide_preview', **params, replace_controls=True, amplitude=.9)
    assert not plan['committed'] and plan['hop_curves'] == 1
    approval = dict(writing=True, document_id=inspected['document_id'], preview_id=plan['preview_id'])
    audio = complete(call('native_tuning_audition', **approval, context_seconds=0.))
    assert audio['audio_changed'] and not audio['committed'], audio
    signals = {}
    for key in ('before', 'proposed'):
        wav = Path(audio[key])
        assert wav.is_relative_to(project.parent)
        with wave.open(str(wav), 'rb') as sound:
            assert sound.getsampwidth() == 3 and sound.getnchannels() == 2
            assert sound.getframerate() == sound.getnframes() == 48000
            pcm = sound.readframes(48000)
            signals[key] = [int.from_bytes(pcm[i:i+3], 'little', signed=True) / 8388608.
                            for i in range(0, len(pcm), 6)]
    def rms(values):
        return math.sqrt(sum(v * v for v in values) / len(values))
    levels = {key: rms(pcm) for key, pcm in signals.items()}
    assert min(levels.values()) > .001, levels
    difference = rms([a-b for a, b in zip(signals['before'][21600:26400], signals['proposed'][21600:26400])])
    assert difference > .0001, difference
    assert call('editor_status')['revision'] == initial['revision']
    print('PASS A/B WAV changed, editor revision unchanged', flush=True)
    saved = call('native_tuning_commit', **approval)
    assert saved['revision'] == initial['revision']+1 and saved['edited_notes'] == 2
    call('native_tuning_commit', **approval, reject='STALE_PREVIEW')
    after = call('native_tuning_inspect', samples=65)
    left, right = [n['own_pitch_midi'] for n in after['notes']]
    assert abs(left[-1][1] - right[0][1]) < .01 and 57. < left[-1][1] < 61., (left[-1], right[0])
    print('PASS continuous pitch across the cut', left[-1], right[0], flush=True)
    call('undo', writing=True)
    call('editor_select', writing=True, note_ids=ids)
    assert [n['own_pitch_midi'] for n in call('native_tuning_inspect')['notes']] == [
        n['own_pitch_midi'] for n in initial['notes']]
    print('PASS one-use token and atomic undo', flush=True)
    return dict(test='mcp_glide_smoke', status='pass', midi=[left[-1][1], right[0][1]],
                audition=audio, levels=levels, join_rms_delta=difference,
                committed_once=True, undo=True, manual_pitch_protected=True, partial_selection_rejected=True)


def main(exe, work):
    work.mkdir(exist_ok=False, parents=True)
    project = make_fixture(work)
    env = dict(os.environ, TEMP=str(work), TMP=str(work), APPDATA=str(work), LOCALAPPDATA=str(work),
               HACHI_TEST_SETTINGS_DIR=str(work/'settings'), HACHISHIFTER_MCP_ROOTS=str(work))
    info = subprocess.STARTUPINFO()
    info.dwFlags |= subprocess.STARTF_USESHOWWINDOW
    info.wShowWindow = subprocess.SW_HIDE
    options = dict(cwd=work, env=env, creationflags=subprocess.CREATE_NO_WINDOW, startupinfo=info)
    with (work/'editor.log').open('wb') as log:
        gui = subprocess.Popen([exe], stdout=log, stderr=log, **options)
        proxy = None
        try:
            sid = session(work, exe, gui)
            proxy = subprocess.Popen([exe, '--mcp-live', '--session='+sid], stdin=subprocess.PIPE,
                                     stdout=subprocess.PIPE, stderr=log, text=True, encoding='utf-8', **options)
            result = run(proxy, sid, project)
            result['sha256'] = hashlib.sha256(exe.read_bytes()).hexdigest()
            (work/'results.json').write_text(json.dumps(result, indent=2), encoding='utf8')
        finally:
            for child in (proxy, gui):
                if child is not None and child.poll() is None:
                    child.terminate()
                    child.wait(15)


if __name__ == '__main__':
    main(*(Path(p).resolve() for p in sys.argv[1:]))
