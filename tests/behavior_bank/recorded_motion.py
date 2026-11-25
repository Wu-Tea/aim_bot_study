"""Join manually reviewed game-video events to the same session's V/C rows."""
import csv


def recorded_pair(args):
    if args.motion_labels is None:
        return "insufficient_evidence", {"missing": "matched slide-rise and target-motion video labels"}
    if args.trace is None:
        raise FileNotFoundError("supply the matching pipeline.csv via --trace")
    with args.motion_labels.open(encoding="utf-8-sig") as stream:
        labels = list(csv.DictReader(stream))
    kinds = {"slide_rise", "target_motion"}
    if len(labels) != 2 or {r.get("kind") for r in labels} != kinds:
        raise ValueError("expected one slide_rise and one target_motion from one session")
    def number(row, key):
        if key not in row:
            raise ValueError(f"missing column {key}")
        return int(row[key]) if row[key] else None

    frames = {number(r, key) for r in labels for key in ("visible_frame", "selected_frame", "settled_frame")}
    ticks = {number(r, "delivery_tick") for r in labels}
    by_frame, by_tick = {}, {}
    with args.trace.open(encoding="utf-8-sig") as stream:
        reader = csv.DictReader(stream)
        required = {"lane","producer_updated","frame_id","tick_id","generation","sequence","selected",
                    "active_sequence","output_delivered","source_present_ns","result_ready_ns","device_end_ns"}
        missing = required - set(reader.fieldnames or ())
        if missing:
            return "insufficient_evidence", {"missing_trace_columns": sorted(missing)}
        for row in reader:
            if row["lane"] == "V" and int(row["producer_updated"]) and int(row["frame_id"]) in frames:
                frame = int(row["frame_id"])
                if frame in by_frame:
                    raise ValueError(f"duplicate fresh frame {frame}")
                by_frame[frame] = row
            if row["lane"] == "C" and int(row["tick_id"]) in ticks:
                tick = int(row["tick_id"])
                if tick in by_tick:
                    raise ValueError(f"duplicate tick {tick}")
                by_tick[tick] = row

    result = {}
    for label in labels:
        evidence = result[label["kind"]] = {}
        for key in ("visible_frame", "selected_frame", "settled_frame", "delivery_tick"):
            value = number(label, key)
            if value is not None and value not in (by_tick if key == "delivery_tick" else by_frame):
                raise ValueError(f"{key} {value} absent from trace")
        visible = by_frame.get(number(label, "visible_frame"))
        selected = by_frame.get(number(label, "selected_frame"))
        settled = by_frame.get(number(label, "settled_frame"))
        delivered = by_tick.get(number(label, "delivery_tick"))
        if selected and (not int(selected["selected"]) or not int(selected["generation"])):
            raise ValueError("labeled first usable frame has no selected identity")
        if delivered and not int(delivered["output_delivered"]):
            raise ValueError("labeled delivery tick did not deliver output")
        if selected and delivered and int(delivered["active_sequence"]) < int(selected["sequence"]):
            raise ValueError("labeled delivery predates use of the selected observation")
        if delivered and selected and int(delivered["generation"]) != int(selected["generation"]):
            raise ValueError("labeled output and observation disagree on identity")
        def stamp(row, field):
            if row is None:
                return None
            return int(row[field]) or None
        stamps = [stamp(visible, "source_present_ns"), stamp(selected, "source_present_ns"),
                  stamp(selected, "result_ready_ns"), stamp(delivered, "device_end_ns"),
                  stamp(settled, "source_present_ns")]
        observed = [s for s in stamps if s is not None]
        if observed != sorted(observed):
            raise ValueError("event timestamps contradict the annotated order")
        metrics = ("visible_to_selected_frame_ms", "selected_frame_to_ready_ms",
                   "ready_to_delivery_ms", "delivery_to_visible_recovery_ms")
        for metric, a, b in zip(metrics, stamps, stamps[1:]):
            evidence[metric] = None if a is None or b is None else (b - a) / 1e6
    complete = all(v is not None for case in result.values() for v in case.values())
    return ("measured" if complete else "insufficient_evidence"), result
