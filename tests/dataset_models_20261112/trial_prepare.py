"""Create a bounded mixed-data experiment at the production tensor geometry."""
from pathlib import Path
from PIL import Image,ImageDraw,ImageOps
import json,random,yaml
import numpy as np
ROOT=Path(__file__).resolve().parents[2];OUT=ROOT/'runs/finals-trial-20261112'
DATA=OUT/'dataset';SOURCE=ROOT/'models/train/thefinals-person-20261112'
# Reviewed visible-body extents; uncertain additional people and smoke frames excluded.
FRIEND_BOXES={0:[134,117,180,239],1:[48,145,108,262],3:[65,104,93,158],
4:[[169,134,224,245],[292,108,320,191]],5:[210,80,277,228],6:[79,172,96,211],7:[193,77,255,249],
8:[157,119,200,179],9:[90,126,144,259],10:[191,137,228,220],12:[98,118,178,265],
13:[137,108,178,213],15:[178,93,233,240],16:[164,81,219,244],17:[158,72,254,218],
19:[53,111,98,242],20:[137,94,210,288],21:[190,99,222,172],23:[152,137,179,220]}
def labels(path):
    b=[list(map(float,l.split())) for l in path.read_text().splitlines() if l.strip()]
    assert all(len(x)==5 and x[0]==0 and 0<x[3]<=1 and 0<x[4]<=1 for x in b)
    return b
def old_pool(name,split):
    root=ROOT/'training_data/assembled'/name
    ims={p.stem:p for p in (root/'images'/split).iterdir() if p.is_file()}
    result=[]
    for p in sorted((root/'labels'/split).glob('*.txt')):
        if p.stem not in ims:continue
        b=labels(p)
        if b:result.append({'id':name+'-'+p.stem,'image':str(ims[p.stem]),'labels':b,'source':'generic','source_split':split})
    return result
def padded(row,size):
    w,h=size
    im=Image.open(row['image']).convert('RGB');iw,ih=im.size
    scale=min(w/iw,h/ih);nw,nh=round(iw*scale),round(ih*scale);dx,dy=(w-nw)//2,(h-nh)//2
    out=Image.new('RGB',(w,h),(114,114,114));out.paste(im.resize((nw,nh),Image.Resampling.BILINEAR),(dx,dy))
    b=[[0,(x*nw+dx)/w,(y*nh+dy)/h,bw*nw/w,bh*nh/h] for c,x,y,bw,bh in row['labels']]
    return out,b
def main():
    assert not DATA.exists(),'refuse dataset overwrite'
    rng=random.Random(20261112)
    manifest=json.loads((SOURCE/'manifest.json').read_text());rows=[]
    for r in manifest:
        if r['hold_reasons'] or r['split']=='test':continue
        rows.append({'id':r['id'],'image':r['image'],'labels':r['person_labels'],'source':'finals','session':r['session'],'split':r['split']})
    friends=json.loads((OUT/'friend-review.json').read_text())
    for i,b in FRIEND_BOXES.items():
        r=friends[i];boxes=b if isinstance(b[0],list) else [b]
        assert r['session'] in [0,2,4,5,6,7,8,11] and len(r['original_labels'])==len(boxes)
        fixed=[[0,(x1+x2)/640,(y1+y2)/640,(x2-x1)/320,(y2-y1)/320] for x1,y1,x2,y2 in boxes]
        rows.append({'id':r['id'],'image':r['image'],'labels':fixed,'source':'finals_friend_review','session':r['session'],'split':'train','review_index':i,'original_labels':r['original_labels']})
    # Mix old sources that actually trained this checkpoint. No unreviewed empty labels.
    for name,n in [('old_sources_body_only_with_negatives_20260604',400),('roboflow_manual_core_visible_body_v1',300)]:
        for r in rng.sample(old_pool(name,'train'),n):r['split']='train';rows.append(r)
    review=json.loads((OUT/'generic-review.json').read_text())
    for i in [15,16,18]:
        label=Path(review[i]);root=label.parents[2];im=next((root/'images/train').glob(label.stem+'.*'))
        assert not label.read_text().strip()
        rows.append({'id':'reviewed-bg-'+label.stem,'image':str(im),'labels':[],'source':'reviewed_background','split':'train','review_index':i})
    # Old-source diagnostics are retention checks, not independent generalization evidence.
    retention=[]
    for name in ['old_sources_body_only_eval_20260604','roboflow_manual_core_visible_body_v1']:
        retention+=rng.sample(old_pool(name,'test'),120)
    train_names={Path(r['image']).name for r in rows if r['split']=='train'}
    assert not any(Path(r['image']).name in train_names for r in retention)
    for r in rows:
        split='val' if r['split']=='valid' else 'train';im,b=padded(r,(480,384))
        folder=DATA/split
        (folder/'images').mkdir(parents=True,exist_ok=True);(folder/'labels').mkdir(exist_ok=True)
        # PNG stores the one intentional training resize without extra JPEG loss.
        im.save(folder/'images'/(r['id']+'.png'))
        (folder/'labels'/(r['id']+'.txt')).write_text('\n'.join(' '.join(f'{x:.9f}' for x in box) for box in b))
    (DATA/'data.yaml').write_text(yaml.safe_dump({'path':str(DATA),'train':'train/images','val':'val/images','names':{0:'person'}},sort_keys=False))
    (OUT/'training-manifest.json').write_text(json.dumps(rows,indent=2))
    (OUT/'retention.json').write_text(json.dumps(retention,indent=2))
    with (OUT/'retention.bgra').open('wb') as f:
        for r in retention:
            im,b=padded(r,(640,512));a=np.asarray(im);bgra=np.empty((512,640,4),np.uint8);bgra[:,:,:3]=a[:,:,::-1];bgra[:,:,3]=255;f.write(bgra.tobytes())
            r['gt']=[[(x-bw/2)*640,(y-bh/2)*512,(x+bw/2)*640,(y+bh/2)*512] for c,x,y,bw,bh in b]
    (OUT/'retention.json').write_text(json.dumps(retention,indent=2))
    from collections import Counter
    counts=Counter((r['split'],r['source']) for r in rows)
    report={'counts':{str(k):v for k,v in counts.items()},'train_images':sum(r['split']=='train' for r in rows),'validation_images':sum(r['split']=='valid' for r in rows),'retention_images':len(retention),'supplement_reviewed':24,'supplement_used':len(FRIEND_BOXES),'train_tensor':[384,480],'seed':20261112}
    (OUT/'preparation.json').write_text(json.dumps(report,indent=2));print(json.dumps(report,indent=2))
if __name__=='__main__':main()
