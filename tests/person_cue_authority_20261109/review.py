"""Review selector behavior changes; target presence is not accuracy ground truth."""
import argparse
import csv
import json
from collections import Counter
from pathlib import Path

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--output', type=Path, required=True)
out = parser.parse_args().output


def read(path):
    with path.open(encoding='utf-8-sig', newline='') as stream:
        return list(csv.DictReader(stream))


report = []
for folder, names in [(out, ['E15', 'E17', 'E27', 'E76', 'E41', 'E36', 'E04']),
                      (out / 'adjacent', ['v01', 'v06', 'v07', 'q1', 'q2'])]:
    for name in names:
        before, after = [read(folder / f'{name}-{v}.csv') for v in ['before', 'after']]
        assert len(before) == len(after)
        gained, lost, sources, points = [], [], Counter(), 0
        for i, (b, a) in enumerate(zip(before, after)):
            assert b['ns'] == a['ns']
            if b['has_target'] == '0' and a['has_target'] == '1':
                gained.append(i)
            if b['has_target'] == '1' and a['has_target'] == '0':
                lost.append(i)
            if b['has_target'] == a['has_target'] == '1':
                if b['source'] != a['source']:
                    sources[b['source'] + ' -> ' + a['source']] += 1
                points += abs(float(b['x']) - float(a['x'])) > .001 or abs(float(b['y']) - float(a['y'])) > .001
        reasons = Counter('/'.join(after[i][k] for k in ['outcome', 'reason', 'gates']) for i in lost)
        item = dict(case=name, frames=len(after), gained=gained, lost=lost,
                    lost_reasons=dict(reasons), source_changes=dict(sources), changed_points=points)
        report.append(item)
        print(name, 'frames', len(after), 'gained', len(gained), 'lost', len(lost), 'sources', dict(sources))
(out / 'replay-review.json').write_text(json.dumps(report, indent=2), encoding='utf-8')
