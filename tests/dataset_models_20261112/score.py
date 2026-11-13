from pathlib import Path
from collections import Counter
import json,random
import numpy as np
from PIL import Image,ImageDraw,ImageOps
ROOT=Path(__file__).resolve().parents[2];OUT=ROOT/'runs/dataset-study-20261112'
records=json.loads((OUT/'evaluation.json').read_text());models=['cod','apex']
def iou(a,b):
    inter=max(0,min(a[2],b[2])-max(a[0],b[0]))*max(0,min(a[3],b[3])-max(a[1],b[1]))
    den=max(0,a[2]-a[0])*max(0,a[3]-a[1])+max(0,b[2]-b[0])*max(0,b[3]-b[1])-inter
    return inter/den if den>0 else 0.
def match(pred,gt,ignore,threshold=.5):
    used=set();flags=[];assigned=[];kept=[]
    for p in sorted(pred,key=lambda a:-a[4]):
        choices=[(iou(p,g),i) for i,g in enumerate(gt) if i not in used]
        best=max(choices,default=(0,-1))
        if best[0]>=threshold:used.add(best[1]);flags.append(1);assigned.append(best[1]);kept.append(p)
        elif any(iou(p,g)>=.5 for g in ignore):continue
        else:flags.append(0);assigned.append(-1);kept.append(p)
    return kept,flags,used,assigned
def quant(a):
    return {k:float(v) for k,v in zip(['mean','median','p95'],[np.mean(a),np.median(a),np.percentile(a,95)])}
preds={};results={};perimage=[]
for mode in ['letterbox','mw4_roi']:
    rows=[r for r in records if r['mode']==mode]
    for model in models:
        loaded=[json.loads(l) for l in (OUT/f'{mode}-{model}.jsonl').open()];assert len(rows)==len(loaded)
        for r,p in zip(rows,loaded):assert r['frame']==p['frame'];preds[(mode,model,r['id'])]=p
        for game in sorted(set(r['game'] for r in rows)):
            for split in ['all','valid','test']:
                subset=[r for r in rows if r['game']==game and (split=='all' or r['split']==split)]
                total=0;tp=fp=fn=0;all_conf=[];all_flags=[];negative=negdet=0;byclass=Counter();hitclass=Counter();small=smallhit=0
                for r in subset:
                    p=preds[(mode,model,r['id'])];body=[b for b in p['boxes'] if int(b[5])==0]
                    kept,flags,_,_=match(body,r['gt'],r['ignore'])
                    all_conf.extend(x[4] for x in kept);all_flags.extend(flags);total+=len(r['gt'])
                    confident=[b for b in body if b[4]>=.4]
                    _,f,used,assigned=match(confident,r['gt'],r['ignore'])
                    tp+=sum(f);fp+=len(f)-sum(f);fn+=len(r['gt'])-len(used)
                    for i,g in enumerate(r['gt']):
                        byclass[g[4]]+=1;hitclass[g[4]]+=i in used
                        if (g[3]-g[1])*.75<32:small+=1;smallhit+=i in used
                    if not r['gt'] and not r['ignore']:negative+=1;negdet+=bool(confident)
                    if split=='all':perimage.append({'id':r['id'],'mode':mode,'model':model,'tp':sum(f),'unmatched':len(f)-sum(f),'missed':len(r['gt'])-len(used),'hit_gt':sorted(used),'pred_count':len(confident)})
                order=np.argsort(-np.asarray(all_conf));flags=np.asarray(all_flags)[order];cumulative=np.cumsum(flags)
                rec=cumulative/max(1,total);prec=cumulative/(np.arange(len(flags))+1)
                ap=float(np.mean([np.max(prec[rec>=r],initial=0) for r in np.linspace(0,1,101)]))
                results[f'{mode}/{game}/{split}/{model}']={'images':len(subset),'gt':total,'tp':tp,'unmatched_predictions':fp,'missed':fn,'annotated_precision':tp/max(1,tp+fp),'annotated_recall':tp/max(1,total),'ap50':ap,'negative_label_frames':negative,'negative_label_frames_with_detections':negdet,'class_recall':{str(c):[hitclass[c],n] for c,n in byclass.items()},'small_height_lt32_tensor_px':[smallhit,small]}
timings={}
for model in models:
    timings[model]=[]
    for j in range(3):
        rs=[json.loads(l) for l in (OUT/f'timing-{model}-{j}.jsonl').open()]
        timings[model].append({key:quant([r[key] for r in rs]) for key in ['wall_ms','infer_ms','preprocess_ms','decode_ms']})
(OUT/'scores.json').write_text(json.dumps({'metrics':results,'timing':timings},indent=2),encoding='utf-8')
(OUT/'perimage.json').write_text(json.dumps(perimage),encoding='utf-8')
print(json.dumps({'metrics':{k:v for k,v in results.items() if '/all/' in k},'timing':timings},indent=2))
def render(items,path):
    canvas=Image.new('RGB',(1280,((len(items)+3)//4)*285),(20,20,20));d=ImageDraw.Draw(canvas)
    for j,r in enumerate(items):
        im=Image.open(r['image']).convert('RGB');draw=ImageDraw.Draw(im);sx,sy,dx,dy=r['transform']
        for g in r['gt']:
            box=[(g[0]-dx)/sx,(g[1]-dy)/sy,(g[2]-dx)/sx,(g[3]-dy)/sy];draw.rectangle(box,outline='#00ff00',width=2)
        counts=[]
        for model,col in [('cod','#ff3030'),('apex','#00bfff')]:
            p=[b for b in preds[(r['mode'],model,r['id'])]['boxes'] if b[4]>=.4 and b[5]==0];counts.append(len(p))
            for b in p:
                box=[(b[0]-dx)/sx,(b[1]-dy)/sy,(b[2]-dx)/sx,(b[3]-dy)/sy];draw.rectangle(box,outline=col,width=1);draw.text((box[0],max(0,box[1]-11)),f'{model[0]}{b[4]:.2f}',fill=col)
        thumb=ImageOps.contain(im,(315,250));x=j%4*320;y=j//4*285;canvas.paste(thumb,(x,y));d.text((x,y+252),r['id']+' G/C/A='+str(len(r['gt']))+'/'+str(counts[0])+'/'+str(counts[1]),fill='white')
    canvas.save(path)
bykey={(p['mode'],p['model'],p['id']):p for p in perimage}
for game in ['finals','mw4']:
    rs=[r for r in records if r['game']==game and r['mode']=='letterbox'];rng=random.Random(61112)
    categories={'both_miss':[r for r in rs if all(bykey[('letterbox',m,r['id'])]['missed']>0 for m in models)],'cod_better':[r for r in rs if bykey[('letterbox','cod',r['id'])]['tp']>bykey[('letterbox','apex',r['id'])]['tp']],'apex_better':[r for r in rs if bykey[('letterbox','cod',r['id'])]['tp']<bykey[('letterbox','apex',r['id'])]['tp']],'unmatched':[r for r in rs if any(bykey[('letterbox',m,r['id'])]['unmatched']>0 for m in models)]}
    for name,items in categories.items():
        sample=rng.sample(items,min(16,len(items)))
        if sample:render(sample,OUT/f'{game}-{name}.jpg')
        (OUT/f'{game}-{name}-sample.json').write_text(json.dumps([r['id'] for r in sample]))
