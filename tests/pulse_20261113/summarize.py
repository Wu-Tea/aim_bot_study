import json,csv,pathlib,collections
import numpy as np
import matplotlib
matplotlib.use('Agg')
import matplotlib.pyplot as plt
root=pathlib.Path(__file__).resolve().parents[2];p=root/'runs/pulse-fix-20261113'
def vision(tag):return [json.loads(s) for s in (p/tag/'vision.jsonl').open()]
def csvrows(path):return list(csv.DictReader(path.open()))
a,b=vision('before04'),vision('final-production')
strong=lambda x:[(d['box'],d['conf'],d['class']) for d in x['detections'] if d['conf']>=.4]
summary={'frames':len(a),'strong_raw_differences':sum(strong(x)!=strong(y) for x,y in zip(a,b)),'full_clip_targets':[sum(x['has_target'] for x in r) for r in [a,b]],'added_target_frames':sum(not x['has_target'] and y['has_target'] for x,y in zip(a,b)),'lost_target_frames':sum(x['has_target'] and not y['has_target'] for x,y in zip(a,b))}
summary['focus_targets']=[sum(x['has_target'] for x in r if 7.7<=x['t']<10.2) for r in [a,b]]
before=csvrows(p/'log-before.csv');after=csvrows(p/'log-after.csv')
summary['log_replay_invalid_motion_ticks_21_790_to_21_820']=[sum(x['valid']=='0' for x in r if 21.790<=float(x['wall'])<=21.820) for r in [before,after]]
summary['video_control_replay']=[]
for name,path in [('before',p/'before/replay.csv'),('after',p/'video-after.csv')]:
 r=[x for x in csvrows(path) if 7.7<=float(x['t'])<10.2]
 summary['video_control_replay'].append({'variant':name,'ticks':len(r),'no_target_ticks':sum(x['id']=='0' for x in r),'ids':len({x['id'] for x in r}-{'0'}),'invalid_motion_ticks':sum(x['motion_valid']=='0' for x in r)})
aa=[];bb=[]
for seed in [13013,71113,99071,880301]:
 aa+=csvrows(p/f'scenarios/before-{seed}/cases.csv');bb+=csvrows(p/f'scenarios/after-{seed}/cases.csv')
d=np.array([float(y['mean_error'])-float(x['mean_error']) for x,y in zip(aa,bb)])
quiet=d[[i for i,x in enumerate(aa) if x['manual']=='0']]
summary['scenarios']={'cases_per_variant':len(bb),'ticks_per_variant':sum(int(x['ticks']) for x in bb),'violations_after':sum(int(x['violations']) for x in bb),'mean_error_delta_all':float(d.mean()),'worst_mean_error_delta_all':float(d.max()),'no_manual_cases':len(quiet),'mean_error_delta_no_manual':float(quiet.mean()),'worst_mean_error_delta_no_manual':float(quiet.max())}
summary['performance']={}
for variant in ['old','new']:
 summary['performance'][variant]=[]
 for i in range(1,4):
  r=vision(f'perf-{variant}-{i}');tim=np.array([x['selector_ms'] for x in r]);infer=np.array([x['infer_ms'] for x in r])
  summary['performance'][variant].append({'selector_mean_ms':float(tim.mean()),'selector_p95_ms':float(np.percentile(tim,95)),'infer_mean_ms':float(infer.mean())})
summary['relay_performance']={v:[json.loads((p/f'relay-{v}-{i}.json').read_text()) for i in range(1,4)] for v in ['before','after']}
(p/'summary.json').write_text(json.dumps(summary,indent=2))
plt.rcParams['font.sans-serif']=['Microsoft YaHei'];plt.rcParams['axes.unicode_minus']=False
fig,axes=plt.subplots(2,1,figsize=(11,6.5),sharex=True)
for label,rows,color in [('修复前',before,'#d04c3a'),('修复后',after,'#087f74')]:
 r=[x for x in rows if 21.74<=float(x['wall'])<=21.85];t=[float(x['wall']) for x in r]
 axes[0].plot(t,[float(x['motion']) for x in r],label=label,color=color)
 axes[1].plot(t,[float(x['out']) for x in r],label=label,color=color)
for ax in axes:ax.axvline(21.789,color='#777',ls='--',label='已知手动透传');ax.grid(alpha=.2);ax.legend()
axes[0].set_ylabel('横向运动补偿');axes[1].set_ylabel('横向输出');axes[1].set_xlabel('本地时间 23:58:ss（日志驱动开放回放，非修改后实机输出）')
fig.suptitle('真实手动透传仍然生效，运动估计不再被当作未知而清空')
fig.tight_layout();fig.savefig(p/'delivery-fix.png',dpi=150)
print(json.dumps({k:v for k,v in summary.items() if k not in ['performance','relay_performance']},indent=2))
