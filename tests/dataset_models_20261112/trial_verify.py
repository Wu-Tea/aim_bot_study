"""Validate derived geometry and split ownership, without changing source data."""
from pathlib import Path
from PIL import Image
import json,sys
sys.path.insert(0,str(Path(__file__).parent))
from trial_prepare import ROOT,OUT,DATA,padded,FRIEND_BOXES
rows=json.loads((OUT/'training-manifest.json').read_text())
assert len({r['id'] for r in rows})==len(rows)==2412
for r in rows:
    split='val' if r['split']=='valid' else 'train'
    assert Image.open(DATA/split/'images'/(r['id']+'.png')).size==(480,384)
    got=[list(map(float,l.split())) for l in (DATA/split/'labels'/(r['id']+'.txt')).read_text().splitlines()]
    _,expected=padded(r,(480,384));assert len(got)==len(expected)
    for a,b in zip(got,expected):
        assert all(abs(x-y)<=1e-8 for x,y in zip(a,b))
        # Existing source labels use six decimal places at the image edge.
        assert a[0]==0 and min(a[1]-a[3]/2,a[2]-a[4]/2)>=-1e-6 and max(a[1]+a[3]/2,a[2]+a[4]/2)<=1+1e-6
    if r['source']=='finals_friend_review':
        b=FRIEND_BOXES[r['review_index']];boxes=b if isinstance(b[0],list) else [b]
        assert r['labels']==[[0,(a+c)/640,(b+d)/640,(c-a)/320,(d-b)/320] for a,b,c,d in boxes]
train={r['session'] for r in rows if r['split']=='train' and 'session' in r}
val={r['session'] for r in rows if r['split']=='valid'}
assert not train & val and not train & {3,10} and val=={1,9}
assert (ROOT/'models/archive/general/cod-body-20260604/best.pt').read_bytes()==(ROOT/'models/archive/candidates/thefinals-trial-20261112/base/person.pt').read_bytes()
import subprocess
subprocess.run([sys.executable,str(Path(__file__).parent/'verify_finals.py')],check=True)
print('PASS: mixed dataset geometry/labels, reviewed supplements, fixed train/valid/test sessions and unchanged base weights/configs')
