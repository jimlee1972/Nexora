"""Create real multiplexed fragments and independent native CLI references in manual CI only."""
import argparse,json,math,re,struct,subprocess
from pathlib import Path

def main():
    p=argparse.ArgumentParser();p.add_argument('--output',type=Path,required=True);p.add_argument('--ffmpeg',required=True);p.add_argument('--ffprobe',required=True);a=p.parse_args();a.output.mkdir(parents=True,exist_ok=True)
    rgb=a.output/'source.rgb';rgb.write_bytes(bytes(c for frame in range(8) for y in range(48) for x in range(64) for c in ((0,255,0) if 16<=y<24 and frame*3<=x<frame*3+8 else (255,0,0))))
    records=[]
    for name,rate,channels,voffset,aoffset,audio_first,pixel in [('video-late',48000,1,'0.5','0',True,'yuv420p'),('audio-late',44100,2,'0','0.75',False,'yuv420p'),('highrate',96000,1,'0','0',False,'yuv420p'),('wrong-pixel',48000,1,'0','0',False,'yuv444p')]:
        pcm=a.output/(name+'.f32');pcm.write_bytes(b''.join(struct.pack('<f',.2*math.sin(2*math.pi*(440 if c==0 else 997)*n/rate)) for n in range(rate) for c in range(channels)))
        command=[a.ffmpeg,'-hide_banner','-loglevel','error','-y','-itsoffset',voffset,'-f','rawvideo','-pixel_format','rgb24','-video_size','64x48','-framerate','8','-i',str(rgb),'-itsoffset',aoffset,'-f','f32le','-ar',str(rate),'-ac',str(channels),'-i',str(pcm)]
        command+=['-map','1:a:0','-map','0:v:0'] if audio_first else ['-map','0:v:0','-map','1:a:0']
        command+=['-vsync','0','-c:v','libx264','-threads','1','-filter_threads','1','-bf','2','-pix_fmt',pixel,'-g','8','-keyint_min','8','-sc_threshold','0','-c:a','aac','-profile:a','aac_low','-b:a',str(channels*64000),'-f','hls','-hls_time','4','-hls_playlist_type','vod','-hls_segment_type','fmp4','-hls_fmp4_init_filename',name+'-init.mp4','-hls_segment_filename',str(a.output/(name+'-%d.m4s')),str(a.output/(name+'.m3u8'))]
        subprocess.run(command,check=True,timeout=30,stdin=subprocess.DEVNULL)
        assert len(list(a.output.glob(name+'-*.m4s')))==1
        joined=a.output/(name+'-joined.mp4');joined.write_bytes((a.output/(name+'-init.mp4')).read_bytes()+(a.output/(name+'-0.m4s')).read_bytes())
        probe=json.loads(subprocess.check_output([a.ffprobe,'-v','error','-show_streams','-show_frames','-of','json',str(joined)],timeout=20));streams=probe['streams'];assert len(streams)==2
        video=next(s for s in streams if s['codec_type']=='video');audio=next(s for s in streams if s['codec_type']=='audio');assert video['codec_name']=='h264' and audio['codec_name']=='aac' and audio['profile']=='LC'
        pictures=[f for f in probe['frames'] if f['media_type']=='video'];sounds=[f for f in probe['frames'] if f['media_type']=='audio'];assert pictures and sounds
        def seconds(frame,stream):
            n,d=map(int,stream['time_base'].split('/'));return int(frame['best_effort_timestamp'])*n/d
        vt=[seconds(f,video) for f in pictures];at=[seconds(f,audio) for f in sounds];assert all(x<y for x,y in zip(vt,vt[1:]))
        if name=='video-late':assert vt[0]>at[0]+.1 and int(audio['index'])==0
        if name=='audio-late':assert at[0]>vt[0]+.1 and int(video['index'])==0
        if name not in ['video-late','audio-late']:continue
        rgba=a.output/(name+'-reference.rgba');reference=a.output/(name+'-reference.f32')
        subprocess.run([a.ffmpeg,'-hide_banner','-loglevel','error','-y','-i',str(joined),'-map','0:v:0','-threads','1','-filter_threads','1','-vsync','0','-sws_flags','bilinear','-f','rawvideo','-pix_fmt','rgba',str(rgba)],check=True,timeout=20,stdin=subprocess.DEVNULL)
        subprocess.run([a.ffmpeg,'-hide_banner','-loglevel','error','-y','-i',str(joined),'-map','0:a:0','-threads','1','-f','f32le','-c:a','pcm_f32le',str(reference)],check=True,timeout=20,stdin=subprocess.DEVNULL)
        frames=len(reference.read_bytes())//(channels*4);assert frames==sum(int(f['nb_samples']) for f in sounds) and len(rgba.read_bytes())==len(pictures)*64*48*4
        origin=min(vt[0],at[0]);duration=max(vt[-1]+.125,at[0]+frames/rate)-origin+1/rate;assert 0<duration<4
        (a.output/(name+'.meta')).write_text(f'{len(pictures)} 64 48 {rate} {channels} {frames} {at[0]-origin:.17g} {duration:.17g}\n')
        (a.output/(name+'.pts')).write_text('\n'.join(f'{t-origin:.17g}' for t in vt)+'\n')
        playlist=a.output/(name+'.m3u8');text=re.sub(r'#EXT-X-TARGETDURATION:\d+','#EXT-X-TARGETDURATION:4',playlist.read_text());text=re.sub(r'#EXTINF:[^,]+,',f'#EXTINF:{duration:.12f},',text);playlist.write_text(text)
        (a.output/(name+'-master.m3u8')).write_text(f'#EXTM3U\n#EXT-X-STREAM-INF:BANDWIDTH=256000\n{name}.m3u8\n')
        records.append(dict(name=name,streams=streams,video_pts=vt,audio_first_pts=at[0],audio_frames=frames,common_duration=duration))
    (a.output/'manifest.json').write_text(json.dumps(dict(actual_native_fixture=True,opposite_track_offsets=True,opposite_track_order=True,records=records),indent=2)+'\n')
if __name__=='__main__':main()
