import copy
import sys
import unittest
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parents[2]/"tools"))
from verify_cloud_weather import check_weather, check_cloud_visibility


class CloudWeatherOracle(unittest.TestCase):
    def setUp(self):
        self.clear = {"enabled": True, "cloud_layers_enabled": True, "cloud_coverage": 0,
                      "sun_direction": [0, 1, 0], "moon_direction": [0, -1, 0],
                      "sun_radiance": [3, 3, 3], "moon_radiance": [0, 0, 0],
                      "ambient": [.3, .4, .5], "haze_density": .006,
                      "uniforms": [[0]*4 for _ in range(12)], "point_lights": [[0]*4 for _ in range(8)]}
        self.cloudy = copy.deepcopy(self.clear)
        self.cloudy.update(cloud_coverage=.5, sun_radiance=[1.95]*3, ambient=[.35]*3,
                           haze_density=.008, cloud_offsets=[.1, .2, .3, .4])
        self.cloudy["uniforms"][9] = [.5, 1.5, 0, 0]
        self.cloudy["uniforms"][10] = [.1, .2, .3, .4]

    def test_clouds_require_light_and_haze_response(self):
        check_weather(self.cloudy, self.clear, "cloudy")
        for key in ("sun_radiance", "ambient", "haze_density"):
            broken = copy.deepcopy(self.cloudy)
            broken[key] = self.clear[key]
            with self.assertRaises(AssertionError):
                check_weather(broken, self.clear, "cloudy")

    def test_clouds_require_bounded_current_packet_and_zero_fixtures(self):
        for key, value in (("uniforms", [[0]*4]*9), ("cloud_coverage", .93),
                           ("sun_direction", [1, 0, 0]), ("cloud_layers_enabled", False)):
            broken = copy.deepcopy(self.cloudy)
            broken[key] = value
            with self.assertRaises(AssertionError):
                check_weather(broken, self.clear, "cloudy")
        broken = copy.deepcopy(self.cloudy)
        broken["point_lights"][0][3] = 10
        with self.assertRaises(AssertionError):
            check_weather(broken, self.clear, "cloudy")
        broken = copy.deepcopy(self.cloudy)
        broken["uniforms"][10][0] = float("nan")
        with self.assertRaises(AssertionError):
            check_weather(broken, self.clear, "cloudy")

    def test_clear_preset_does_not_retain_cloud_layers(self):
        check_weather(self.clear, self.clear, "clear")
        broken = copy.deepcopy(self.clear)
        broken["uniforms"][9][0] = .5
        with self.assertRaises(AssertionError):
            check_weather(broken, self.clear, "clear")

    def test_disabled_sky_pairs_reject_absent_clouds(self):
        off = bytes([20, 40, 90]*100)
        on = bytes([120, 120, 125]*100)
        check_cloud_visibility(on, off, "cloudy")
        check_cloud_visibility(on, off, "overcast")
        with self.assertRaises(AssertionError):
            check_cloud_visibility(off, off, "overcast")


if __name__ == "__main__":
    unittest.main()
