from pathlib import Path
import json,bisect
ROOT=Path(__file__).resolve().parents[2];DATA=ROOT/'models/train/thefinals-person-20261112'
rows=json.loads((DATA/'manifest.json').read_text());summary=json.loads((DATA/'summary.json').read_text())
assert len(rows)==2537 and len({r['id'] for r in rows})==2537
sessions={};times={s:[] for s in ['train','valid','test']};counts={s:0 for s in times};seen=set()
for r in rows:
    image=DATA/r['output_image'];label=DATA/r['output_label']
    assert image.is_file() and label.is_file()
    assert image.read_bytes()==Path(r['image']).read_bytes(),r['id']
    source_labels=[list(map(float,l.split())) for l in Path(r['label']).read_text().splitlines() if l.strip()]
    assert source_labels==r['original_labels'],r['id']
    if r['hold_reasons']:
        assert Path(r['output_image']).parts[0]=='quarantine'
        assert label.read_bytes()==Path(r['label']).read_bytes()
        continue
    assert Path(r['output_image']).parts[0]==r['split']
    assert r['session'] not in sessions or sessions[r['session']]==r['split']
    sessions[r['session']]=r['split'];times[r['split']].append(r['timestamp_ms']);counts[r['split']]+=1
    assert image.name not in seen;seen.add(image.name)
    output=[list(map(float,l.split())) for l in label.read_text().splitlines() if l.strip()]
    assert len(output)==len(r['person_labels'])
    for actual,expected in zip(output,r['person_labels']):
        assert actual[0]==0 and max(abs(a-b) for a,b in zip(actual,expected))<1e-8
        _,x,y,w,h=actual
        assert w>0 and h>0 and min(x-w/2,y-h/2)>=-1e-8 and max(x+w/2,y+h/2)<=1+1e-8
for s in times:
    assert counts[s]==summary['split'][s]['images']
    others=sorted(t for o,ts in times.items() if o!=s for t in ts)
    for t in times[s]:
        j=bisect.bisect_left(others,t)
        assert min(abs(t-v) for v in others[max(0,j-1):j+1])>1800000
for s in ['valid','test']:assert summary['split'][s]['small_height_lt16px']>=15
# The study's snapshots are read-only checks; this script never restores files.
for p in (ROOT/'runs/dataset-study-20261112/config-before').iterdir():
    target=ROOT/'config.toml' if p.name=='config.toml' else ROOT/'profiles/library'/p.name
    assert p.read_bytes()==target.read_bytes(),str(target)
print('PASS: 2537 source copies, labels/mapping, quarantine isolation, session/time separation, tiny-target coverage and unchanged configurations')
