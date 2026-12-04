"""Actual native output -> independent ffprobe/ffmpeg -> authored RGBA/PCM oracle; manual CI only."""
import argparse
import array
import hashlib
import json
import math
from pathlib import Path
import subprocess
import sys

p = argparse.ArgumentParser()
p.add_argument('--exe', required=True)
p.add_argument('--ffmpeg', required=True)
p.add_argument('--ffprobe', required=True)
p.add_argument('--output', type=Path, required=True)
a = p.parse_args()
subprocess.run([a.exe, '--export', str(a.output)], check=True)
cases = json.loads((a.output / 'authored.json').read_text())['cases']
assert len(cases) == 4
verified = []
for case in cases:
    name = case['name']
    clip = a.output / (name + '.mp4')
    probe = json.loads(subprocess.check_output([a.ffprobe, '-v', 'error', '-count_frames', '-show_streams',
        '-show_format', '-of', 'json', str(clip)], text=True))
    streams = probe['streams']
    assert len(streams) == (2 if case['rate'] else 1)
    video = next(s for s in streams if s['codec_type'] == 'video')
    assert video['codec_name'] == 'h264' and video['pix_fmt'] == 'yuv420p'
    w, h = case['width'], case['height']
    assert video['width'] == w and video['height'] == h and int(video['nb_read_frames']) == 8
    assert video['color_space'] == 'bt709' and video['color_range'] == 'tv'
    assert abs(float(video['duration']) - 1) < 1e-6
    frames = json.loads(subprocess.check_output([a.ffprobe, '-v', 'error', '-select_streams', 'v:0',
        '-show_entries', 'frame=best_effort_timestamp_time', '-of', 'json', str(clip)], text=True))['frames']
    assert len(frames) == 8
    assert all(abs(float(f['best_effort_timestamp_time']) - i / 8) < 1e-6 for i, f in enumerate(frames))
    decoded = a.output / (name + '-decoded.rgba')
    subprocess.run([a.ffmpeg, '-y', '-v', 'error', '-i', str(clip), '-map', '0:v:0',
        '-pix_fmt', 'rgba', '-f', 'rawvideo', str(decoded)], check=True)
    pixels = decoded.read_bytes()
    authored = (a.output / (name + '-authored.rgba')).read_bytes()
    assert len(pixels) == len(authored) == 8 * w * h * 4
    mae = sum(abs(x - y) for x, y in zip(pixels, authored)) / len(pixels)
    assert mae < 12, (name, mae)
    for i in range(8):
        marker = i * w * h * 4 + (24 * w + 16 + 4 * i) * 4
        assert pixels[marker] < 50 and pixels[marker + 1] > 200 and pixels[marker + 2] < 50
        assert all(x == 255 for x in pixels[i * w * h * 4 + 3:(i + 1) * w * h * 4:4])
    audio_error = None
    if case['rate']:
        audio = next(s for s in streams if s['codec_type'] == 'audio')
        assert audio['codec_name'] == 'aac' and audio['profile'] == 'LC'
        assert int(audio['sample_rate']) == case['rate'] and audio['channels'] == case['channels']
        assert abs(float(audio['duration']) - 1) <= 1024 / case['rate']
        decoded_pcm = a.output / (name + '-decoded.f32')
        subprocess.run([a.ffmpeg, '-y', '-v', 'error', '-i', str(clip), '-map', '0:a:0',
            '-c:a', 'pcm_f32le', '-f', 'f32le', str(decoded_pcm)], check=True)
        raw = decoded_pcm.read_bytes()
        reference = (a.output / (name + '-authored.f32')).read_bytes()
        assert len(raw) % (4 * case['channels']) == 0
        assert len(reference) <= len(raw) <= len(reference) + 1024 * 4 * case['channels']
        actual, expected = array.array('f'), array.array('f')
        actual.frombytes(raw); expected.frombytes(reference)
        if sys.byteorder != 'little': actual.byteswap(); expected.byteswap()
        assert all(math.isfinite(v) and abs(v) <= 1 for v in actual)
        audio_error = math.sqrt(sum((x-y)**2 for x, y in zip(actual, expected)) / len(expected))
        assert audio_error < .03, (name, audio_error)
        for c in range(case['channels']):
            x = actual[c:len(expected):case['channels']]; y = expected[c::case['channels']]
            correlation = sum(i*j for i,j in zip(x,y)) / math.sqrt(sum(i*i for i in x) * sum(j*j for j in y))
            assert correlation > .95, (name, c, correlation)
    verified.append(dict(**case, pixel_mae=mae, audio_rmse=audio_error, mp4_sha256=hashlib.sha256(clip.read_bytes()).hexdigest()))
    (a.output / (name + '-ffprobe.json')).write_text(json.dumps(probe, indent=2) + '\n')
hashes = {f.name:hashlib.sha256(f.read_bytes()).hexdigest() for f in sorted(a.output.iterdir()) if f.is_file() and f.name != 'manifest.json'}
(a.output / 'manifest.json').write_text(json.dumps(dict(cases=verified,evidence_sha256=hashes,
    actual_native_encoder=True, independent_cli_decode=True, physical_capture=False), indent=2) + '\n')
print('CAPTURE_ENCODER_ROUND_TRIP actual_mp4=1 h264=1 aac=1 pts=1 pixels=1 pcm=1 mono_stereo=1 independent_cli=1')
