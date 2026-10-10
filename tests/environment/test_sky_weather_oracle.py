"""Negative controls for W1 evidence; no GPU/private content required."""
import copy
import contextlib
import io
import json
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2]/"tools"))
from verify_sky_weather import check_conditions, check_environment
from verify_sky_weather_battle import check_actor_response, check_native_response
from verify_sky_weather_clock import verify as verify_clock
from verify_sky_weather_geometry import check_haze


class SkyWeatherOracle(unittest.TestCase):
    def test_rejects_native_review_lighting_at_night(self):
        for name, color in (("Espeon", [170, 100, 165]), ("Umbreon", [45, 50, 60]), ("Poochyena", [80, 85, 90])):
            day = bytes(color*32)
            check_native_response(day, bytes([10, 15, 20]*32), name)
            with self.assertRaises(AssertionError):
                check_native_response(day, day, name)

    def test_rejects_battle_actor_lighting_mismatch(self):
        day, night = bytes([150, 160, 140]*16), bytes([45, 65, 80]*16)
        check_actor_response(day, night)
        for invalid in (day, bytes(len(day))):
            with self.assertRaises(AssertionError):
                check_actor_response(day, invalid)

    def test_rejects_missing_haze(self):
        check_haze([136, 114, 139], [142, 117, 138], "sunset")
        check_haze([46, 59, 95], [42, 56, 90], "night")
        for preset in ("sunset", "night"):
            with self.subTest(preset=preset), self.assertRaises(AssertionError):
                check_haze([136, 114, 139], [136, 114, 139], preset)

    def test_rejects_wrong_environment(self):
        valid = {"enabled": True, "sun_direction": [0, 1, 0],
                 "sun_radiance": [3, 2.85, 2.6], "exposure": 1.05,
                 "haze_density": .006}
        check_environment(valid, "noon")
        for field, value in (("enabled", False), ("sun_direction", [1, 1, 1]),
                             ("sun_direction", [0, -1, 0]),
                             ("sun_radiance", [float("nan"), 1, 1]),
                             ("exposure", 0)):
            broken = copy.deepcopy(valid)
            broken[field] = value
            with self.subTest(field=field, value=value), self.assertRaises(AssertionError):
                check_environment(broken, "noon")
        with self.assertRaises(AssertionError):
            check_environment(valid, "night")

    def test_rejects_failed_presentation(self):
        conditions = {
            "noon": {"sky_colors": 150, "sky_mean": [130, 170, 200], "ground_mean": [200, 205, 190]},
            "sunset": {"sky_colors": 150, "sky_mean": [170, 140, 130], "ground_mean": [170, 140, 120]},
            "night": {"sky_colors": 150, "sky_mean": [10, 15, 30], "ground_mean": [40, 60, 80]}}
        check_conditions(conditions)
        neutral = copy.deepcopy(conditions)
        neutral["sunset"]["ground_mean"] = [140, 118, 139]
        check_conditions(neutral, neutral=True)
        with self.assertRaises(AssertionError):
            check_conditions(neutral)
        for preset, field, value in (("noon", "sky_colors", 1),
                                     ("night", "ground_mean", [200, 205, 190]),
                                     ("night", "ground_mean", [0, 0, 0]),
                                     ("sunset", "ground_mean", [90, 100, 140]),
                                     ("night", "sky_mean", [130, 170, 200])):
            broken = copy.deepcopy(conditions)
            broken[preset][field] = value
            with self.subTest(preset=preset, field=field), self.assertRaises(AssertionError):
                check_conditions(broken)


class ClockOracle(unittest.TestCase):
    def trace(self):
        hour = 12
        trace = []
        for frame in range(70):
            active = not 10 <= frame < 46
            if active:
                hour += .05
            trace.append({"frame": frame, "phase": "field", "hour": hour,
                          "active": active, "enabled": True, "cycling": True,
                          "allocation_failures": 0, "live_scopes": 1})
        trace.append({"phase": "released", "allocation_failures": 0,
                      "live_scopes": 0, "pending_scopes": 0, "reclaimed_bytes": 353584})
        return trace

    def verify(self, trace):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            (root/"16x9-cycle-opengl-runtime.log").write_text(
                "\n".join("[WorldEnvironment] "+json.dumps(r) for r in trace))
            with contextlib.redirect_stdout(io.StringIO()):
                verify_clock(root, 8, ("field",), require_freezes=True)

    def test_valid_trace(self):
        self.verify(self.trace())

    def test_rejects_clock_jump(self):
        trace = self.trace()
        trace[50]["hour"] = 0
        with self.assertRaises(AssertionError):
            self.verify(trace)

    def test_rejects_inactive_advance(self):
        trace = self.trace()
        trace[20]["hour"] += .05
        with self.assertRaises(AssertionError):
            self.verify(trace)

    def test_rejects_leak_or_allocation_failure(self):
        for mutation in ("release", "scope", "allocation"):
            trace = self.trace()
            if mutation == "release":
                trace.pop()
            elif mutation == "scope":
                trace[-1]["live_scopes"] = 1
            else:
                trace[20]["allocation_failures"] = 1
            with self.subTest(mutation=mutation), self.assertRaises(AssertionError):
                self.verify(trace)


if __name__ == "__main__":
    unittest.main(testRunner=unittest.TextTestRunner(stream=sys.stdout))
