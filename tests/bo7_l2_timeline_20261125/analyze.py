"""Offline reconstruction of the four L2 presses in the BO7 22:28:40 clip.

Run from any directory with the repository's November 23 capture artifacts
available. PyAV decodes original video PTS; OpenCV measures background motion.
"""
import argparse
import csv
import json
from collections import defaultdict
from datetime import datetime
from pathlib import Path

import av
import cv2
import numpy as np


ROOT = Path(__file__).resolve().parents[2]
PERIOD = 1 / 120  # The archived detection export was explicitly resampled to 120 Hz.
UTC_HINT = datetime.fromisoformat("2026-11-23T22:28:40.787814+08:00")
WINDOW = (-.150, .450)


def load_session(path):
    wanted = {"controller_sample", "delivered_control_sample", "selection_decision",
              "ads_acquisition_trace", "committed_capture_observation"}
    records = defaultdict(list)
    with path.open("rb") as stream:
        meta = json.loads(next(stream))
        origin = meta["clock_steady_ns"] + round(UTC_HINT.timestamp() * 1e9) - meta["clock_utc_ns"]
        for line in stream:
            row = json.loads(line)
            if row["type"] in wanted and -1 < ((row["output_sent_ns"] or row["vision_capture_ns"]) - origin) / 1e9 < 12:
                records[row["type"]].append(row)
    return meta, origin, records


def geometry(box):
    x1, y1, x2, y2 = box
    return [(x1+x2)/2, (y1+y2)/2, (x2-x1)*.35, (y2-y1)*.35]


def align(records, boxes, origin):
    presentations = {r["source_frame_id"]: r["source_present_steady_ns"]
                     for r in records["ads_acquisition_trace"] if r["source_present_steady_available"]}
    times, shapes = [], []
    seen = set()
    for r in records["selection_decision"]:
        frame, selection = r["frame_id"], r["selection"]
        if not r["fresh_vision"] or frame in seen or frame not in presentations:
            continue
        seen.add(frame)
        t = (presentations[frame] - origin) / 1e9
        idx = selection["selected_index"]
        if .45 < t < 10.30 and 0 <= idx < len(selection["boxes"]):
            b = selection["boxes"][idx]
            if b["confidence"] >= .50:
                times.append(t)
                shapes.append(geometry(b["box"]))
    ts, xy = np.array(times), np.array(shapes)
    with boxes.open() as stream:
        frames = [json.loads(line) for line in stream]
    table = np.full((len(frames), max(len(r["detections"]) for r in frames), 4), np.inf)
    for i, r in enumerate(frames):
        if r["frame"] != i:
            raise ValueError("discontinuous video detection export")
        for j, box in enumerate(r["detections"]):
            table[i, j] = geometry(box["box"])

    def fit(mask):
        if mask.sum() < 20:
            raise ValueError("not enough common observations to align")
        candidates = []
        for offset in np.arange(-.45, .451, PERIOD / 8):
            idx = np.rint((ts[mask] + offset) / PERIOD).astype(int)
            if idx.min() < 0 or idx.max() >= len(table):
                continue
            dist = np.linalg.norm(table[idx] - xy[mask, None, :], axis=2).min(axis=1)
            candidates.append((np.minimum(dist, 20).mean(), offset, np.median(dist)))
        _, offset, residual = min(candidates)
        return dict(offset_s=float(offset), median_geometry_error=float(residual), samples=int(mask.sum()))

    return {name: fit(mask) for name, mask in (
        ("all", np.ones(len(ts), dtype=bool)), ("first_half", ts < 5), ("second_half", ts >= 5))}


def background_step(prev, gray, mask):
    pts = cv2.goodFeaturesToTrack(prev, 220, .008, 6, mask=mask)
    if pts is None or len(pts) < 20:
        return {}
    new, status, err = cv2.calcOpticalFlowPyrLK(prev, gray, pts, None, winSize=(21, 21))
    good = status.ravel().astype(bool) & (err.ravel() < 24)
    if good.sum() < 20:
        return {}
    affine, inliers = cv2.estimateAffinePartial2D(pts[good], new[good], method=cv2.RANSAC,
                                                  ransacReprojThreshold=.9)
    if affine is None:
        return {}
    result = {"inliers": int(inliers.sum()), "features": int(good.sum())}
    xy = pts[good].reshape(-1, 2)[inliers.ravel().astype(bool)]
    if len(xy) >= 40 and len(xy) >= .65 * good.sum() and np.ptp(xy[:, 0]) >= .45 * gray.shape[1]:
        center = np.array([gray.shape[1]/2, gray.shape[0]/2, 1.])
        dx, dy = 2 * (affine @ center - center[:2])
        result.update(bg_dx_px=dx, bg_dy_px=dy, bg_scale=np.hypot(*affine[0, :2]))
    return result


