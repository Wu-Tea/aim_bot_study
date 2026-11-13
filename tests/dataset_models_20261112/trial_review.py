"""Training-only supplement review; never change the fixed Finals holdout."""
from pathlib import Path
from PIL import Image, ImageDraw
import json, random
ROOT=Path(__file__).resolve().parents[2]
OUT=ROOT/'runs/finals-trial-20261112'
OUT.mkdir(parents=True,exist_ok=True)
rows=json.loads((ROOT/'models/train/thefinals-person-20261112/manifest.json').read_text())
pool=[r for r in rows if r['session'] in [0,2,4,5,6,7,8,11] and r['hold_reasons']==['source class 4 body/UI convention not visually reviewed']]
sample=random.Random(20261112).sample(pool,24)
(OUT/'friend-review.json').write_text(json.dumps(sample,indent=2))
for start in [0,12]:
    canvas=Image.new('RGB',(1280,1050),(20,20,20));draw=ImageDraw.Draw(canvas)
    for j,r in enumerate(sample[start:start+12]):
        im=Image.open(r['image']).convert('RGB');d=ImageDraw.Draw(im)
        for c,x,y,w,h in r['original_labels']:
            d.rectangle(((x-w/2)*320,(y-h/2)*320,(x+w/2)*320,(y+h/2)*320),outline='yellow')
        x=j%4*320;y=j//4*350;canvas.paste(im,(x,y));draw.text((x,y+320),f'{start+j} {r["id"]}',fill='white')
    canvas.save(OUT/f'friend-review-{start//12}.jpg')
print('24 training-session-only source-class-4 frames ready')
