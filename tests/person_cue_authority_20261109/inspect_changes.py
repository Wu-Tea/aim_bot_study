"""Render recorded-frame evidence around changed target presence, not an accuracy score."""
import csv
import json
import pickle
import subprocess
from pathlib import Path

import matplotlib
matplotlib.use('Agg')
import matplotlib.pyplot as plt
import numpy as np
from matplotlib.patches import Rectangle

ROOT = Path(__file__).resolve().parents[2]
OUT = ROOT / 'runs/person-cue-authority-20261109'
clips = json.loads((ROOT / 'runs/new-video-study-20261025/selected.json').read_text(encoding='utf-8')) + json.loads(
    (ROOT / 'runs/cue-motion-20261025/selected.json').read_text(encoding='utf-8'))
fig, axes = plt.subplots(4, 3, figsize=(15, 16), layout='constrained')
for row_index, (name, indices) in enumerate([
    ('E04', [80, 81, 83]), ('v07', [330, 336, 346]),
    ('q1', [2375, 2376, 2386]), ('q2', [1470, 1471, 1496])
]):
    folder = OUT if name == 'E04' else OUT / 'adjacent'
    records = {v: list(csv.DictReader((folder / f'{name}-{v}.csv').open())) for v in ['before', 'after']}
    if name == 'E04':
        manifest = json.loads((ROOT / 'runs/incident-20261102/manifest.json').read_text(encoding='utf-8'))
        stamps = json.loads((OUT / 'E04-frames.json').read_text(encoding='utf-8'))
        data = pickle.load((ROOT / 'runs/incident-20261102/index.pkl').open('rb'))
        by_ns = {str(r['vision_capture_ns']): r for r in data['selection']}
        frames, detections, decoded = [], [], {}
        for i in indices:
            frame_index = round(stamps[i]['video_s'] * 120)
            if frame_index not in decoded:
                raw = subprocess.check_output(['ffmpeg', '-v', 'error', '-ss', str(frame_index / 120),
                    '-i', manifest['source_video'], '-frames:v', '1', '-vf', 'crop=640:512:640:284',
                    '-f', 'rawvideo', '-pix_fmt', 'rgb24', 'pipe:1'])
                decoded[frame_index] = np.frombuffer(raw, dtype=np.uint8).reshape(512, 640, 3)
            frames.append(decoded[frame_index])
            detections.append(by_ns[records['after'][i]['ns']]['selection']['boxes'])
    else:
        clip = next(c for c in clips if c['id'] == name)
        hdr = name.startswith('q')
        base = ROOT / ('runs/cue-motion-20261025/before-hdr' if hdr else 'runs/new-video-fix-20261025/final') / name
        all_detections = [json.loads(line)['detections'] for line in (base / 'vision.jsonl').read_text().splitlines()]
        detections = [[d for d in all_detections[i] if d['class'] == 0] for i in indices]
        vf = "select='" + '+'.join(f'eq(n,{i})' for i in indices) + "',crop=640:512"
        if hdr:
            vf += ',zscale=t=linear:npl=100,format=gbrpf32le,zscale=p=bt709,tonemap=tonemap=mobius:desat=0,zscale=t=bt709:m=bt709:r=full'
        raw = subprocess.check_output(['ffmpeg', '-v', 'error', '-i', clip['path'], '-vf', vf,
                                       '-fps_mode', 'passthrough', '-frames:v', '3', '-f', 'rawvideo', '-pix_fmt', 'rgb24', 'pipe:1'])
        frames = np.frombuffer(raw, dtype=np.uint8).reshape(3, 512, 640, 3)
    for column, (i, frame, boxes) in enumerate(zip(indices, frames, detections)):
        ax = axes[row_index, column]
        ax.imshow(frame)
        for box in boxes:
            x1, y1, x2, y2 = box['box']
            ax.add_patch(Rectangle((x1, y1), x2-x1, y2-y1, fill=False, edgecolor='lime', linewidth=1))
        for version, color, marker in [('before', 'orange', 'x'), ('after', 'cyan', '+')]:
            r = records[version][i]
            if r['has_target'] == '1':
                ax.scatter(float(r['x']), float(r['y']), c=color, marker=marker, s=110, linewidths=2)
        ax.set_title(f"{name} index {i}: {records['before'][i]['source'] or 'none'} -> {records['after'][i]['source'] or 'none'}", fontsize=10)
        ax.set(xlim=(240, 460), ylim=(400, 140))
fig.suptitle('Logged boxes (green), previous aim (orange x), current aim (cyan +). No marker means no output.')
fig.savefig(OUT / 'changed-frame-review.png', dpi=120)
