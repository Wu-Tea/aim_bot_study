"""Targeted checks for the exact metric functions and unchanged personal configs."""
from pathlib import Path
import ast,json
ROOT=Path(__file__).resolve().parents[2];OUT=ROOT/'runs/dataset-study-20261112'
# Extract pure functions without rerunning scoring/plotting on import.
tree=ast.parse((Path(__file__).parent/'score.py').read_text(encoding='utf-8'));ns={}
exec(compile(ast.Module(body=[n for n in tree.body if isinstance(n,ast.FunctionDef) and n.name in ['iou','match']],type_ignores=[]),'metric_functions','exec'),ns)
iou,match=ns['iou'],ns['match']
assert iou([0,0,10,10],[0,0,10,10])==1
assert iou([0,0,10,10],[10,0,20,10])==0
# A small head/torso label inside a full person box must NOT count as IoU=.5.
assert iou([0,0,20,20],[0,0,10,10])==.25
assert match([[0,0,20,20,.9]],[[0,0,10,10]],[])[1]==[0]
# Duplicate predictions cannot inflate recall; confidence determines assignment order.
kept,flags,used,_=match([[0,0,10,10,.8],[0,0,10,10,.9]],[[0,0,10,10]],[])
assert flags==[1,0] and kept[0][4]==.9 and used=={0}
assert match([[0,0,10,10,.9]],[],[[0,0,10,10]])[1]==[]
rows=json.loads((OUT/'evaluation.json').read_text())
for mode in ['letterbox','mw4_roi']:
    group=[r for r in rows if r['mode']==mode]
    assert [r['frame'] for r in group]==list(range(len(group)))
    for model in ['cod','apex']:
        preds=[json.loads(line) for line in (OUT/f'{mode}-{model}.jsonl').open()]
        assert len(preds)==len(group)
        assert [r['frame'] for r in preds]==list(range(len(group)))
for p in (OUT/'config-before').iterdir():
    target=ROOT/'config.toml' if p.name=='config.toml' else ROOT/'profiles/library'/p.name
    assert p.read_bytes()==target.read_bytes(),str(target)
print('Metric edge cases, all prediction/frame mappings, and unchanged configuration bytes: PASS')
