"""Local diagnostic data preparation; writes only under runs, never rewrites labels."""
from pathlib import Path
import json,random
import numpy as np
from PIL import Image
ROOT=Path(__file__).resolve().parents[2]
OUT=ROOT/'runs/dataset-study-20261112'
records=json.loads((OUT/'records.json').read_text(encoding='utf-8'))
evaluated=[]
# Preserve the current on-disk config bytes for a final no-change comparison.
snap=OUT/'config-before';snap.mkdir(exist_ok=True)
for p in [ROOT/'config.toml',*(ROOT/'profiles/library').glob('*.json')]:
    dest=snap/p.name
    if not dest.exists():dest.write_bytes(p.read_bytes())
for mode in ['letterbox','mw4_roi']:
    selected=[r for r in records if r['split']!='train' and (mode=='letterbox' or r['game']=='mw4')]
    # Deterministic shuffle prevents a model's timing distribution being dominated by a contiguous scene block.
    random.Random(20261112).shuffle(selected)
    with (OUT/(mode+'.bgra')).open('wb') as raw:
        for r in selected:
            image=Image.open(r['image']).convert('RGB');w,h=image.size
            if mode=='letterbox':
                scale=min(640/w,512/h);nw,nh=round(w*scale),round(h*scale);dx,dy=(640-nw)//2,(512-nh)//2
                frame=Image.new('RGB',(640,512),(114,114,114));frame.paste(image.resize((nw,nh),Image.Resampling.BILINEAR),(dx,dy))
                sx,sy=nw/w,nh/h
            else:
                assert (w,h)==(640,640)
                frame=image.crop((0,64,640,576));sx=sy=1;dx=0;dy=-64
            b=np.asarray(frame);bgra=np.empty((512,640,4),dtype=np.uint8);bgra[:,:,:3]=b[:,:,::-1];bgra[:,:,3]=255;raw.write(bgra.tobytes())
            boxes=[];ignored=[]
            for c,x,y,bw,bh in r['labels']:
                x1=(x-bw/2)*w*sx+dx;y1=(y-bh/2)*h*sy+dy;x2=(x+bw/2)*w*sx+dx;y2=(y+bh/2)*h*sy+dy
                clipped=[max(0,x1),max(0,y1),min(640,x2),min(512,y2)]
                area=max(0,clipped[2]-clipped[0])*max(0,clipped[3]-clipped[1]);original=(x2-x1)*(y2-y1)
                if area<=0:continue
                item=[*clipped,int(c)]
                (boxes if area/original>=.5 else ignored).append(item)
            evaluated.append({**r,'mode':mode,'frame':0,'gt':boxes,'ignore':ignored,'transform':[sx,sy,dx,dy]})
    # Explicit per-mode frame IDs independent of global list position.
    for i,r in enumerate(x for x in evaluated if x['mode']==mode):r['frame']=i
    print(mode,len(selected),flush=True)
(OUT/'evaluation.json').write_text(json.dumps(evaluated),encoding='utf-8')
# Separate small set for alternating repeated performance runs.
main=[r for r in evaluated if r['mode']=='letterbox'];chosen=random.Random(61112).sample(range(len(main)),256)
size=640*512*4
with (OUT/'letterbox.bgra').open('rb') as src,(OUT/'timing.bgra').open('wb') as dst:
    for i in chosen:src.seek(i*size);dst.write(src.read(size))
(OUT/'timing_indices.json').write_text(json.dumps(chosen),encoding='utf-8')
