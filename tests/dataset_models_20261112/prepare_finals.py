"""Produce a conservative, reversible THE FINALS person training candidate.
Original images/labels/configs are read only. No teacher auto-labels or training.
"""
from pathlib import Path
from collections import Counter,defaultdict
from PIL import Image,ImageDraw
import json,re,shutil,zlib,time
import numpy as np
ROOT=Path(__file__).resolve().parents[2]
STUDY=ROOT/'runs/finals-prep-20261112'
DEST=ROOT/'models/train/thefinals-person-20261112'
SOURCE=Path('D:/datasets/The finals.v2i.yolo26')
# Conservative visible-person boxes, manually estimated from the original 320px images.
# Do not include nameplates/health bars or detached muzzle flash/weapon extents.
CORRECTIONS={
 0:{0:[117,90,175,222]},1:{0:[81,43,137,199]},2:{0:[105,50,158,129]},
 5:{0:[237,102,309,284]},6:{0:[92,80,171,246]},8:{0:[114,143,169,236]},
 9:{0:[142,115,200,211]},10:{0:[254,151,320,274]},17:{1:[139,93,198,244]},
 21:{0:[194,88,309,232]},25:{0:[52,0,146,147]},26:{0:[110,83,193,246]},
 27:{0:[275,63,320,235]},28:{0:[90,133,144,225]},30:{0:[53,157,188,320]},
 33:{0:[78,98,146,207]},34:{0:[40,93,110,193]},36:{0:[142,162,176,236]},
 37:{0:[138,124,162,174]},38:{0:[99,93,207,224]},40:{0:[108,125,192,304]},
 43:{0:[156,103,236,268]},44:{0:[76,48,164,294]},45:{0:[149,109,176,171]},
 46:{0:[130,56,199,264]},47:{0:[123,165,138,206]},48:{0:[69,74,151,287]},
 49:{0:[90,93,215,287]},50:{0:[98,94,150,188]},59:{0:[152,178,218,248]},
}
HOLD={3:'effect-obscured extent / replay-like overlay',7:'possible additional unlabelled distant person',13:'dense gas; body extent uncertain',18:'dense smoke; body extent uncertain',60:'explosion and overlapping figures; extent uncertain',61:'horizontal body / life state ambiguous',62:'tiny aerial silhouette; full extent uncertain'}
for i in range(51,59):HOLD[i]='near-zero secondary annotation; exclude whole image pending review'

def source_records():
    rows=[]
    # Preserve the previous audit IDs so every review decision can be traced.
    known=json.loads((ROOT/'runs/dataset-study-20261112/records.json').read_text())
    lookup={r['image']:r['id'] for r in known if r['game']=='finals'}
    for split in ['train','valid','test']:
        for p in sorted((SOURCE/split/'images').glob('*.jpg')):
            label=SOURCE/split/'labels'/(p.stem+'.txt')
            vals=[list(map(float,line.split())) for line in label.read_text().splitlines() if line.strip()]
            assert all(len(v)==5 and all(np.isfinite(v)) for v in vals)
            with Image.open(p) as im:assert im.size==(320,320)
            stamp=re.match(r'A(\d{13})',p.name);assert stamp,p.name
            rows.append({'id':lookup[str(p)],'image':str(p),'label':str(label),'source_split':split,'timestamp_ms':int(stamp[1]),'original_labels':vals})
    assert len(rows)==2537
    return sorted(rows,key=lambda r:r['timestamp_ms'])

