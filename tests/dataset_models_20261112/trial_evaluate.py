"""Native production-path inference, fixed annotation scoring and paired timings."""
from pathlib import Path
import ast,json,os,subprocess,sys,random
import numpy as np
ROOT=Path(__file__).resolve().parents[2];OUT=ROOT/'runs/finals-trial-20261112';PREP=ROOT/'runs/finals-prep-20261112'
EXE=ROOT/'runs/dataset-study-20261112/build/Release/infer_dataset.exe'
ENV=os.environ.copy();ENV['PATH']=str(ROOT/'native/build/Release')+';D:/env/TensorRT-10.15.1.29/lib;C:/Program Files/NVIDIA GPU Computing Toolkit/CUDA/v13.1/bin;'+ENV['PATH']
MODELS={'cod':ROOT/'models/archive/general/cod-body-20260604/best_480x384.engine','base':ROOT/'models/archive/candidates/thefinals-trial-20261112/base/person.engine','candidate':ROOT/'models/archive/candidates/thefinals-trial-20261112/candidate/person.engine','apex':ROOT/'models/archive/apex/expanded-20261005/apex_expanded_480x384.engine'}
tree=ast.parse((Path(__file__).parent/'score.py').read_text());ns={}
exec(compile(ast.Module(body=[n for n in tree.body if isinstance(n,ast.FunctionDef) and n.name in ['iou','match']],type_ignores=[]),'metrics','exec'),ns)
def infer(model,frames,dest,conf='.01'):
    assert not dest.exists(),f'refuse result overwrite: {dest}'
    with dest.with_suffix('.log').open('w') as log:
        subprocess.run([str(EXE),str(MODELS[model]),str(frames),str(dest),conf],env=ENV,stdout=log,stderr=subprocess.STDOUT,check=True)
def predictions(path):
    rows=[json.loads(l) for l in path.open()]
    assert all(r['frame']==i for i,r in enumerate(rows));return rows
def finals_rows():
    rows=json.loads((ROOT/'models/train/thefinals-person-20261112/manifest.json').read_text())
    byid={r['id']:r for r in rows};ids=json.loads((PREP/'evaluation_ids.json').read_text());rows=[byid[i] for i in ids]
    for r in rows:r['gt']=[[(x-w/2)*512+64,(y-h/2)*512,(x+w/2)*512+64,(y+h/2)*512] for c,x,y,w,h in r['person_labels']]
    return rows
def score(rows,preds,conf):
    assert len(rows)==len(preds)
    tp=gt=fp=small=small_tp=0;detail=[]
    for r,p in zip(rows,preds):
        pb=[b for b in p['boxes'] if b[4]>=conf and b[5]==0]
        _,flags,used,_=ns['match'](pb,r['gt'],[])
        tp+=sum(flags);gt+=len(r['gt']);fp+=len(flags)-sum(flags)
        for i,b in enumerate(r.get('person_labels',[])):
            if b[4]*320<16:small+=1;small_tp+=i in used
        detail.append({'id':r['id'],'gt':len(r['gt']),'tp':sum(flags),'unmatched':len(flags)-sum(flags),'matched_indices':sorted(used)})
    p=tp/max(tp+fp,1);rec=tp/max(gt,1)
    return {'images':len(rows),'gt':gt,'tp':tp,'unmatched_predictions':fp,'precision':p,'recall':rec,'f1':2*p*rec/max(p+rec,1e-12),'small':[small_tp,small]},detail