def video_events(video, edges, origin, offset, append):
    centers = (np.array(edges, dtype=np.int64) - origin) / 1e9 + offset
    cv2.setNumThreads(2)
    cv2.setRNGSeed(123)
    prev = mask = None
    last_t = None
    with av.open(str(video)) as container:
        for index, frame in enumerate(container.decode(video=0)):
            t = float(frame.pts * frame.time_base)
            if not np.any((t-centers >= WINDOW[0] - 2*PERIOD) & (t-centers <= WINDOW[1] + PERIOD)):
                prev = None
                continue
            gray = cv2.resize(frame.to_ndarray(format="gray"), (960, 540), interpolation=cv2.INTER_AREA)
            if mask is None:
                mask = np.zeros_like(gray)
                mask[65:355, 60:900] = 255
                mask[165:, 360:610] = 0  # Exclude central target/reticle and weapon.
            if prev is not None:
                row = background_step(prev, gray, mask)
                row.update(video_frame=index, video_pts_s=t, video_previous_pts_s=last_t)
                append(origin + round((t-offset)*1e9), "video", **row)
            prev, last_t = gray, t


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--video", type=Path, required=True)
    parser.add_argument("--log", type=Path, required=True)
    parser.add_argument("--boxes", type=Path, default=ROOT / "runs/bo7-222840/video-boxes.jsonl")
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    meta, origin, rows = load_session(args.log)
    fits = align(rows, args.boxes, origin)
    offset = fits["all"]["offset_s"]
    ctrl = sorted({r["tick_id"]: r for r in rows["controller_sample"]}.values(),
                  key=lambda r: r["physical_read_ns"])
    presses = [(a, b) for a, b in zip(ctrl, ctrl[1:]) if a["left_trigger"] < .05 <= b["left_trigger"]
               and 0 < (b["physical_read_ns"]-origin)/1e9 + offset < 10.75]
    edges = [b["physical_read_ns"] for _, b in presses]
    if len(edges) != 4:
        raise ValueError(f"expected four L2 edges in this clip, found {len(edges)}")
    events = []

    def append(ns, kind, **values):
        for i, edge in enumerate(edges, start=1):
            relative = (ns-edge)/1e9
            if WINDOW[0] <= relative <= WINDOW[1]:
                events.append(dict(edge=i, ms=round(relative*1000, 4), event=kind, steady_ns=ns,
                                   clip_s=round((ns-origin)/1e9+offset, 6), **values))

    for r in ctrl:
        append(r["physical_read_ns"], "input", tick=r["tick_id"], l2=r["left_trigger"],
               raw_x=r["physical_x"], raw_y=r["physical_y"])
        append(r["output_sent_ns"], "controller", tick=r["tick_id"], track=r["controller_target_track_id"],
               mode=r["aim_mode"], authority=r["aim_authority"], filtered_x=r["filtered_manual_x"],
               source_x=r["source_aim"][0], error_x=r["observed_error_x"], reserve_x=r["stopping_reserve_x"],
               requested_x=r["requested_assist_x"], shaped_x=r["shaped_assist_x"], final_x=r["final_x"],
               firing=r["final_fire_button"])
    for r in rows["delivered_control_sample"]:
        d = r["control"]
        if d["output_delivered"] and not d["output_disabled"]:
            append(d["applied_at_ns"], "delivery", tick=r["tick_id"], epoch=d["ads_epoch"],
                   delivered_x=d["final_right"][0], delivered_y=d["final_right"][1])
    for r in rows["committed_capture_observation"]:
        o = r["observation"]
        if o["fresh_observed"] and o["stable_coordinates_valid"]:
            append(o["captured_at_ns"], "capture", frame=o["source_frame_id"], track=o["persistent_target_id"],
                   error_x=o["stable_error"][0], consume_ns=o["controller_consume_ns"])
    for r in rows["selection_decision"]:
        if r["fresh_vision"]:
            s = r["selection"]
            scene = r.get("scene_motion_x")
            scene_fields = {"scene_status": "unrecorded" if "scene_motion_x" not in r else "unavailable"}
            if scene is not None:
                scene_fields = dict(scene_status="available", previous_frame=scene["previous_frame"],
                                    scale_delta=scene["scale_delta"], cross_axis=scene["cross_axis"],
                                    translation_px=scene["translation_px"], scene_used=scene["used"])
            append(r["vision_capture_ns"], "selection_for_capture", frame=r["frame_id"],
                   generation=s["generation_after"], selected_index=s["selected_index"], outcome=s["outcome"],
                   **scene_fields)
    video_events(args.video, edges, origin, offset, append)
    events.sort(key=lambda r: (r["edge"], r["steady_ns"], r["event"]))
    args.out.mkdir(parents=True, exist_ok=True)
    with (args.out/"timeline.csv").open("w", newline="", encoding="utf-8") as stream:
        writer = csv.DictWriter(stream, fieldnames=list(dict.fromkeys(k for r in events for k in r)))
        writer.writeheader()
        writer.writerows(events)
    summary = dict(session=meta["session_id"], reported_build=meta["build_commit"], alignments=fits,
                   edges=[dict(edge=i, clip_s=(b["physical_read_ns"]-origin)/1e9 + offset,
                               edge_bracket_ms=(b["physical_read_ns"]-a["physical_read_ns"])/1e6)
                          for i, (a,b) in enumerate(presses, 1)])
    (args.out/"alignment.json").write_text(json.dumps(summary, indent=2), encoding="utf-8")


if __name__ == "__main__":
    main()
