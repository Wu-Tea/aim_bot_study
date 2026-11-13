"""Prepare targeted visual review without modifying source annotations."""
from pathlib import Path
from PIL import Image,ImageDraw
import json,random
ROOT=Path(__file__).resolve().parents[2];OUT=ROOT/'runs/finals-prep-20261112'
OUT.mkdir(parents=True,exist_ok=True)
rows=[r for r in json.loads((ROOT/'runs/dataset-study-20261112/records.json').read_text()) if r['game']=='finals']
byid={r['id']:r for r in rows};rng=random.Random(112611)
# Known geometrically ambiguous cases from earlier baseline inspection plus extremes.
ids=['finals-valid-02024','finals-valid-02140','finals-test-02466','finals-valid-02159','finals-valid-01797','finals-test-02385','finals-valid-01964','finals-valid-01908','finals-valid-02015','finals-valid-01826','finals-valid-02111','finals-test-02504']
for c in range(5):ids += [r['id'] for r in rng.sample([r for r in rows if any(int(b[0])==c for b in r['labels'])],8)]
ids += [r['id'] for r in sorted(rows,key=lambda r:min(b[3]*320 for b in r['labels']))[:8]]
ids += [r['id'] for r in sorted(rows,key=lambda r:min(b[4]/b[3] for b in r['labels']))[:8]]
ids=list(dict.fromkeys(ids));sample=[byid[i] for i in ids]
(OUT/'review_sample.json').write_text(json.dumps(sample,indent=2),encoding='utf-8')
for start in range(0,len(sample),12):
    canvas=Image.new('RGB',(1280,3*350),(24,24,24));d=ImageDraw.Draw(canvas)
    for j,r in enumerate(sample[start:start+12]):
        im=Image.open(r['image']).convert('RGB');draw=ImageDraw.Draw(im)
        for k,(c,x,y,w,h) in enumerate(r['labels']):
            b=[(x-w/2)*320,(y-h/2)*320,(x+w/2)*320,(y+h/2)*320];draw.rectangle(b,outline='#00ff00',width=1);draw.text((b[0],max(0,b[1]-10)),f'{k}:{int(c)}',fill='#ffff00')
        x=j%4*320;y=j//4*350;canvas.paste(im,(x,y));d.text((x,y+320),f'{start+j} {r["id"]}',fill='white')
    canvas.save(OUT/f'review-{start//12}.jpg')
print('review frames',len(sample))
