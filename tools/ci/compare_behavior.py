"""Compare matched release simulations. Keep simulation time separate from CPU cost."""
import csv
import math
from pathlib import Path
from statistics import median
import subprocess
import sys

PLANT = "BaseBodyLock.range_response_delayed_plant_sweep"
TRANSFER = "BaseEndToEnd.transfer_delayed_plant"
ARRIVAL_TOLERANCE_MS = 8
POSITION_TOLERANCE_PX = 1


def rows(path, keys):
    result = {}
    with path.open() as stream:
        for row in csv.DictReader(stream):
            key = tuple(row[column] for column in keys)
            if key in result:
                raise ValueError(f"{path}: duplicate {key}")
            parsed = {k: float(v) for k, v in row.items()}
            if not all(map(math.isfinite, parsed.values())):
                raise ValueError(f"{path}: nonfinite measurement at {key}")
            result[key] = parsed
    if not result:
        raise ValueError(f"{path}: empty report")
    return result


def pairs(before, after, filename, keys):
    a, b = (rows(directory / filename, keys) for directory in (before, after))
    if a.keys() != b.keys():
        raise ValueError(f"{filename}: changed input cases: {set(a) ^ set(b)}")
    return ((key, a[key], b[key]) for key in a)


def time_regressed(previous, current, tolerance):
    return previous >= 0 and (current < 0 or current > previous + tolerance)


def transfer_latency(row, field):
    selected, effect = row["first_b_ms"], row[field]
    if effect < 0:
        return -1
    if selected < 0 or effect < selected:
        raise ValueError(f"{field}: effect at {effect} before B selection at {selected}")
    # The first gesture starts at 300 ms and ends at 1000 ms. Later slots
    # may acquire a different generation and must not complete this gesture.
    if field == "first_effect_ms" and not 300 <= selected <= effect < 1000:
        return -1
    if field == "first_gesture_camera_ms":
        sent = effect - row["actuator_delay_ms"]
        if not 300 <= selected <= sent < 1000 or not 0 <= row["first_effect_ms"] <= sent:
            raise ValueError(f"{field}: camera sample does not belong to the first B gesture")
    return effect - selected


def compare(before, after):
    for key, a, b in pairs(before, after, "range-response-plant.csv", ("seed", "case")):
        for field in ("ticks", "time_ms", "cap", "delay_ms", "noise_px", "initial_px", "radius_px", "minimum_stick"):
            if a[field] != b[field]:
                raise ValueError(f"plant {key}: changed input {field}")
        for field in ("first_within_8_ms", "first_within_2_ms"):
            if time_regressed(a[field], b[field], ARRIVAL_TOLERANCE_MS):
                raise ValueError(f"plant {key} {field}: {a[field]} -> {b[field]}")
        for field in ("peak_overshoot_px", "final_px"):
            if abs(b[field]) > abs(a[field]) + POSITION_TOLERANCE_PX:
                raise ValueError(f"plant {key} {field}: {a[field]} -> {b[field]}")
        settled, travel = b["settled_within_2_ms"], b["tail_excess_250ms_px"]
        if travel < 0 or (settled != -1 and not (
                0 <= b["first_within_2_ms"] <= settled <= b["ticks"] - 40 and abs(b["final_px"]) <= 2)):
            raise ValueError(f"plant {key}: inconsistent settling measurements")
        if "settled_within_2_ms" in a:
            previous = a["settled_within_2_ms"]
            if time_regressed(previous, settled, ARRIVAL_TOLERANCE_MS):
                raise ValueError(f"plant {key} settled_within_2_ms: {previous} -> {settled}")
            if 0 <= previous <= a["ticks"] - 250 and travel > a["tail_excess_250ms_px"] + POSITION_TOLERANCE_PX:
                raise ValueError(f"plant {key} tail_excess_250ms_px: {a['tail_excess_250ms_px']} -> {travel}")
    costs = {k: ([], []) for k in ("controller_us", "selector_us")}
    for key, a, b in pairs(before, after, "transfer-plant.csv",
                           ("seed", "duration", "hz", "scenario", "directional_selection")):
        for field in ("first_b_ms", "first_effect_ms"):
            if time_regressed(a[field], b[field], 1000 / a["hz"]):
                raise ValueError(f"transfer {key} {field}: {a[field]} -> {b[field]}")
        for field in ("first_effect_ms", "first_gesture_camera_ms"):
            current = transfer_latency(b, field)
            if field not in a:  # Older dev reports only timestamp the output command.
                continue
            if field == "first_gesture_camera_ms" and a["actuator_delay_ms"] != b["actuator_delay_ms"]:
                raise ValueError(f"transfer {key}: changed input actuator_delay_ms")
            previous = transfer_latency(a, field)
            if time_regressed(previous, current, 1000 / a["hz"]):
                raise ValueError(f"transfer {key} selection to {field}: {previous} -> {current} ms")
        if b["source_error_mean"] > a["source_error_mean"] + 1:
            raise ValueError(f"transfer {key} mean error: {a['source_error_mean']} -> {b['source_error_mean']} px")
        for field, (old, new) in costs.items():
            old.append(a[field])
            new.append(b[field])
    return {k: (median(old), median(new)) for k, (old, new) in costs.items()}


def main():
    base, candidate, output = map(Path, sys.argv[1:])
    flagged = set()
    for attempt in range(3):
        sides = [("base", base), ("candidate", candidate)]
        for name, exe in (sides if attempt % 2 == 0 else reversed(sides)):
            folder = output / str(attempt) / name
            folder.mkdir(parents=True, exist_ok=True)
            for case in (PLANT, TRANSFER):
                subprocess.run([exe.resolve(), "--case", case, "--artifacts", folder.resolve()], check=True)
        folder = output / str(attempt)
        measurements = compare(folder / "base", folder / "candidate")
        slow = {k for k, (a, b) in measurements.items() if b > a + max(.1, a * .20)}
        print(f"round {attempt + 1}: median CPU microseconds (base, candidate) {measurements}", flush=True)
        flagged = slow if attempt == 0 else flagged & slow
        if not flagged:
            return
    raise SystemExit(f"Repeated CPU cost regression: {sorted(flagged)}")


if __name__ == "__main__":
    main()
