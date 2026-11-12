import pathlib,json,datetime,csv
root=pathlib.Path(__file__).resolve().parents[2]
p=next((root/'runs/native_perf/sessions/20261112T155806Z_37768_1').glob('*.jsonl'))
rows=[json.loads(x) for x in p.open()];m=rows[0]
base=datetime.datetime(2026,11,12,15,58,tzinfo=datetime.timezone.utc).timestamp()
def wall(ns):return (ns-m['clock_steady_ns'])/1e9+m['clock_utc_ns']/1e9-base
obs={x['frame_id']:x['observation'] for x in rows if x['type']=='committed_capture_observation'}
trace={x['source_frame_id']:x for x in rows if x['type']=='ads_acquisition_trace'}
seen=set();dest=root/'runs/pulse-fix-20261113/log.csv'
with dest.open('w',newline='') as f:
 w=csv.writer(f);w.writerow(['capture','ready','frame','generation','has_target','x','y','w','h','conf','anchor_x','anchor_y','anchor_score'])
 for r in rows:
  if r['type']!='selection_decision' or r['selection']['outcome']=='not_evaluated' or r['frame_id'] in seen:continue
  fid=r['frame_id'];seen.add(fid)
  cap=wall(r['vision_capture_ns']);ready=wall(r['output_sent_ns'])
  if not 20.0<=cap<=23.5:continue
  s=r['selection'];i=s['selected_index'];has=r['vision_has_target'] and i>=0
  x=y=bw=bh=conf=ax=ay=score=0
  if has:
   d=next(b for b in s['boxes'] if b['index']==i);x1,y1,x2,y2=d['box'];bw=x2-x1;bh=y2-y1;x=(x1+x2)/2-320;y=y1+.2*bh-256;conf=d['confidence']
   o=obs.get(fid)
   if o:x,y=o['stable_error'];ax,ay=o['motion_anchor'];score=o['motion_anchor_score']
  w.writerow([cap,ready,fid,s['generation_after'],int(has),x,y,bw,bh,conf,ax,ay,score])
print(dest)
