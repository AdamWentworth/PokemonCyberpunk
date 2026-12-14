import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools"))
import review_station_density as density


def sample():
    chair = dict(id="actor/stand-chair-1", preset="seat", position=[0, .2, 0],
                 enabled=True, settings=dict(properties=dict(collision=True)))
    residents = [dict(id=f"actor/resident-{i}", preset=f"resident/{i}", position=[i, 1, 0],
                      enabled=True, settings=dict(properties=dict(facing=45))) for i in range(4)]
    return dict(scene_actors=[chair, *residents])


class StationDensity(unittest.TestCase):
    def test_variants_preserve_source_and_keep_the_lane_clear(self):
        base = sample()
        for case in density.CASES:
            with self.subTest(case=case):
                layout = density.variant(base, case)
                extras = layout["scene_actors"][5:]
                self.assertEqual(len(extras), int(case.split("-")[1]))
                self.assertEqual(len({row["id"] for row in extras}), len(extras))
                self.assertEqual(layout["player_start"]["offset"], [5.25, 6.05])
                for i, row in enumerate(extras):
                    x, _, z = row["position"]
                    self.assertGreater(x, 12)
                    self.assertGreater(abs(z - 4.05), .3)
                    if case.startswith("crowd-"):
                        self.assertEqual(row["preset"], f"resident/{i % 4}")
                        self.assertEqual(row["settings"]["properties"]["facing"], -90)
                    else:
                        self.assertFalse(row["settings"]["properties"]["collision"])
                self.assertEqual(base, sample())

    def test_invalid_source_requires_review(self):
        base = sample()
        with self.assertRaises(ValueError):
            density.variant(density.variant(base, "props-12"), "crowd-4")
        base["scene_actors"].pop()
        with self.assertRaises(ValueError):
            density.variant(base, "crowd-4")
        base["scene_actors"][0]["enabled"] = False
        with self.assertRaises(ValueError):
            density.variant(base, "props-48")

    def test_population_checks_each_workload_against_the_same_device_and_room(self):
        api = density.APIS[0]
        runs = {f"{api}-{case}": dict(device="gpu", objects=12 + int(case.split("-")[1]))
                for case in reversed(density.CASES)}
        density.check_population(runs, api)
        chairs = runs[f"{api}-props-48"]
        chairs["objects"] -= 1
        with self.assertRaisesRegex(ValueError, "props-48"):
            density.check_population(runs, api)
        chairs["objects"] += 1
        runs[f"{api}-crowd-4"]["device"] = "another"
        with self.assertRaisesRegex(ValueError, "crowd-4"):
            density.check_population(runs, api)

    def test_report_rejects_changed_path_or_missing_residents(self):
        api = density.APIS[0]
        placed = {"actor/stand-front-door": dict(hinge_degrees=96)}
        data = dict(api=api, host="runtime", mode="overworld", width=1920, height=1080, render_frame=180,
                    asset_loading=dict(failures=[]), environment=dict(rain_intensity=0),
                    exploration=dict(player=[11.54, 1.099, 4.05],
                                     actor_runtime=dict(placed=placed, follow_zone="actor/stand-entrance-camera")))
        density.check_walk(data, api, "props-0")
        with self.assertRaises(ValueError):
            density.check_walk(data, api, "crowd-4")
        placed.update({f"actor/stress-crowd-{i}": {} for i in range(4)})
        density.check_walk(data, api, "crowd-4")
        data["exploration"]["player"][0] -= .5
        with self.assertRaises(ValueError):
            density.check_walk(data, api, "crowd-4")


if __name__ == "__main__":
    unittest.main()
