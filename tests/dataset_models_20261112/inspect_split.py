from pathlib import Path
from collections import Counter
import json,random
import numpy as np
from PIL import Image,ImageDraw
ROOT=Path(__file__).resolve().parents[2];OUT=ROOT/'runs/dataset-study-20261112'
records=json.loads((OUT/'records.json').read_text());result={}
for game in ['finals','mw4']:
    rows=[r for r in records if r['game']==game];thumb=[];hashes=[]
    for r in rows:
        im=Image.open(r['image']).convert('L')
        thumb.append(np.asarray(im.resize((32,32)),dtype=np.int16).ravel())
        a=np.asarray(im.resize((9,8)));hashes.append(np.packbits((a[:,1:]>a[:,:-1]).ravel()))
    thumb=np.array(thumb);hashes=np.array(hashes);train=np.array([i for i,r in enumerate(rows) if r['split']=='train']);ev=[i for i,r in enumerate(rows) if r['split']!='train'];lut=np.array([i.bit_count() for i in range(256)])
    pairs=[]
    for i in ev:
        distance=lut[np.bitwise_xor(hashes[train],hashes[i])].sum(axis=1);candidates=train[distance<=4]
        if not len(candidates):continue
        delta=np.mean(np.abs(thumb[candidates]-thumb[i]),axis=1);j=int(np.argmin(delta))
        if delta[j]<=5:pairs.append({'eval':rows[i]['id'],'train':rows[int(candidates[j])]['id'],'gray32_mae':float(delta[j])})
    result[game]={'eval_count':len(ev),'near_duplicate_candidates':len(pairs),'rule':'dHash Hamming <=4 AND grayscale 32x32 MAE <=5; candidate screen, not proof of pixel identity','pairs':pairs}
    byid={r['id']:r for r in rows};canvas=Image.new('RGB',(1280,4*340),(24,24,24));d=ImageDraw.Draw(canvas)
    for j,pair in enumerate(sorted(pairs,key=lambda p:p['gray32_mae'])[:8]):
        x=j%2*640;y=j//2*340
        for k,role in enumerate(['eval','train']):
            im=Image.open(byid[pair[role]]['image']).convert('RGB').resize((315,315));canvas.paste(im,(x+k*320,y));d.text((x+k*320,y+317),pair[role]+f" MAE={pair['gray32_mae']:.2f}",fill='white')
    canvas.save(OUT/f'{game}-split-neighbors.jpg')
    print(game,len(pairs),'/',len(ev),flush=True)
(OUT/'split_neighbors.json').write_text(json.dumps(result,indent=2))
# Blind sample: selected without looking at predictions, test split only.
rng=random.Random(122611);test=[r for r in records if r['game']=='mw4' and r['split']=='test']
sample=rng.sample([r for r in test if r['labels']],32)+rng.sample([r for r in test if not r['labels']],16)
(OUT/'mw4-manual-sample.json').write_text(json.dumps(sample,indent=2))
for start in range(0,len(sample),8):
    canvas=Image.new('RGB',(1280,4*660),(24,24,24));d=ImageDraw.Draw(canvas)
    for j,r in enumerate(sample[start:start+8]):
        im=Image.open(r['image']).convert('RGB');draw=ImageDraw.Draw(im)
        for x in range(0,640,80):draw.line((x,0,x,640),fill=(80,80,80));draw.text((x+2,2),str(x),fill='white')
        for y in range(80,640,80):draw.line((0,y,640,y),fill=(80,80,80));draw.text((2,y+2),str(y),fill='white')
        x=j%2*640;y=j//2*660;canvas.paste(im,(x,y));d.text((x,y+641),f"{start+j}: {r['id']} original_labels={len(r['labels'])}",fill='white')
    canvas.save(OUT/f'mw4-manual-{start//8}.jpg')
