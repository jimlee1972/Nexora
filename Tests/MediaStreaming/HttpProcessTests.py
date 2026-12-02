"""Actual independent C++ HTTP client and encoded fMP4 fixtures; no runtime execution at authoring."""
import argparse
import contextlib
import http.server
import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import threading

parser = argparse.ArgumentParser()
parser.add_argument('--exe', required=True)
args = parser.parse_args()
ffmpeg, ffprobe = shutil.which('ffmpeg'), shutil.which('ffprobe')
if not ffmpeg or not ffprobe:
    print('SKIP: actual media fixture requires ffmpeg and ffprobe')
    sys.exit(77)
with tempfile.TemporaryDirectory(prefix='nexora-media-') as temporary:
    root = Path(temporary)
    output = root / 'downloaded'
    output.mkdir()
    for index, (width, height, rate) in enumerate(((96, 64, '64k'), (160, 96, '256k'))):
        subprocess.run([ffmpeg, '-hide_banner', '-loglevel', 'error', '-y', '-f', 'lavfi', '-i',
                        f'testsrc=size={width}x{height}:rate=8', '-t', '4', '-an', '-c:v', 'libx264',
                        '-threads', '1', '-filter_threads', '1', '-bf', '0', '-pix_fmt', 'yuv420p', '-b:v', rate, '-g', '8', '-keyint_min', '8',
                        '-sc_threshold', '0', '-f', 'hls', '-hls_time', '1', '-hls_playlist_type', 'vod',
                        '-hls_segment_type', 'fmp4', '-hls_fmp4_init_filename', f'init{index}.mp4',
                        '-hls_segment_filename', str(root / f'v{index}-%d.m4s'), str(root / f'v{index}.m3u8')],
                       check=True, timeout=25, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL)
    master = '#EXTM3U\n#EXT-X-VERSION:7\n' + ''.join(
        f'#EXT-X-STREAM-INF:BANDWIDTH={bandwidth},CODECS="avc1.42c01e"\nv{index}.m3u8\n'
        for index, bandwidth in enumerate((64000, 256000)))
    (root / 'master.m3u8').write_text(master)
    representations = ''.join(
        f'<Representation id="v{index}" bandwidth="{bandwidth}"><SegmentList timescale="1" duration="1">'
        f'<Initialization sourceURL="init{index}.mp4"/>' + ''.join(
            f'<SegmentURL media="v{index}-{segment}.m4s"/>' for segment in range(4)) +
        '</SegmentList></Representation>' for index, bandwidth in enumerate((64000, 256000)))
    mpd = ('<MPD xmlns="urn:mpeg:dash:schema:mpd:2011" type="static" mediaPresentationDuration="PT4S">'
           '<Period start="PT0S"><AdaptationSet mimeType="video/mp4">' + representations +
           '</AdaptationSet></Period></MPD>')
    (root / 'stream.mpd').write_text(mpd)
    (root / 'misaligned.mpd').write_text(mpd.replace('bandwidth="256000"><SegmentList timescale="1" duration="1"',
                                                       'bandwidth="256000"><SegmentList timescale="1" duration="2"'))
    (root / 'foreign.m3u8').write_text('#EXTM3U\n#EXT-X-STREAM-INF:BANDWIDTH=64000\nhttps://example.invalid/foreign.m3u8\n')
    (root / 'encrypted-master.m3u8').write_text('#EXTM3U\n#EXT-X-STREAM-INF:BANDWIDTH=64000\nencrypted.m3u8\n')
    (root / 'encrypted.m3u8').write_text((root / 'v0.m3u8').read_text().replace('#EXTM3U\n', '#EXTM3U\n#EXT-X-KEY:METHOD=AES-128,URI="key"\n'))
    (root / 'evil.mpd').write_text('<!DOCTYPE MPD [<!ENTITY xxe SYSTEM "file:///etc/passwd">]>' + mpd)
    failures = set()

    class Handler(http.server.SimpleHTTPRequestHandler):
        def __init__(self, *values, **options):
            super().__init__(*values, directory=str(root), **options)

        def log_message(self, *values):
            pass

        def do_GET(self):
            if self.path == '/redirect':
                self.send_response(302)
                self.send_header('Location', 'https://example.invalid/no-request')
                self.end_headers()
                return
            if self.path in ('/too-large', '/gzip'):
                self.send_response(200)
                if self.path == '/gzip':
                    self.send_header('Content-Encoding', 'gzip')
                self.end_headers()
                with contextlib.suppress(BrokenPipeError, ConnectionResetError):
                    self.wfile.write(b'x' * 2048)
                return
            if self.path == '/always-fail' or (self.path.endswith('.m4s') and not failures):
                failures.add(self.path)
                self.send_response(503)
                self.end_headers()
                return
            with contextlib.suppress(BrokenPipeError, ConnectionResetError):
                super().do_GET()

    server = http.server.ThreadingHTTPServer(('127.0.0.1', 0), Handler)
    thread = threading.Thread(target=server.serve_forever, daemon=True)
    thread.start()
    try:
        subprocess.run([args.exe, f'http://127.0.0.1:{server.server_port}', str(output)],
                       check=True, timeout=65, stdin=subprocess.DEVNULL)
        files = sorted(output.glob('*.mp4'))
        assert len(files) == 8, 'both protocols must deliver four actual fragments'
        for file in files:
            probe = subprocess.run([ffprobe, '-v', 'error', '-count_frames', '-show_entries',
                                    'stream=codec_name,width,height,nb_read_frames', '-of', 'json', str(file)],
                                   check=True, timeout=5, capture_output=True, text=True)
            streams = json.loads(probe.stdout)['streams']
            assert len(streams) == 1 and streams[0]['codec_name'] == 'h264'
            expected = (96, 64) if '-v0-' in file.name else (160, 96)
            assert (streams[0]['width'], streams[0]['height']) == expected
            assert int(streams[0]['nb_read_frames']) == 8
    finally:
        server.shutdown()
        server.server_close()
        thread.join(timeout=5)
        assert not thread.is_alive(), 'HTTP fixture did not drain'
