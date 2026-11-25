"""Negative controls for the CI comparator, including plausible measurement changes."""
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest

from compare_behavior import compare


class ComparisonTests(unittest.TestCase):
    def setUp(self):
        tmp = TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.base, self.candidate = (Path(tmp.name) / x for x in ("base", "candidate"))
        for folder in (self.base, self.candidate):
            folder.mkdir()
            (folder / "range-response-plant.csv").write_text(
                "seed,case,ticks,time_ms,cap,delay_ms,noise_px,initial_px,radius_px,minimum_stick,"
                "first_within_8_ms,first_within_2_ms,peak_overshoot_px,final_px,"
                "settled_within_2_ms,tail_excess_250ms_px\n"
                "17,1,2000,40,1,10,.2,120,250,.1,113,180,2,.2,180,.1\n")
            (folder / "transfer-plant.csv").write_text(
                "seed,duration,hz,scenario,directional_selection,first_b_ms,first_effect_ms,"
                "source_error_mean,controller_us,selector_us,actuator_delay_ms,first_gesture_camera_ms\n"
                "17,2000,100,0,1,320,330,2,1.2,.5,6,336\n")

    def change(self, file, old, new):
        path = self.candidate / file
        text = path.read_text()
        self.assertIn(old, text)
        path.write_text(text.replace(old, new))

    def test_same_inputs_pass(self):
        self.assertEqual(compare(self.base, self.candidate)["selector_us"], (.5, .5))

    def test_less_overshoot_but_later_arrival(self):
        self.change("range-response-plant.csv", "113,180,2,.2", "141,207,0,.1")
        with self.assertRaisesRegex(ValueError, "first_within_8_ms"):
            compare(self.base, self.candidate)

    def test_first_entry_and_endpoint_hide_hold_regressions(self):
        path = self.candidate / "range-response-plant.csv"
        original = path.read_text()
        for new, reason in (("189,.1", "settled_within_2_ms"),
                            ("-1,.1", "settled_within_2_ms"),
                            ("180,1.11", "tail_excess_250ms_px"),
                            ("1980,.1", "inconsistent settling")):
            with self.subTest(new=new):
                path.write_text(original.replace(",180,.1\n", f",{new}\n"))
                with self.assertRaisesRegex(ValueError, reason):
                    compare(self.base, self.candidate)

    def test_legacy_plant_keeps_arrival_gate(self):
        path = self.base / "range-response-plant.csv"
        path.write_text("\n".join(line.rsplit(",", 2)[0] for line in path.read_text().splitlines()))
        compare(self.base, self.candidate)
        self.change("range-response-plant.csv", "113,180", "125,180")
        with self.assertRaisesRegex(ValueError, "first_within_8_ms"):
            compare(self.base, self.candidate)

    def test_same_selection_with_missing_camera_response(self):
        self.change("transfer-plant.csv", "320,330", "320,-1")
        with self.assertRaisesRegex(ValueError, "first_effect_ms"):
            compare(self.base, self.candidate)

    def test_earlier_selection_masks_slower_control(self):
        self.change("transfer-plant.csv", "320,330", "305,330")
        with self.assertRaisesRegex(ValueError, "selection to first_effect_ms: 10.0 -> 25.0"):
            compare(self.base, self.candidate)

    def test_later_generation_cannot_complete_first_gesture(self):
        self.change("transfer-plant.csv", ",6,336", ",6,-1")
        with self.assertRaisesRegex(ValueError, "selection to first_gesture_camera_ms"):
            compare(self.base, self.candidate)

    def test_single_capture_tolerance_includes_boundary(self):
        self.change("transfer-plant.csv", "320,330", "310,330")
        compare(self.base, self.candidate)

    def test_later_slot_cannot_be_reported_as_first_camera_effect(self):
        self.change("transfer-plant.csv", ",6,336", ",6,1956")
        with self.assertRaisesRegex(ValueError, "does not belong to the first B gesture"):
            compare(self.base, self.candidate)

    def test_legacy_report_still_guards_selection_to_command(self):
        path = self.base / "transfer-plant.csv"
        path.write_text("\n".join(line.rsplit(",", 2)[0] for line in path.read_text().splitlines()))
        compare(self.base, self.candidate)
        self.change("transfer-plant.csv", "320,330", "305,330")
        with self.assertRaisesRegex(ValueError, "selection to first_effect_ms"):
            compare(self.base, self.candidate)

    def test_easier_starting_position(self):
        self.change("range-response-plant.csv", ",120,", ",60,")
        with self.assertRaisesRegex(ValueError, "changed input initial_px"):
            compare(self.base, self.candidate)

    def test_omitted_seed(self):
        self.change("transfer-plant.csv", "\n17,", "\n18,")
        with self.assertRaisesRegex(ValueError, "changed input cases"):
            compare(self.base, self.candidate)

    def test_nonfinite_timing(self):
        self.change("transfer-plant.csv", "1.2,.5", "nan,.5")
        with self.assertRaisesRegex(ValueError, "nonfinite"):
            compare(self.base, self.candidate)
