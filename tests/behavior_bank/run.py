"""Run behavior cases against a specified native candidate. Private clips stay local."""
import argparse
import csv
import json
import subprocess
from pathlib import Path
from motion_cases import capture_timings, run_motion
from recorded_motion import recorded_pair

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]


def native_case(case, args, output):
    case_id = case["native"]
    result = subprocess.run([args.native, "--case", case_id, "--artifacts", output],
                            capture_output=True, text=True, errors="replace")
    log = result.stdout + result.stderr
    (output / "native.log").write_text(log, encoding="utf-8")
    if result.returncode == 0 and f"[PASS] {case_id} " in log:
        return "pass", {"case": case_id}
    if result.returncode == 1 and f"[FAIL] {case_id}:" in log:
        return "fail", {"diagnostic": next(line for line in log.splitlines() if "[FAIL]" in line)}
    raise RuntimeError(f"native runner exited {result.returncode}, see {output/'native.log'}")


def control_rows(args, output, variant):
    archive = args.materials
    table = output / f"{variant}.csv"
    inputs = [archive/"nov23.toml", archive/"input.txt", archive/"local"/f"{variant}.txt"]
    for path in inputs:
        if not path.is_file():
            raise FileNotFoundError(path)
    subprocess.run([args.bo7_build/"timeline_replay.exe", inputs[0], inputs[1], table, inputs[2]], check=True)
    with table.open() as stream:
        rows = list(csv.DictReader(stream))
    if len(rows) != 615:
        raise ValueError("expected 615 samples in the archived input")
    return rows


def scene_case(case, args, output):
    first = case["id"] == "BO7-L2-01"
    edge, time_ms = (0, 83.6427) if first else (1, 205.2539)
    results = {}
    for variant in ("motion-1", "motion0", "motion1", "empty"):
        rows = control_rows(args, output, variant)
        hit, = [r for r in rows if int(r["edge"]) == edge and abs(float(r["ms"])-time_ms) < .001]
        results[variant] = {field: float(hit[field]) for field in ("requested", "final", "used")}
    if first:
        results["reference_requests"] = {"nov17": .556866348, "nov23_deceleration": .790662169}
    else:
        aligned = [results[k]["requested"] for k in ("motion-1", "motion0", "motion1")]
        if min(aligned) < 0 < max(aligned):
            return "insufficient_evidence", results
    return "measured", results


def replay_identity(case, args, output, offset):
    import av
    import numpy as np

    with (args.materials/"frames.json").open() as stream:
        frames = json.load(stream)
    boxes = args.materials/"boxes.txt"
    if not boxes.is_file():
        raise FileNotFoundError(boxes)
    table = output/f"selector-{offset:+d}.csv"
    with av.open(str(args.video)) as clip, table.open("wb") as sink:
        source = iter(clip.decode(video=0))
        index, pixels = -1, None
        with subprocess.Popen([args.bo7_build/"selector_replay.exe", boxes, ".6"],
                              stdin=subprocess.PIPE, stdout=sink) as replay:
            try:
                for row in frames:
                    frame_index = max(0, row["video"] + offset)
                    if frame_index < index:
                        raise ValueError("nonmonotone video mapping")
                    while index < frame_index:
                        pixels = next(source).to_ndarray(format="bgra")[284:796, 640:1280]
                        index += 1
                    replay.stdin.write(np.ascontiguousarray(pixels).tobytes())
            finally:
                replay.stdin.close()
            if replay.wait():
                raise RuntimeError("selector replay failed")
    with table.open() as stream:
        rows = list(csv.DictReader(stream))
    if [int(r["frame"]) for r in rows] != [r["id"] for r in frames]:
        raise ValueError("selector replay did not cover the same frames")
    samples = [r for r in rows if r["frame"] in case["labels"]]
    if len(samples) != len(case["labels"]):
        raise ValueError("missing annotated frames")
    correct = [int(r["selected"]) == case["labels"][r["frame"]] for r in samples]
    ids = {int(r["generation"]) for r in samples}
    return ("pass" if all(correct) and len(ids) == 1 and 0 not in ids else "fail",
            {"correct_frames": sum(correct), "annotated_frames": len(samples),
             "observations": [[r["frame"], r["selected"], r["generation"], r["reason"]] for r in samples]})


