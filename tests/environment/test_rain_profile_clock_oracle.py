import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2]/'tools'))
from verify_rain_presets import check_weather_strength


class ProfileClockOracle(unittest.TestCase):
    def test_cycle_has_rain_before_legacy_cloud_threshold(self):
        sample = dict(weather_cycling=True, weather_cycle_seconds=180,
                      weather_cycle_position=45, rain_intensity=.5, cloud_coverage=.465)
        check_weather_strength(sample)
        for field, value in [('rain_intensity', 0), ('cloud_coverage', .93),
                             ('weather_cycle_position', 90), ('weather_cycle_seconds', 0)]:
            with self.assertRaises(AssertionError):
                check_weather_strength(sample | {field:value})

    def test_fixed_weather_keeps_coverage_mapping(self):
        sample = dict(weather_cycling=False, rain_intensity=1, cloud_coverage=.93)
        check_weather_strength(sample)
        with self.assertRaises(AssertionError):
            check_weather_strength(sample | {'rain_intensity':.5})
