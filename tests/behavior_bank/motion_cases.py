"""Paired measurements under the same observed positions, clock and delivered work."""
import csv
import math
import subprocess
from collections import defaultdict


def first_response(rows, reference, start, end, field, polarity):
    streak = 0
    for t in range(start, end):
        delta = float(rows[t][field]) - float(reference[t][field])
        streak = streak + 1 if polarity * delta >= .01 else 0
        if streak == 3:
            return t - 2
    return None


def run_motion(case, args, output):
    task = case["motion"]
    table = output / "trace.csv"
    with table.open("wb") as sink:
        subprocess.run([args.bo7_build / "motion_benchmark.exe", task], stdout=sink, check=True)
    with table.open() as stream:
        rows = list(csv.DictReader(stream))
    if task == "acquisition":
        if len(rows) != 12:
            raise ValueError("expected 12 acquisition runs")
        runs = [{k: int(v) for k, v in row.items()} for row in rows]
        return "measured", {"runs": runs, "unreached_by_575_ms": sum(r["first_entry_ms"] < 0 for r in runs)}

    groups = defaultdict(list)
    for row in rows:
        groups[int(row["onset"]), int(row["interval"]), int(row["sign"]), row["source"], row["trajectory"]].append(row)
    if len(groups) != 48:
        raise ValueError("incomplete paired replay")
    observations = []
    for onset in (25, 245):
        for interval in (6, 10):
            for sign in (-1, 1):
                for source in ("camera", "target"):
                    def arm(name):
                        seq = groups[onset, interval, sign, source, name]
                        other = groups[onset, interval, sign, "target", name]
                        if (len(seq) != onset + 151 or len(seq) != len(other)
                                or any(int(row["t"]) != t or row["offset"] != other[t]["offset"]
                                       for t, row in enumerate(seq))):
                            raise ValueError("clock or screen trajectory differs across the pair")
                        return seq

                    returning, hold, rest = arm("return"), arm("hold"), arm("rest")
                    for phase, control, event, end, direction in (
                            ("onset", rest, onset, onset + 40, sign),
                            ("return", hold, onset + 40, onset + 150, -sign)):
                        fresh = next(t for t in range(event, end) if returning[t]["fresh"] == "1"
                                     and returning[t]["offset"] != control[t]["offset"])
                        polarity = direction if task == "horizontal" else -direction
                        result = {"onset": onset, "interval": interval, "sign": sign, "source": source,
                                  "phase": phase, "event_to_capture_ms": fresh - 2 - event,
                                  "capture_to_available_ms": 2, "mode_at_first_observation": returning[fresh]["mode"],
                                  "ticks_without_initial_identity": sum(r["generation"] != "1" for r in returning[event:end]),
                                  "x_scene_used_ticks": sum(r["used"] == "1" for r in returning[event:end])}
                        for field in ("request", "final"):
                            tick = first_response(returning, control, event, end, field, polarity)
                            if tick is not None and tick < fresh:
                                raise ValueError("response before the first changed observation")
                            result["available_to_" + field + "_ms"] = None if tick is None else tick - fresh
                        observations.append(result)
    return "measured", {"samples": observations, "threshold_stick": .01, "consecutive_ticks": 3}


def capture_timings(args):
    if args.trace is None:
        raise FileNotFoundError("supply the pipeline.csv from one capture via --trace")
    boundaries = {
        "acquire": ("capture_begin_ns", "capture_acquired_ns"),
        "copy_submit": ("capture_copy_begin_ns", "capture_copy_return_ns"),
        "flush": ("capture_copy_return_ns", "capture_flush_return_ns"),
        "release": ("capture_release_begin_ns", "capture_release_return_ns"),
        "capture_to_ready": ("capture_begin_ns", "result_ready_ns"),
    }
    durations = {stage: [] for stage in boundaries}
    with args.trace.open(encoding="utf-8-sig") as stream:
        reader = csv.DictReader(stream)
        required = {"lane", "producer_updated", "frame_id"}
        required.update(key for pair in boundaries.values() for key in pair)
        missing = required - set(reader.fieldnames or ())
        if missing:
            return "insufficient_evidence", {"missing_columns": sorted(missing)}
        seen = set()
        for r in reader:
            if r["lane"] != "V" or not int(r["producer_updated"]):
                continue
            frame = int(r["frame_id"])
            if frame in seen:
                raise ValueError(f"duplicate fresh frame {frame}")
            seen.add(frame)
            order = [int(r[key]) for key in ("capture_begin_ns", "capture_acquired_ns", "capture_copy_begin_ns",
                     "capture_copy_return_ns", "capture_flush_return_ns", "capture_release_begin_ns",
                     "capture_release_return_ns", "result_ready_ns")]
            if order[0] <= 0 or order != sorted(order):
                raise ValueError(f"incomplete or inverted timestamps on frame {frame}")
            for stage, (a, b) in boundaries.items():
                durations[stage].append(((int(r[b]) - int(r[a])) / 1e6, frame))
    if not seen:
        return "insufficient_evidence", {"fresh_frames": 0}
    evidence = {"fresh_frames": len(seen), "trace": str(args.trace), "stages_ms": {}}
    for stage, samples in durations.items():
        samples.sort()
        evidence["stages_ms"][stage] = {
            "p95": samples[math.ceil(len(samples) * .95) - 1][0],
            "p99": samples[math.ceil(len(samples) * .99) - 1][0],
            "max": samples[-1][0], "max_frame_id": samples[-1][1]}
    slow_frame = durations["capture_to_ready"][-1][1]
    evidence["slowest_frame_stages_ms"] = {
        stage: next(ms for ms, frame in samples if frame == slow_frame) for stage, samples in durations.items()}
    return "measured", evidence
