from pathlib import Path
import subprocess,os,json,time,sys
ROOT=Path(__file__).resolve().parents[2];OUT=ROOT/'runs/dataset-study-20261112'
models={'cod':ROOT/'models/archive/general/cod-body-20260604/best_480x384.engine','apex':ROOT/'models/archive/apex/expanded-20261005/apex_expanded_480x384.engine'}
env=os.environ.copy();env['PATH']=str(ROOT/'native/build/Release')+';D:/env/TensorRT-10.15.1.29/lib;C:/Program Files/NVIDIA GPU Computing Toolkit/CUDA/v13.1/bin;'+env['PATH']
exe=OUT/'build/Release/infer_dataset.exe'
jobs=[(mode,name,'') for mode in ['letterbox','mw4_roi'] for name in models]
jobs += [('timing',name,f'-{r}') for r in range(3) for name in (['cod','apex'] if r%2==0 else ['apex','cod'])]
if '--timing-only' in sys.argv:jobs=[job for job in jobs if job[0]=='timing']
result=[]
for mode,name,suffix in jobs:
    dest=OUT/f'{mode}-{name}{suffix}.jsonl'
    start=time.perf_counter()
    with (OUT/f'{mode}-{name}{suffix}.log').open('w') as log:
        confidence='.4' if mode=='timing' else '.01'
        p=subprocess.run([str(exe),str(models[name]),str(OUT/(mode+'.bgra')),str(dest),confidence],stdout=log,stderr=subprocess.STDOUT,env=env)
    item={'mode':mode,'model':name,'suffix':suffix,'confidence':float(confidence),'exit_code':p.returncode,'seconds':time.perf_counter()-start}
    print(json.dumps(item),flush=True);result.append(item)
    if p.returncode:raise RuntimeError('See diagnostic log: '+str(dest.with_suffix('.log')))
(OUT/('timing_runs.json' if '--timing-only' in sys.argv else 'native_runs.json')).write_text(json.dumps(result,indent=2),encoding='utf-8')
