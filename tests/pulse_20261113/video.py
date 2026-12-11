import pathlib,subprocess,json,os,argparse
root=pathlib.Path(__file__).resolve().parents[2]
p=argparse.ArgumentParser();p.add_argument('--threshold',default='.2');p.add_argument('--tag',default='decode02');a=p.parse_args()
dest=root/'runs/pulse-fix-20261113'/a.tag;dest.mkdir(parents=True,exist_ok=True)
video=r'C:/Users/Administrator/Videos/NVIDIA/WinGDK/WinGDK 2026.11.12 - 23.58.12.13.mp4'
probe=json.loads(subprocess.check_output(['ffprobe','-v','error','-select_streams','v','-show_entries','frame=best_effort_timestamp_time','-of','json',video]))
ns=[1000000000+round(float(f['best_effort_timestamp_time'])*1e9) for f in probe['frames']]
(dest/'timestamps.txt').write_text('\n'.join(map(str,ns))+'\n')
env=os.environ.copy();env['PATH']=str(root/'native/build/Release')+';D:/env/TensorRT-10.15.1.29/lib;C:/Program Files/NVIDIA GPU Computing Toolkit/CUDA/v13.1/bin;'+env['PATH']
vf='crop=640:512,zscale=t=linear:npl=100,format=gbrpf32le,zscale=p=bt709,tonemap=tonemap=mobius:desat=0,zscale=t=bt709:m=bt709:r=full,format=bgra'
with (dest/'decode.log').open('wb') as de,(dest/'scan.log').open('wb') as ne:
 dec=subprocess.Popen(['ffmpeg','-v','error','-i',video,'-vf',vf,'-fps_mode','passthrough','-f','rawvideo','-pix_fmt','bgra','pipe:1'],stdout=subprocess.PIPE,stderr=de)
 proc=subprocess.Popen([str(root/'runs/pulse-fix-20261113/build/Release/scan.exe'),str(root/'models/archive/candidates/thefinals-trial-20261112/candidate/person.engine'),str(dest/'vision'),str(dest/'timestamps.txt'),'190','.2','.65','1','cue-owned',a.threshold],stdin=dec.stdout,stdout=ne,stderr=ne,env=env);dec.stdout.close()
 rc=proc.wait();dc=dec.wait();assert rc==dc==0,(rc,dc)
print('done',a.tag,len(ns))