def identity_case(case, args, output):
    evidence = {}
    verdicts = set()
    for offset in (0, -1, 1):
        verdict, result = replay_identity(case, args, output, offset)
        evidence[f"video_offset_{offset:+d}"] = result
        verdicts.add(verdict)
    if len(verdicts) > 1:
        return "insufficient_evidence", evidence
    return verdicts.pop(), evidence


def evaluate(case, args, output):
    if case.get("motion_labels"):
        return recorded_pair(args)
    if case.get("motion"):
        return run_motion(case, args, output)
    if case.get("capture"):
        return capture_timings(args)
    if case.get("native"):
        return native_case(case, args, output)
    if case["id"] in ("BO7-L2-01", "BO7-L2-02"):
        return scene_case(case, args, output)
    if case["id"] == "BO7-L2-04":
        return identity_case(case, args, output)
    if case["id"] != "BO7-L2-03":
        raise ValueError("unregistered recorded case")
    with args.timeline.open(encoding="utf-8") as stream:
        hits = [float(r["ms"]) for r in csv.DictReader(stream) if r["edge"] == "3"
                and r["event"] == "controller" and r["authority"] == "True"
                and abs(float(r["requested_x"])) >= .01 and float(r["ms"]) >= 0]
    return "insufficient_evidence", {"recorded_first_sample_ms": min(hits, default=None),
                                     "missing_label": "first eligible capture"}


def main():
    cases = json.loads((HERE/"cases.json").read_text(encoding="utf-8"))
    parser = argparse.ArgumentParser(description=__doc__)
    group = parser.add_mutually_exclusive_group()
    group.add_argument("--suite", choices=["portable", "recorded", "simulation", "machine", "all"], default="portable")
    group.add_argument("--case", choices=[c["id"] for c in cases])
    parser.add_argument("--list", action="store_true")
    parser.add_argument("--native", type=Path, default=ROOT/"native/build/Release/cod_native_base_tests.exe")
    parser.add_argument("--bo7-build", type=Path, default=ROOT/"runs/bo7-l2-timeline-20261125/build/Release")
    parser.add_argument("--materials", type=Path, default=ROOT/"runs/history-1117-jitter")
    parser.add_argument("--timeline", type=Path, default=ROOT/"runs/bo7-l2-timeline-20261125/timeline.csv")
    parser.add_argument("--video", type=Path)
    parser.add_argument("--trace", type=Path, help="single-session pipeline.csv for capture stage timings")
    parser.add_argument("--motion-labels", type=Path, help="paired video annotations for CAM-03")
    parser.add_argument("--label", default="local")
    parser.add_argument("--out", type=Path, default=ROOT/"runs/behavior-bank")
    args = parser.parse_args()
    if args.list:
        for c in cases:
            print(c["id"], c["suite"], c["question"])
        return 0
    report = []
    selected = ([case for case in cases if case["id"] == args.case] if args.case else
                [case for case in cases if args.suite in ("all", case["suite"])])
    for case in selected:
        output = args.out / case["id"]
        output.mkdir(parents=True, exist_ok=True)
        try:
            if case["id"] == "BO7-L2-04" and (args.video is None or not args.video.is_file()):
                raise FileNotFoundError("original BO7 clip required via --video")
            verdict, evidence = evaluate(case, args, output)
        except FileNotFoundError as exc:
            verdict, evidence = "missing_input", {"detail": str(exc)}
        except (ValueError, RuntimeError, OSError, ImportError, subprocess.SubprocessError, StopIteration) as exc:
            verdict, evidence = "error", {"detail": str(exc)}
        report.append(dict(id=case["id"], status=verdict, evidence=evidence))
        print(case["id"], verdict, flush=True)
    (args.out/"results.json").write_text(json.dumps({"candidate_label": args.label, "cases": report},
        ensure_ascii=False, indent=2), encoding="utf-8")
    if any(r["status"] in ("error", "missing_input") for r in report):
        return 2
    return int(any(r["status"] == "fail" for r in report))


if __name__ == "__main__":
    raise SystemExit(main())