def build():
    started=time.perf_counter()
    if DEST.exists():raise RuntimeError('Refusing to overwrite an existing candidate; use a new version or verify it.')
    rows=source_records();review=json.loads((STUDY/'review_sample.json').read_text());review_ids={r['id']:i for i,r in enumerate(review)}
    group=-1;previous=None
    for r in rows:
        if previous is None or r['timestamp_ms']-previous>30*60*1000:group+=1
        r['session']=group;previous=r['timestamp_ms'];i=review_ids.get(r['id']);r['review_index']=i
        labels=[list(b) for b in r['original_labels']];reasons=[];changes=[]
        if i in HOLD:reasons.append(HOLD[i])
        # A common source-class-4 convention includes UI above the head. Do not
        # silently teach that extent as person: release only reviewed examples.
        if any(int(b[0])==4 for b in labels) and i is None:reasons.append('source class 4 body/UI convention not visually reviewed')
        if any(min(b[3],b[4])*320<3 for b in labels):reasons.append('annotation side <3 source pixels; whole-image review required')
        for j,(c,x,y,w,h) in enumerate(labels):
            assert c==int(c) and 0<=c<=4 and w>0 and h>0
            assert min(x-w/2,y-h/2)>=-1e-6 and max(x+w/2,y+h/2)<=1+1e-6
            if i in CORRECTIONS and j in CORRECTIONS[i]:
                x1,y1,x2,y2=CORRECTIONS[i][j];assert 0<=x1<x2<=320 and 0<=y1<y2<=320
                new=[c,(x1+x2)/640,(y1+y2)/640,(x2-x1)/320,(y2-y1)/320]
                changes.append({'box':j,'old':labels[j],'new':new,'reason':'assistant visual estimate of visible body extent; excludes HUD; not independently adjudicated'})
                labels[j]=new
        r['hold_reasons']=reasons;r['corrections']=changes;r['person_labels']=[[0,*b[1:]] for b in labels]
        r['quality']='quarantine' if reasons else ('visual_corrected' if changes else ('visual_checked' if i is not None else 'structural_only'))
    # Exact decoded-pixel duplicate candidates; compare pixels before exclusion.
    # No provenance/checksum manifest is created. Duplicate label conflicts are held.
    seen=defaultdict(list)
    for r in rows:
        with Image.open(r['image']) as im:pixels=im.convert('RGB').tobytes()
        key=zlib.crc32(pixels)
        for other in seen[key]:
            with Image.open(other['image']) as im:equal=im.convert('RGB').tobytes()==pixels
            if equal:
                r['hold_reasons'].append('exact duplicate pixels; keep original in quarantine')
                r['quality']='quarantine';r['duplicate_of']=other['id']
                if r['person_labels']!=other['person_labels']:
                    other['hold_reasons'].append('conflicting labels on identical pixels');other['quality']='quarantine'
                break
        seen[key].append(r)
    usable=[r for r in rows if not r['hold_reasons']];groups=group+1
    counts=np.zeros((groups,7),dtype=float)
    for r in usable:
        counts[r['session'],0]+=1
        for b in r['original_labels']:counts[r['session'],1+int(b[0])]+=1
        counts[r['session'],6]+=sum(b[4]*320<16 for b in r['person_labels'])
    # Choose whole sessions using only counts/class coverage, never model scores.
    # Source classes balance coverage only; runtime output is one person class.
    rng=np.random.default_rng(20261112);target=np.array([.70,.15,.15]);best=None
    for _ in range(40000):
        assignment=rng.choice(3,groups,p=target)
        bins=np.array([counts[assignment==s].sum(axis=0) for s in range(3)])
        if np.any(bins[:,0]<150) or np.any(bins[:,1:5]<10) or np.any(bins[:,5]<1):continue
        if bins[0,6]<30 or np.any(bins[1:,6]<15):continue
        fraction=bins/counts.sum(axis=0)
        cost=float(8*np.sum((fraction[:,0]-target)**2)+np.sum((fraction[:,1:5]-target[:,None])**2))
        if best is None or cost<best[0]:best=(cost,assignment.copy(),bins.copy())
    if best is None:raise RuntimeError('No feasible session split')
    splitnames=['train','valid','test'];assignment=best[1]
    for r in rows:r['split']=splitnames[int(assignment[r['session']])]
    # All validation occurs before creating output. Never modifies source files.
    DEST.mkdir(parents=True)
    summary={'source':str(SOURCE),'output':str(DEST),'images':len(rows),'sessions':groups,'gap_ms':1800000,'seed':20261112,'split_search_uses':'counts and original class coverage only','quality_counts':dict(Counter(r['quality'] for r in rows)),'split':{},'hold_reasons':dict(Counter(reason for r in rows for reason in r['hold_reasons']))}
    for r in rows:
        section='quarantine' if r['hold_reasons'] else r['split'];name=Path(r['image']).name
        image=DEST/section/'images'/name;label=DEST/section/'labels'/(Path(name).stem+'.txt');image.parent.mkdir(parents=True,exist_ok=True);label.parent.mkdir(parents=True,exist_ok=True)
        shutil.copy2(r['image'],image)
        if r['hold_reasons']:shutil.copy2(r['label'],label) # quarantine keeps original taxonomy/labels
        else:label.write_text(''.join('0 '+' '.join(f'{v:.9f}' for v in b[1:])+'\n' for b in r['person_labels']),encoding='utf-8')
        r['output_image']=str(image.relative_to(DEST));r['output_label']=str(label.relative_to(DEST))
    for s in splitnames:
        selected=[r for r in usable if r['split']==s]
        summary['split'][s]={'images':len(selected),'boxes':sum(len(r['person_labels']) for r in selected),'sessions':sorted(set(r['session'] for r in selected)),'original_class_counts':dict(Counter(int(b[0]) for r in selected for b in r['original_labels'])),'small_height_lt16px':sum(b[4]*320<16 for r in selected for b in r['person_labels'])}
    summary['corrected_images']=sum(bool(r['corrections']) and not r['hold_reasons'] for r in rows)
    summary['corrected_boxes']=sum(len(r['corrections']) for r in rows if not r['hold_reasons'])
    summary['elapsed_seconds']=time.perf_counter()-started
    (DEST/'manifest.json').write_text(json.dumps(rows,ensure_ascii=False,indent=2),encoding='utf-8')
    (DEST/'summary.json').write_text(json.dumps(summary,ensure_ascii=False,indent=2),encoding='utf-8')
    (DEST/'data.yaml').write_text(f'path: {DEST.as_posix()}\ntrain: train/images\nval: valid/images\ntest: test/images\nnc: 1\nnames: [person]\n',encoding='utf-8')
    for n in ['README.dataset.txt','README.roboflow.txt','data.yaml']:shutil.copy2(SOURCE/n,DEST/('source-'+n))
    print(json.dumps(summary,indent=2))
    # Before/after geometries for a few clearly corrected examples.
    examples=[r for r in rows if r['review_index'] in [1,9,38,43,44,48,49,59]]
    canvas=Image.new('RGB',(1280,2*345),(24,24,24));draw=ImageDraw.Draw(canvas)
    for j,r in enumerate(examples):
        im=Image.open(r['image']).convert('RGB');d=ImageDraw.Draw(im)
        for labels,col in [(r['original_labels'],'#ff3030'),(r['person_labels'],'#00ffff')]:
            for c,x,y,w,h in labels:d.rectangle(((x-w/2)*320,(y-h/2)*320,(x+w/2)*320,(y+h/2)*320),outline=col,width=1)
        x=j%4*320;y=j//4*345;canvas.paste(im,(x,y));draw.text((x,y+322),r['id'],fill='white')
    canvas.save(STUDY/'label-corrections.jpg')
if __name__=='__main__':build()
