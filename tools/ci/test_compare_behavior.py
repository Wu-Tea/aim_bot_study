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
                "first_within_8_ms,first_within_2_ms,peak_overshoot_px,final_px\n"
                "17,1,2000,40,1,10,.2,120,250,.1,113,180,2,.2\n")
            (folder / "transfer-plant.csv").write_text(
                "seed,duration,hz,scenario,directional_selection,first_b_ms,first_effect_ms,"
                "source_error_mean,controller_us,selector_us\n17,2000,100,0,1,320,330,2,1.2,.5\n")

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

    def test_same_selection_with_missing_camera_response(self):
        self.change("transfer-plant.csv", "320,330", "320,-1")
        with self.assertRaisesRegex(ValueError, "first_effect_ms"):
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
