"""Generate actual AAC-LC fragments and independent CLI PCM references in manual CI only."""
import argparse
import hashlib
import json
import math
import re
from pathlib import Path
import struct
import subprocess


def main():
    p = argparse.ArgumentParser()
    p.add_argument('--output', type=Path, required=True)
    p.add_argument('--ffmpeg', required=True)
    p.add_argument('--ffprobe', required=True)
    a = p.parse_args()
    a.output.mkdir(parents=True, exist_ok=True)
    records = []
    for name, rate, channels, amplitude in [('mono', 48000, 1, .25),
            ('stereo', 44100, 2, .2), ('clipped', 48000, 2, 1.5),
            ('six', 48000, 6, .1), ('highrate', 96000, 1, .1)]:
        source = a.output / (name + '.f32')
        source.write_bytes(b''.join(struct.pack('<f', amplitude * math.sin(
            2 * math.pi * (440 if channel == 0 else 997) * sample / rate))
            for sample in range(rate // 4) for channel in range(channels)))
        subprocess.run([a.ffmpeg, '-hide_banner', '-loglevel', 'error', '-y',
            '-f', 'f32le', '-ar', str(rate), '-ac', str(channels), '-i', str(source),
            '-vn', '-c:a', 'aac', '-profile:a', 'aac_low', '-threads', '1',
            '-b:a', str(channels * 64000), '-f', 'hls', '-hls_time', '1',
            '-hls_playlist_type', 'vod', '-hls_segment_type', 'fmp4',
            '-hls_fmp4_init_filename', name + '-init.mp4', '-hls_segment_filename',
            str(a.output / (name + '-%d.m4s')), str(a.output / (name + '.m3u8'))],
            check=True, timeout=30, stdin=subprocess.DEVNULL)
        assert len(list(a.output.glob(name + '-*.m4s'))) == 1
        joined = a.output / (name + '-joined.mp4')
        joined.write_bytes((a.output / (name + '-init.mp4')).read_bytes() +
                           (a.output / (name + '-0.m4s')).read_bytes())
        probe = json.loads(subprocess.check_output([a.ffprobe, '-v', 'error',
            '-count_frames', '-show_entries', 'stream=codec_name,profile,sample_rate,channels,nb_read_frames',
            '-of', 'json', str(joined)], timeout=15))['streams']
        assert len(probe) == 1 and probe[0]['codec_name'] == 'aac' and probe[0]['profile'] == 'LC'
        assert int(probe[0]['sample_rate']) == rate and probe[0]['channels'] == channels
        reference = a.output / (name + '-reference.f32')
        subprocess.run([a.ffmpeg, '-hide_banner', '-loglevel', 'error', '-y',
            '-i', str(joined), '-threads', '1', '-f', 'f32le', '-c:a', 'pcm_f32le',
            str(reference)], check=True, timeout=15, stdin=subprocess.DEVNULL)
        raw = reference.read_bytes()
        samples = [x[0] for x in struct.iter_unpack('<f', raw)]
        assert len(samples) > rate // 5 * channels and len(samples) % channels == 0
        assert all(math.isfinite(s) for s in samples)
        if name == 'clipped':
            assert any(abs(s) > 1 for s in samples)
        playlist = a.output / (name + '.m3u8')
        text = re.sub(r'#EXT-X-TARGETDURATION:\d+', '#EXT-X-TARGETDURATION:1', playlist.read_text())
        # This independent-fragment profile authors its catalog interval from emitted PCM,
        # rather than claiming preservation of encoder priming/edit-list origin.
        text = re.sub(r'#EXTINF:[^,]+,', f'#EXTINF:{len(samples)/channels/rate + 1/rate:.9f},', text)
        playlist.write_text(text)
        records.append({'name': name, 'probe': probe[0], 'sample_frames': len(samples)//channels,
                        'reference_sha256': hashlib.sha256(raw).hexdigest()})
    (a.output / 'audio-master.m3u8').write_text(
        '#EXTM3U\n#EXT-X-STREAM-INF:BANDWIDTH=128000,CODECS="mp4a.40.2"\nstereo.m3u8\n')
    (a.output / 'manifest.json').write_text(json.dumps(
        {'actual_native_fixture': True, 'audio': records}, indent=2) + '\n')


if __name__ == '__main__':
    main()
