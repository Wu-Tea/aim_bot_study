"""Display representative gains, losses and unmatched predictions after evaluation."""
from pathlib import Path
from PIL import Image,ImageDraw
import json,sys,random
sys.path.insert(0,str(Path(__file__).parent))
import trial_evaluate as t
rows=t.finals_rows();cod=t.predictions(t.PREP/'cod.jsonl');new=t.predictions(t.OUT/'finals-candidate.jsonl')
detail=json.loads((t.OUT/'per-image.json').read_text())
a={r['id']:r for r in detail['finals/test/0.4/cod']};b={r['id']:r for r in detail['finals/test/0.4/candidate']}
categories={'gained':[r for r in rows if r['id'] in a and set(b[r['id']]['matched_indices'])-set(a[r['id']]['matched_indices'])],
    'lost':[r for r in rows if r['id'] in a and set(a[r['id']]['matched_indices'])-set(b[r['id']]['matched_indices'])],
    'extra_unmatched':[r for r in rows if r['id'] in a and b[r['id']]['unmatched']>a[r['id']]['unmatched']]}
indices={r['id']:i for i,r in enumerate(rows)};selection={}
for category,pool in categories.items():
    sample=random.Random(20261112).sample(pool,min(8,len(pool)));selection[category]=[r['id'] for r in sample]
    if not sample:continue
    canvas=Image.new('RGB',(1280,((len(sample)+3)//4)*350),(20,20,20));draw=ImageDraw.Draw(canvas)
    for j,r in enumerate(sample):
        im=Image.open(r['image']).convert('RGB');d=ImageDraw.Draw(im);i=indices[r['id']]
        for c,x,y,w,h in r['person_labels']:d.rectangle(((x-w/2)*320,(y-h/2)*320,(x+w/2)*320,(y+h/2)*320),outline='lime',width=2)
        for ps,color in [(cod,'red'),(new,'cyan')]:
            for box in ps[i]['boxes']:
                if box[4]<.4 or box[5]!=0:continue
                xy=[(box[0]-64)/1.6,box[1]/1.6,(box[2]-64)/1.6,box[3]/1.6]
                d.rectangle(xy,outline=color,width=1)
        x=j%4*320;y=j//4*350;canvas.paste(im,(x,y));draw.text((x,y+320),r['id'],fill='white')
    canvas.save(t.OUT/f'cases-{category}.jpg')
(t.OUT/'case-selection.json').write_text(json.dumps(selection,indent=2));print({k:len(v) for k,v in categories.items()})
