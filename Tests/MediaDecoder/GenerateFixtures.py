"""Generate actual independent fMP4 H264/B-frame fixtures only in manual native builds."""
import argparse
import json
from pathlib import Path
import subprocess


def main():
    p = argparse.ArgumentParser()
    p.add_argument('--output', type=Path, required=True)
    p.add_argument('--ffmpeg', required=True)
    p.add_argument('--ffprobe', required=True)
    a = p.parse_args()
    a.output.mkdir(parents=True, exist_ok=True)
    source = bytearray()
    for frame in range(16):
        x = (frame * 3) % 48
        for y in range(48):
            for column in range(64):
                source.extend((0, 255, 0) if 16 <= y < 24 and x <= column < x+8 else (255, 0, 0))
    raw_source = a.output / 'source.rgb'
    raw_source.write_bytes(source)
    for prefix, pixel_format, seconds in [('video', 'yuv420p', '2'), ('unsupported', 'yuv444p', '1')]:
        subprocess.run([a.ffmpeg, '-hide_banner', '-loglevel', 'error', '-y', '-f', 'rawvideo',
            '-pixel_format', 'rgb24', '-video_size', '64x48', '-framerate', '8', '-i', str(raw_source),
            '-t', seconds, '-an', '-c:v', 'libx264', '-threads', '1', '-filter_threads', '1',
            '-bf', '2', '-pix_fmt', pixel_format, '-g', '8', '-keyint_min', '8', '-sc_threshold', '0',
            '-f', 'hls', '-hls_time', '1', '-hls_playlist_type', 'vod', '-hls_segment_type', 'fmp4',
            '-hls_fmp4_init_filename', prefix+'-init.mp4', '-hls_segment_filename',
            str(a.output / (prefix+'-%d.m4s')), str(a.output / (prefix+'.m3u8'))],
            check=True, timeout=30, stdin=subprocess.DEVNULL)
    (a.output / 'init.mp4').write_bytes((a.output / 'video-init.mp4').read_bytes())
    (a.output / 'video.m3u8').write_text((a.output / 'video.m3u8').read_text().replace('video-init.mp4', 'init.mp4'))
    (a.output / 'master.m3u8').write_text('#EXTM3U\n#EXT-X-STREAM-INF:BANDWIDTH=64000\nvideo.m3u8\n')
    (a.output / 'video.mpd').write_text('<MPD xmlns="urn:mpeg:dash:schema:mpd:2011" type="static" mediaPresentationDuration="PT2S"><Period start="PT0S"><AdaptationSet mimeType="video/mp4"><Representation id="red" bandwidth="64000"><SegmentList timescale="1" duration="1"><Initialization sourceURL="init.mp4"/><SegmentURL media="video-0.m4s"/><SegmentURL media="video-1.m4s"/></SegmentList></Representation></AdaptationSet></Period></MPD>')
    records = []
    for i in range(2):
        joined = a.output / f'joined-{i}.mp4'
        joined.write_bytes((a.output / 'init.mp4').read_bytes() + (a.output / f'video-{i}.m4s').read_bytes())
        probe = json.loads(subprocess.check_output([a.ffprobe, '-v', 'error', '-count_frames',
            '-show_entries', 'stream=codec_name,width,height,nb_read_frames,has_b_frames', '-of', 'json', str(joined)], timeout=15))
        stream = probe['streams'][0]
        assert stream['codec_name'] == 'h264' and stream['width'] == 64 and stream['height'] == 48
        assert stream['nb_read_frames'] == '8' and stream['has_b_frames'] > 0
        raw = a.output / f'reference-{i}.rgba'
        subprocess.run([a.ffmpeg, '-hide_banner', '-loglevel', 'error', '-y', '-i', str(joined),
            '-threads', '1', '-filter_threads', '1', '-sws_flags', 'bilinear', '-f', 'rawvideo', '-pix_fmt', 'rgba', str(raw)],
            check=True, timeout=15, stdin=subprocess.DEVNULL)
        pixels = raw.read_bytes()
        assert len(pixels) == 8 * 64 * 48 * 4
        for frame in range(8):
            offset = frame * 64 * 48 * 4
            assert pixels[offset] >= 240 and pixels[offset+1] <= 10 and pixels[offset+2] <= 10
            marker = offset + (20 * 64 + (((i * 8 + frame) * 3) % 48) + 3) * 4
            assert pixels[marker] <= 30 and pixels[marker+1] >= 230 and pixels[marker+2] <= 30
            assert all(pixels[n] == 255 for n in range(offset+3, offset+64*48*4, 4))
        records.append(probe)
    (a.output / 'manifest.json').write_text(json.dumps({'actual_native_fixture': True, 'segments': records}, indent=2)+'\n')


if __name__ == '__main__':
    main()
