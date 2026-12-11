"""Freeze an existing-weight baseline on the newly grouped, corrected candidate."""
from pathlib import Path
from PIL import Image
import numpy as np
import json,os,subprocess,ast
ROOT=Path(__file__).resolve().parents[2];OUT=ROOT/'runs/finals-prep-20261112';DATA=ROOT/'models/train/thefinals-person-20261112'
rows=[r for r in json.loads((DATA/'manifest.json').read_text()) if not r['hold_reasons'] and r['split']!='train']
with (OUT/'evaluation.bgra').open('wb') as dst:
    for r in rows:
        im=Image.open(DATA/r['output_image']).convert('RGB').resize((512,512),Image.Resampling.BILINEAR)
        frame=Image.new('RGB',(640,512),(114,114,114));frame.paste(im,(64,0));rgb=np.asarray(frame)
        bgra=np.empty((512,640,4),dtype=np.uint8);bgra[:,:,:3]=rgb[:,:,::-1];bgra[:,:,3]=255;dst.write(bgra.tobytes())
tree=ast.parse((Path(__file__).parent/'score.py').read_text());ns={}
exec(compile(ast.Module(body=[n for n in tree.body if isinstance(n,ast.FunctionDef) and n.name in ['iou','match']],type_ignores=[]),'metrics','exec'),ns)
env=os.environ.copy();env['PATH']=str(ROOT/'native/build/Release')+';D:/env/TensorRT-10.15.1.29/lib;C:/Program Files/NVIDIA GPU Computing Toolkit/CUDA/v13.1/bin;'+env['PATH']
models={'cod':ROOT/'models/archive/general/cod-body-20260604/best_480x384.engine','apex':ROOT/'models/archive/apex/expanded-20261005/apex_expanded_480x384.engine'};result={}
for name,model in models.items():
    path=OUT/(name+'.jsonl')
    with (OUT/(name+'.log')).open('w') as log:
        subprocess.run([str(ROOT/'runs/dataset-study-20261112/build/Release/infer_dataset.exe'),str(model),str(OUT/'evaluation.bgra'),str(path),'.01'],env=env,stdout=log,stderr=subprocess.STDOUT,check=True)
    predictions=[json.loads(l) for l in path.open()];assert len(predictions)==len(rows)
    for split in ['valid','test']:
        tp=total=unmatched=images=small_tp=small=0
        for index,(r,p) in enumerate(zip(rows,predictions)):
            assert p['frame']==index
            if r['split']!=split:continue
            images+=1
            gt=[[(x-w/2)*512+64,(y-h/2)*512,(x+w/2)*512+64,(y+h/2)*512] for c,x,y,w,h in r['person_labels']]
            pb=[b for b in p['boxes'] if b[4]>=.4 and b[5]==0]
            _,flags,used,_=ns['match'](pb,gt,[])
            total+=len(gt);tp+=sum(flags);unmatched+=len(flags)-sum(flags)
            for i,b in enumerate(r['person_labels']):
                if b[4]*320<16:small+=1;small_tp+=i in used
        result[f'{name}/{split}']={'images':images,'gt':total,'tp':tp,'unmatched_predictions':unmatched,'annotated_recall':tp/total,'annotated_precision':tp/max(tp+unmatched,1),'source_height_lt16px':[small_tp,small]}
    print(name,'done',flush=True)
(OUT/'baseline.json').write_text(json.dumps(result,indent=2));(OUT/'evaluation_ids.json').write_text(json.dumps([r['id'] for r in rows]));print(json.dumps(result,indent=2))
