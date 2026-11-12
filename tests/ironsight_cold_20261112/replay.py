"""Fixed logged detections + closest video frame, paired before/after selector runs.

Clock mapping uses recorded UTC/steady anchors and cue-pixel alignment offsets.
Video sampling is 60 Hz vs ~180 Hz Vision: this is not exact live pixel replay.
Selector manual intent is omitted in BOTH versions; no game output is produced.
"""
import argparse,csv,json,struct,subprocess,statistics
from pathlib import Path
import cv2
ROOT=Path(__file__).resolve().parents[2]
OUT=ROOT/'runs/ironsight-cold-20261112'
parser=argparse.ArgumentParser(description=__doc__)
parser.add_argument('--before',default='before')
parser.add_argument('--rounds',type=int,default=3)
parser.add_argument('--clip',type=int,choices=[1,2])
parser.add_argument('--tag',default='final-replay')
args=parser.parse_args()
RESULT=OUT/args.tag;RESULT.mkdir(exist_ok=True)
video_root=Path('C:/Users/Administrator/Videos/NVIDIA/Call of Duty  Black Ops 7')
videos=[video_root/f'Call of Duty  Black Ops 7 2026.11.12 - {stamp}.DVR.mp4'
        for stamp in ['13.15.38.03','13.23.14.04']]
summary=[]
for k,video in enumerate(videos,1):
    if args.clip and k!=args.clip:continue
    rows=[json.loads(line) for line in (OUT/f'clip{k}-logs.jsonl').open()]
    offset=json.loads((OUT/f'clip{k}-alignment.json').read_text())['offset']
    cap=cv2.VideoCapture(str(video));frames=[];pts=[]
    while True:
        ok,frame=cap.read()
        if not ok:break
        frames.append(cv2.cvtColor(frame[284:796,640:1280],cv2.COLOR_BGR2BGRA).tobytes())
        pts.append(cap.get(cv2.CAP_PROP_POS_MSEC)/1000)
    cap.release()
    sources=[];seen=set()
    import bisect
    for row in rows:
        if row['type']!='selection_decision' or not row['fresh_vision'] or row['frame_id'] in seen:continue
        t=row['_video_s']-(row['output_sent_ns']-row['vision_capture_ns'])/1e9+offset
        if not 0<=t<=pts[-1]:continue
        assert not row['selection']['truncated'], 'full original detections required'
        seen.add(row['frame_id']);index=bisect.bisect_left(pts,t)
        if index and (index==len(pts) or t-pts[index-1]<pts[index]-t):index-=1
        boxes=row['selection']['boxes']
        header=struct.pack('<QQI',row['frame_id'],row['vision_capture_ns'],len(boxes))
        header+=b''.join(struct.pack('<5f',*b['box'],b['confidence']) for b in boxes)
        sources.append((header,index,t))
    for iteration in range(args.rounds):
        outputs={}
        for version in (['before','after'] if iteration%2==0 else ['after','before']):
            output=RESULT/f'clip{k}-{version}-{iteration}.csv'
            executable=args.before if version=='before' else version
            with (RESULT/f'clip{k}-{version}-{iteration}.log').open('wb') as log:
                proc=subprocess.Popen([str(OUT/f'build/Release/replay_{executable}.exe'),str(output)],stdin=subprocess.PIPE,stdout=log,stderr=log)
                for header,index,t in sources:proc.stdin.write(header);proc.stdin.write(frames[index])
                proc.stdin.close();assert proc.wait()==0
            outputs[version]=list(csv.DictReader(output.open()))
        before,after=outputs['before'],outputs['after'];assert len(before)==len(after)==len(sources)
        changed=[]
        fields=['target','x','y','source','generation','fire','selected']
        for (header,index,t),a,b in zip(sources,before,after):
            if any(a[f]!=b[f] for f in fields):changed.append(dict(t=t,before=a,after=b))
        stat=dict(clip=k,round=iteration,frames=len(sources),changed=len(changed),
                  lost=sum(a['target']=='1' and b['target']=='0' for a,b in zip(before,after)),
                  gained=sum(a['target']=='0' and b['target']=='1' for a,b in zip(before,after)))
        for version,data in outputs.items():
            times=sorted(float(r['us']) for r in data[10:])
            stat[version]=dict(mean_us=statistics.mean(times),median_us=statistics.median(times),p95_us=times[int(.95*len(times))])
        if iteration==0:(RESULT/f'clip{k}-changes.json').write_text(json.dumps(changed,indent=2))
        summary.append(stat);print(json.dumps(stat),flush=True)
    del frames
(RESULT/'replay-summary.json').write_text(json.dumps(summary,indent=2))
