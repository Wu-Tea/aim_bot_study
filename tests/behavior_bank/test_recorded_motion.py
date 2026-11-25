import csv
import tempfile
import unittest
from pathlib import Path
from types import SimpleNamespace

from recorded_motion import recorded_pair
from motion_cases import first_response


class RecordedMotionTest(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        root = Path(directory.name)
        self.args = SimpleNamespace(trace=root / "pipeline.csv", motion_labels=root / "labels.csv")
        rows = []
        self.labels = []
        for index, kind in enumerate(("target_motion", "slide_rise"), 1):
            first = 10 * index
            for offset in range(3):
                ms = first + 3 * offset
                rows.append(dict(lane="V", producer_updated=1, frame_id=first + offset, tick_id=0,
                                 generation=2, sequence=first + offset, selected=1, active_sequence=0,
                                 output_delivered=0, source_present_ns=ms * 1000000,
                                 result_ready_ns=(ms + 1) * 1000000, device_end_ns=0))
            rows.append(dict(lane="C", producer_updated=0, frame_id=0, tick_id=first, generation=2,
                             sequence=0, selected=1, active_sequence=first + 1, output_delivered=1,
                             source_present_ns=0, result_ready_ns=0, device_end_ns=(first+5)*1000000))
            self.labels.append(dict(kind=kind, visible_frame=first, selected_frame=first+1,
                                    delivery_tick=first, settled_frame=first+2))
        self.write(self.args.trace, rows)

    @staticmethod
    def write(path, rows):
        with path.open("w", newline="") as stream:
            writer = csv.DictWriter(stream, fieldnames=rows[0])
            writer.writeheader()
            writer.writerows(rows)

    def test_measured_pair(self):
        self.write(self.args.motion_labels, self.labels)
        status, result = recorded_pair(self.args)
        self.assertEqual(status, "measured")
        self.assertEqual(list(result["slide_rise"].values()), [3, 1, 1, 1])

    def test_unknown_delivery_keeps_both_adjacent_intervals_unknown(self):
        self.labels[1]["delivery_tick"] = ""
        self.write(self.args.motion_labels, self.labels)
        status, result = recorded_pair(self.args)
        self.assertEqual(status, "insufficient_evidence")
        self.assertEqual(list(result["slide_rise"].values()), [3, 1, None, None])

    def test_wrong_tick_cannot_produce_a_latency(self):
        self.labels[1]["delivery_tick"] = self.labels[0]["delivery_tick"]
        self.write(self.args.motion_labels, self.labels)
        with self.assertRaises(ValueError):
            recorded_pair(self.args)


class ResponseTimeTest(unittest.TestCase):
    def test_known_delays_with_one_wrong_direction_tick_and_one_noise_spike(self):
        reference = [{"final": .2} for _ in range(40)]
        for polarity in (1, -1):
            for delay in (4, 14):
                signal = [dict(r) for r in reference]
                signal[1]["final"] -= polarity * .1
                signal[2]["final"] += polarity * .1
                for row in signal[delay:]:
                    row["final"] += polarity * .02
                self.assertEqual(first_response(signal, reference, 0, 40, "final", polarity), delay)
                self.assertIsNone(first_response(reference, reference, 0, 40, "final", polarity))


if __name__ == "__main__":
    unittest.main()
