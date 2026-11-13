"""Assistant visual annotations, diagnostic only, not independently adjudicated GT.
48 blind stratified test images: 32 originally positive, 16 originally empty.
Coordinates were marked on grid views without model overlays, original 640x640.
All visible live characters (including teammates) count for raw person detection.
Do not use these labels for training or claim representative game accuracy.
"""
from pathlib import Path
import json
import numpy as np
from PIL import Image,ImageDraw
ROOT=Path(__file__).resolve().parents[2];OUT=ROOT/'runs/dataset-study-20261112'
sample=json.loads((OUT/'mw4-manual-sample.json').read_text())
boxes={0:[[290,323,318,375]],3:[[296,295,320,331]],4:[[254,334,301,371]],5:[[320,385,401,550]],6:[[256,244,305,328]],8:[[302,277,344,332]],9:[[316,321,340,366]],10:[[201,137,280,280]],11:[[300,280,327,310],[497,388,525,451]],14:[[292,250,324,309]],15:[[279,284,306,327]],16:[[312,259,348,312]],17:[[213,275,310,400]],18:[[323,352,381,443]],19:[[303,361,349,432]],20:[[312,295,350,336]],21:[[327,343,366,397]],22:[[282,257,316,303]],23:[[194,278,310,547]],24:[[300,274,335,346]],25:[[326,214,412,315]],26:[[300,280,334,334],[4,267,128,563]],27:[[335,292,363,340]],28:[[240,310,277,400]],29:[[243,303,295,410]],30:[[315,210,330,227]],31:[[279,274,303,286]],33:[[239,287,280,369]],34:[[406,267,502,430]],37:[[574,302,640,579]],38:[],41:[[424,247,495,482]],42:[],43:[[168,240,244,410]]}
exclude={1:'death/disintegration',2:'UAV camera',7:'death/disintegration',12:'death camera',13:'BEST PLAY',32:'severe distortion; extent ambiguous',35:'death camera',36:'round transition/darkened overlay',39:'death camera',40:'BEST PLAY',44:'death camera',45:'corpse/death scene',46:'FINAL KILL',47:'close occlusion; extent ambiguous'}
assert set(boxes)|set(exclude)==set(range(48))
labels=[]
for i,r in enumerate(sample):labels.append({'index':i,'id':r['id'],'boxes':boxes.get(i,[]),'exclude':exclude.get(i),'original_labels':r['labels']})
(OUT/'manual_labels.json').write_text(json.dumps(labels,indent=2))
def iou(a,b):
    inter=max(0,min(a[2],b[2])-max(a[0],b[0]))*max(0,min(a[3],b[3])-max(a[1],b[1]));den=(a[2]-a[0])*(a[3]-a[1])+(b[2]-b[0])*(b[3]-b[1])-inter
    return inter/den if den>0 else 0
evaluation=json.loads((OUT/'evaluation.json').read_text());summary={};perbox=[]
for mode in ['letterbox','mw4_roi']:
    rows={r['id']:r for r in evaluation if r['mode']==mode}
    for model in ['cod','apex']:
        predictions=[json.loads(l) for l in (OUT/f'{mode}-{model}.jsonl').open()]
        for threshold in [.3,.5]:
            tp=fp=gt=0;original_tp=original_gt=0;byvisibility={'height_le40':[0,0],'height_gt40':[0,0]}
            for i,targets in boxes.items():
                r=rows[sample[i]['id']];sx,sy,dx,dy=r['transform'];p=predictions[r['frame']]
                pb=sorted([[(b[0]-dx)/sx,(b[1]-dy)/sy,(b[2]-dx)/sx,(b[3]-dy)/sy,b[4]] for b in p['boxes'] if b[4]>=.4 and b[5]==0],key=lambda b:-b[4])
                used=set()
                for b in pb:
                    match=max([(iou(b,t),j) for j,t in enumerate(targets) if j not in used],default=(0,-1))
                    if match[0]>=threshold:tp+=1;used.add(match[1])
                    else:fp+=1
                gt+=len(targets)
                for j,t in enumerate(targets):
                    k='height_le40' if t[3]-t[1]<=40 else 'height_gt40';byvisibility[k][0]+=j in used;byvisibility[k][1]+=1
                    if threshold==.5:perbox.append({'mode':mode,'model':model,'id':r['id'],'sample_index':i,'box_index':j,'hit':j in used,'best_iou':max([iou(b,t) for b in pb],default=0),'height':t[3]-t[1]})
                originals=[[(x-bw/2)*640,(y-bh/2)*640,(x+bw/2)*640,(y+bh/2)*640] for c,x,y,bw,bh in sample[i]['labels']]
                used=set();original_gt+=len(originals)
                for b in pb:
                    match=max([(iou(b,t),j) for j,t in enumerate(originals) if j not in used],default=(0,-1))
                    if match[0]>=threshold:original_tp+=1;used.add(match[1])
            summary[f'{mode}/{model}/iou{threshold}']={'retained_frames':len(boxes),'excluded_frames':len(exclude),'visible_person_boxes':gt,'tp':tp,'unmatched_predictions':fp,'recall':tp/gt,'precision':tp/max(1,tp+fp),'original_annotation_hits_same_frames':[original_tp,original_gt],'by_visible_height':byvisibility}
(OUT/'manual_scores.json').write_text(json.dumps(summary,indent=2));(OUT/'manual_perbox.json').write_text(json.dumps(perbox,indent=2));print(json.dumps(summary,indent=2))
# Visual proof of annotation convention mismatch, not cherry-picked accuracy estimates.
indices=[5,10,17,23,33,34,41,43]
canvas=Image.new('RGB',(1280,4*340),(20,20,20));d=ImageDraw.Draw(canvas)
for j,i in enumerate(indices):
    r=sample[i];im=Image.open(r['image']).convert('RGB');draw=ImageDraw.Draw(im)
    for c,x,y,bw,bh in r['labels']:draw.rectangle(((x-bw/2)*640,(y-bh/2)*640,(x+bw/2)*640,(y+bh/2)*640),outline='#ff3030',width=3)
    for b in boxes[i]:draw.rectangle(b,outline='#00ffff',width=3)
    x=j%4*320;y=j//4*340;canvas.paste(im.resize((320,320)),(x,y));d.text((x,y+320),f"{i}: {r['id']}",fill='white')
canvas.crop((0,0,1280,680)).save(OUT/'mw4-label-convention.jpg')
