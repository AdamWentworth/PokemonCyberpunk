import sys
import unittest
from copy import deepcopy
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parents[2]/"tools"))
from verify_rain_weather import check_rain, rain_for_coverage, visible_rain


class RainOracle(unittest.TestCase):
    def sample(self):
        return {"environment": {"cloud_coverage": .93, "rain_intensity": 1,
            "precipitation_seconds": 2, "precipitation_wind": [18, 5], "precipitation_seed": 417},
            "precipitation": {"enabled": True, "cover_triangles": 100, "drops": 200,
                "impacts": 20, "queries": 500, "max_drops": 1215, "max_impacts": 81}}

    def test_policy(self):
        self.assertEqual(rain_for_coverage(.5), 0)
        self.assertEqual(rain_for_coverage(.93), 1)
        self.assertAlmostEqual(rain_for_coverage(.765), .5)
        check_rain(self.sample(), "overcast")

    def test_dry_overcast_rejected(self):
        state = self.sample();state["environment"]["rain_intensity"] = 0
        with self.assertRaises(AssertionError): check_rain(state, "overcast")

    def test_missing_cover_and_unbounded_work(self):
        for key, value in (("cover_triangles", 0), ("drops", 1216), ("queries", 1297), ("impacts", 0)):
            state = deepcopy(self.sample());state["precipitation"][key] = value
            with self.assertRaises(AssertionError): check_rain(state, "overcast")

    def test_missing_pixels(self):
        image = bytes([50,50,50])*100
        with self.assertRaises(AssertionError): visible_rain(image, image)


if __name__ == "__main__": unittest.main()