def run(kind):
    if kind=='base':
        infer('base',PREP/'evaluation.bgra',OUT/'finals-base.jsonl')
        infer('cod',OUT/'retention.bgra',OUT/'retention-cod.jsonl')
        a=predictions(PREP/'cod.jsonl');b=predictions(OUT/'finals-base.jsonl')
        overlaps=[];confidence_deltas=[];missing=extra=0
        for x,y in zip(a,b):
            p=[v for v in x['boxes'] if v[4]>=.4 and v[5]==0];q=[v for v in y['boxes'] if v[4]>=.4 and v[5]==0]
            kept,flags,used,assigned=ns['match'](q,[v[:4] for v in p],[],.9)
            missing+=len(p)-len(used);extra+=len(flags)-sum(flags)
            for box,i in zip(kept,assigned):
                if i>=0:overlaps.append(ns['iou'](box,p[i]));confidence_deltas.append(abs(box[4]-p[i][4]))
        report={'frames':len(a),'matched_iou_ge_0_9':len(overlaps),'old_unmatched':missing,'new_unmatched':extra,'iou_median':float(np.median(overlaps)),'confidence_abs_delta_median':float(np.median(confidence_deltas)),'note':'Metadata lineage plus same-weight rebuild behavior; not proof of byte-identical TensorRT tactics.'}
        (OUT/'lineage.json').write_text(json.dumps(report,indent=2));print(report)
    elif kind=='candidate':
        infer('candidate',PREP/'evaluation.bgra',OUT/'finals-candidate.jsonl')
        infer('candidate',OUT/'retention.bgra',OUT/'retention-candidate.jsonl')
    elif kind=='timing':
        framefile=ROOT/'runs/dataset-study-20261112/timing.bgra'
        assert framefile.exists()
        result={}
        for rep in range(3):
            names=['cod','base','candidate','apex'];random.Random(20261112+rep).shuffle(names)
            for m in names:
                p=OUT/f'timing-{rep}-{m}.jsonl';infer(m,framefile,p,'.4');data=predictions(p)
                result[f'{rep}/{m}']={field:{k:float(v) for k,v in zip(['mean','p50','p95'],[np.mean([r[field] for r in data]),np.median([r[field] for r in data]),np.percentile([r[field] for r in data],95)])} for field in ['wall_ms','preprocess_ms','infer_ms','decode_ms','output_wait_ms']}
        (OUT/'timing.json').write_text(json.dumps(result,indent=2));print('timing complete')
    elif kind=='report':
        allrows=finals_rows();result={};detail={}
        for model in ['cod','base','apex','candidate']:
            p=(PREP/(model+'.jsonl')) if model in ['cod','apex'] else OUT/f'finals-{model}.jsonl'
            pred=predictions(p)
            for split in ['valid','test']:
                ids=[i for i,r in enumerate(allrows) if r['split']==split]
                for conf in [.4,.65]:
                    key=f'finals/{split}/{conf}/{model}';result[key],detail[key]=score([allrows[i] for i in ids],[pred[i] for i in ids],conf)
        rows=json.loads((OUT/'retention.json').read_text())
        for model in ['cod','candidate']:
            for conf in [.4,.65]:
                key=f'retention/{conf}/{model}';result[key],detail[key]=score(rows,predictions(OUT/f'retention-{model}.jsonl'),conf)
        uncertainty={}
        for conf in [.4,.65]:
            a=detail[f'finals/test/{conf}/cod'];b=detail[f'finals/test/{conf}/candidate'];rng=np.random.default_rng(20261112)
            delta=np.array([y['tp']-x['tp'] for x,y in zip(a,b)]);gt=np.array([x['gt'] for x in a]);indices=rng.integers(0,len(a),(4000,len(a)))
            boot=delta[indices].sum(1)/gt[indices].sum(1)
            uncertainty[str(conf)]={'recall_delta_ci95_image_bootstrap':np.quantile(boot,[.025,.975]).tolist(),'gained_boxes':sum(len(set(y['matched_indices'])-set(x['matched_indices'])) for x,y in zip(a,b)),'lost_boxes':sum(len(set(x['matched_indices'])-set(y['matched_indices'])) for x,y in zip(a,b)),'note':'Images within two held-out sessions correlated; this is descriptive and may understate uncertainty.'}
        (OUT/'comparison.json').write_text(json.dumps(result,indent=2));(OUT/'per-image.json').write_text(json.dumps(detail,indent=2));(OUT/'uncertainty.json').write_text(json.dumps(uncertainty,indent=2));print(json.dumps(result,indent=2))
if __name__=='__main__':run(sys.argv[1])
