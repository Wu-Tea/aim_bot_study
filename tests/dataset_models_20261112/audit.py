from pathlib import Path
from collections import Counter,defaultdict
from PIL import Image,ImageDraw,ImageOps
import json,random,math
ROOT=Path(__file__).resolve().parents[2]
OUT=ROOT/'runs/dataset-study-20261112'
DATA={'finals':Path('D:/datasets/The finals.v2i.yolo26'),'mw4':Path('D:/datasets/MW4.v9-mw4v1.8.yolo26')}
def sheet(items,path):
    canvas=Image.new('RGB',(1200,((len(items)+3)//4)*265),(24,24,24)); draw=ImageDraw.Draw(canvas)
    for j,r in enumerate(items):
        im=Image.open(r['image']).convert('RGB');w,h=im.size;d=ImageDraw.Draw(im)
        for c,x,y,bw,bh in r['labels']:
            col=['#ff4040','#00ffff','#ffff00','#ff00ff','#00ff00'][int(c)%5]
            box=((x-bw/2)*w,(y-bh/2)*h,(x+bw/2)*w,(y+bh/2)*h)
            d.rectangle(box,outline=col,width=2);d.text((box[0],max(0,box[1]-11)),str(int(c)),fill=col)
        thumb=ImageOps.contain(im,(296,235));x=j%4*300;y=j//4*265
        canvas.paste(thumb,(x,y));draw.text((x,y+237),f"{r['id']} {w}x{h} classes="+','.join(str(int(v[0])) for v in r['labels']),fill='white')
    canvas.save(path)
records=[];summary={}
for game,base in DATA.items():
    dims=Counter();classes=Counter();splitstats={};bad=[];classitems=defaultdict(list);origins=defaultdict(set)
    for split in ['train','valid','test']:
        imgs=sorted((base/split/'images').glob('*'));nbox=0;empty=0
        for p in imgs:
            if p.suffix.lower() not in ['.jpg','.jpeg','.png','.webp']:continue
            with Image.open(p) as im:w,h=im.size
            dims[f'{w}x{h}']+=1;lp=base/split/'labels'/(p.stem+'.txt');labels=[]
            if not lp.exists():bad.append([str(p),'missing label'])
            else:
                for i,line in enumerate(lp.read_text().splitlines()):
                    if not line.strip():continue
                    try:
                        vals=list(map(float,line.split()))
                        if len(vals)!=5 or not all(math.isfinite(v) for v in vals):raise ValueError('not 5 finite numbers')
                        c,x,y,bw,bh=vals
                        if c!=int(c) or not 0<=c<(5 if game=='finals' else 1):raise ValueError('bad class')
                        if not (0<=x<=1 and 0<=y<=1 and 0<bw<=1 and 0<bh<=1):raise ValueError('bad coordinates')
                        labels.append(vals);classes[int(c)]+=1
                    except ValueError as e:bad.append([str(lp),i,str(e)])
            r={'id':f'{game}-{split}-{len(records):05d}','game':game,'split':split,'image':str(p),'width':w,'height':h,'labels':labels}
            records.append(r);nbox+=len(labels);empty+=not labels
            for c in set(int(v[0]) for v in labels):classitems[c].append(r)
            origins[p.stem.split('.rf.')[0]].add(split)
        splitstats[split]={'images':len(imgs),'boxes':nbox,'empty_labels':empty}
    summary[game]={'splits':splitstats,'dimensions':dims,'classes':classes,'invalid':bad,'same_original_name_across_splits':sum(len(s)>1 for s in origins.values())}
    rng=random.Random(20261112)
    for c,items in classitems.items():
        sample=rng.sample(items,min(16,len(items)));sheet(sample,OUT/f'{game}-class{c}.jpg')
    sample=rng.sample([r for r in records if r['game']==game and r['split']!='train'],24)
    sheet(sample,OUT/f'{game}-eval-sample.jpg')
(OUT/'records.json').write_text(json.dumps(records),encoding='utf-8')
(OUT/'audit.json').write_text(json.dumps(summary,indent=2),encoding='utf-8')
print(json.dumps(summary,indent=2))
