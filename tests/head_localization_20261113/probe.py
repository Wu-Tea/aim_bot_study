"""Offline feasibility probe, never changes production aim/model/config.

This deliberately simple color + neck shape proposal is NOT a trained head detector.
All thresholds are declared here; no temporal hold or fixed aim offset is used.
"""
from pathlib import Path
import subprocess,json,time
import numpy as np
import cv2
from PIL import Image,ImageDraw,ImageFont
ROOT=Path(__file__).resolve().parents[2]
OUT=ROOT/'runs/head-localization-20261113';OUT.mkdir(parents=True,exist_ok=True)
clips=[('new','WinGDK 2026.11.13 - 01.02.25.14.mp4',ROOT/'runs/head-offset-20261113/production/vision.jsonl'),
       ('old','WinGDK 2026.11.12 - 23.58.12.13.mp4',ROOT/'runs/pulse-fix-20261113/final-production/vision.jsonl')]

def propose(im):
    # Exact integer comparisons from production MarkerColorBand::matches.
    rgb=im.astype(np.int32);r,g,b=rgb[:,:,0],rgb[:,:,1],rgb[:,:,2]
    hi=rgb.max(2);lo=rgb.min(2);delta=hi-lo
    n=np.where(hi==r,g-b,np.where(hi==g,2*delta+b-r,4*delta+r-g))
    n=np.where(n<0,n+6*delta,n);hq=30*256*n
    centre=round((180+30*(28-59)/(210-28))*256)%(180*256)
    low=(centre-8*256)%(180*256);high=(centre+8*256)%(180*256)
    hue=((hq>=low*delta)&(hq<=high*delta)) if low<=high else ((hq>=low*delta)|(hq<=high*delta))
    mask=(hi>=120)&(delta>0)&(255*delta>=120*hi)&hue
    h,w=mask.shape
    widths=np.zeros(h,int);centres=np.zeros(h,float)
    for y in range(h):
        xs=np.flatnonzero(mask[y])
        if len(xs)>=2:
            widths[y]=xs[-1]-xs[0]+1;centres[y]=(xs[-1]+xs[0])/2
    valid=np.flatnonzero(widths>=3)
    if len(valid)<4:return None,'no_color_support',mask
    top=int(valid[0]);peak=0;peak_y=top
    for y in range(top,h-1):
        if widths[y]>peak:peak=int(widths[y]);peak_y=y
        # A visible cap narrows at a neck; a blob with no neck is ambiguous.
        if y-top>=4 and y>peak_y and peak>=4 and widths[y]<=.65*peak and widths[y+1]<=.65*peak:
            cap_h=y-top
            if not .5<=peak/max(1,cap_h)<=2.0:return None,'shape_ambiguous',mask
            ys,xs=np.nonzero(mask[top:y]);
            if len(xs)<8:return None,'too_few_pixels',mask
            return [float(np.mean(xs)),float(top+np.mean(ys))],'color_neck',mask
    return None,'no_neck',mask

allrows=[];patches=[]
for tag,name,src in clips:
    vs=[json.loads(x) for x in src.open()]
    vf='crop=640:512,zscale=t=linear:npl=100,format=gbrpf32le,zscale=p=bt709,tonemap=tonemap=mobius:desat=0,zscale=t=bt709:m=bt709:r=full,format=rgb24'
    dec=subprocess.Popen(['ffmpeg','-v','error','-i',str(Path('C:/Users/Administrator/Videos/NVIDIA/WinGDK')/name),'-vf',vf,'-fps_mode','passthrough','-f','rawvideo','-'],stdout=subprocess.PIPE,stderr=subprocess.DEVNULL)
    wanted=[.25,.5,.75,1,1.25,1.5,1.75,2,2.25,2.5,2.75,3] if tag=='new' else [2.5,3,7.7,8,8.25,8.5,8.75,9,9.25,9.5,9.75,10]
    selected={min(vs,key=lambda v:abs(v['t']-t))['frame'] for t in wanted}
    panels=[]
    for v in vs:
        raw=dec.stdout.read(640*512*3)
        if len(raw)!=640*512*3:raise RuntimeError('short frame')
        frame=np.frombuffer(raw,np.uint8).reshape(512,640,3)
        row={'clip':tag,'frame':v['frame'],'t':v['t'],'has_target':v['has_target'],'proposal':None,'reason':'no_person'}
        if v['has_target']:
            x1,y1,x2,y2=v['body'];l=max(0,int(np.floor(x1)));r=min(640,int(np.ceil(x2)));top=max(0,int(np.floor(y1)));bottom=min(512,int(np.ceil(y1+.55*(y2-y1))))
            patch=frame[top:bottom,l:r].copy()
            if patch.size:
                start=time.perf_counter_ns();p,reason,mask=propose(patch);ns=time.perf_counter_ns()-start
                row.update(reason=reason,python_ns=ns,roi=[l,top,r,bottom],body=v['body'],reference=v['target'])
                if p is not None:row['proposal']=[l+p[0],top+p[1]]
                patches.append((patch,tag,v['frame']))
        allrows.append(row)
        if v['frame'] in selected:
            cx,cy=v['target'] if v['has_target'] else (320,256)
            left=int(np.clip(cx-64,0,512));upper=int(np.clip(cy-48,0,416))
            im=Image.fromarray(frame[upper:upper+96,left:left+128]).resize((384,288))
            d=ImageDraw.Draw(im)
            def xy(p):return ((p[0]-left)*3,(p[1]-upper)*3)
            if v['has_target']:
                b=v['body'];d.rectangle([*xy(b[:2]),*xy(b[2:])],outline='#ffcc44',width=2)
                x,y=xy(v['target']);d.line((x-7,y,x+7,y),fill='cyan',width=2);d.line((x,y-7,x,y+7),fill='cyan',width=2)
            if row['proposal']:
                x,y=xy(row['proposal']);d.ellipse((x-7,y-7,x+7,y+7),outline='#00ff66',width=2)
            panel=Image.new('RGB',(384,320),'#171c24');panel.paste(im,(0,32));ImageDraw.Draw(panel).text((5,5),f"{v['t']:.3f}s  {row['reason']}",font=ImageFont.truetype('C:/Windows/Fonts/arial.ttf',17),fill='white');panels.append(panel)
    assert dec.wait()==0
    sheet=Image.new('RGB',(384*3,320*4),'#171c24')
    for i,im in enumerate(panels):sheet.paste(im,((i%3)*384,(i//3)*320))
    sheet.save(OUT/f'{tag}-proposals.jpg')
(OUT/'proposals.json').write_text(json.dumps(allrows,indent=2))
# Variable-sized RGB patches for a native timing probe. No per-frame capture is added.
import struct
with (OUT/'patches.bin').open('wb') as f:
    for patch,tag,frame in patches:
        h,w=patch.shape[:2];f.write(struct.pack('<II',w,h));f.write(patch.tobytes())
from collections import Counter
for tag,_,_ in clips:
    rs=[r for r in allrows if r['clip']==tag]
    print(tag,len(rs),dict(Counter(r['reason'] for r in rs)))
