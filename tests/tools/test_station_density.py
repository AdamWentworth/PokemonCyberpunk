import sys
import unittest
import tempfile
from unittest.mock import patch
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools"))
import review_station_pacing as pace
import review_station_density as density


def sample():
    chair = dict(id="actor/stand-chair-1", preset="seat", position=[0, .2, 0],
                 enabled=True, settings=dict(properties=dict(collision=True)))
    residents = [dict(id=f"actor/resident-{i}", preset=f"resident/{i}", position=[i, 1, 0],
                      enabled=True, settings=dict(properties=dict(facing=45))) for i in range(4)]
    return dict(scene_actors=[chair, *residents])


class StationDensity(unittest.TestCase):
    def test_handshake_uses_the_requested_run_length(self):
        key = "PHLOSION_BACKEND_SCREENSHOT_FRAME"
        with tempfile.TemporaryDirectory() as tmp, patch("subprocess.run") as launch:
            folder = Path(tmp)
            for frames in (density.FRAMES, pace.FRAMES):
                env = density.station_environment({key: "160", "PHLOSION_BACKEND_SCREENSHOT_PATH": "ignored"})
                density.run_view(env, "runtime", density.APIS[0], "idle.json", folder, frames)
                sent = launch.call_args.kwargs["env"]
                self.assertEqual(sent[key], str(frames - 1))
                self.assertNotIn("PHLOSION_BACKEND_SCREENSHOT_PATH", sent)
                self.assertIn(f"--frames={frames}", launch.call_args.args[0])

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

    def test_staggered_timing_only_changes_the_added_idle_offsets(self):
        base = sample()
        for case in density.STAGGERED:
            count = int(case.split("-")[1])
            scene = density.variant(base, case)
            frames = [dict(id=r["id"], sample_seconds=3 + r.get("idle_offset_seconds", 0))
                      for r in scene["scene_actors"][1:]]
            report = dict(animation=dict(interior_residents=frames))
            density.check_offsets(report, case)
            frames[-1]["sample_seconds"] = frames[-2]["sample_seconds"]
            with self.assertRaisesRegex(ValueError, "animation time"):
                density.check_offsets(report, case)
            for i, actor in enumerate(scene["scene_actors"][5:]):
                self.assertEqual(actor.pop("idle_offset_seconds"), (i + 1) / 16)
            self.assertEqual(scene, density.variant(base, f"crowd-{count}"))
        self.assertEqual(base, sample())
        base["scene_actors"][2]["idle_offset_seconds"] = .2
        with self.assertRaisesRegex(ValueError, "synchronized control"):
            density.variant(base, "crowd-4")

    def test_staggered_repeats_need_their_own_pose_samples(self):
        api = density.APIS[0]
        cases = density.CASES + density.STAGGERED
        runs = {}
        for case in cases:
            count = int(case.split("-")[1])
            extra = count if case in density.STAGGERED else 0
            runs[f"{api}-{case}"] = dict(device="gpu", objects=12 + count, pose_samples=6 + extra)
        density.check_population(runs, api, require_shared=True, cases=cases)
        runs[f"{api}-staggered-24"]["pose_samples"] = 6
        with self.assertRaisesRegex(ValueError, "pose sample count.*staggered-24"):
            density.check_population(runs, api, require_shared=True, cases=cases)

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

    def test_synchronized_residents_do_not_resample_the_same_pose(self):
        api = density.APIS[0]
        runs = {f"{api}-{case}": dict(device="gpu", objects=12 + int(case.split("-")[1]), pose_samples=6)
                for case in density.CASES}
        density.check_population(runs, api, require_shared=True)
        runs[f"{api}-crowd-24"]["pose_samples"] += 24
        density.check_population(runs, api)
        with self.assertRaisesRegex(ValueError, "pose sample count.*crowd-24"):
            density.check_population(runs, api, require_shared=True)
        for row in runs.values():
            row["pose_samples"] = 0
        with self.assertRaisesRegex(ValueError, "pose sample count"):
            density.check_population(runs, api, require_shared=True)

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


class StationPacing(unittest.TestCase):
    def test_balances_order_within_the_same_view(self):
        builds = dict(current=1, reference=2)
        rows = list(pace.schedule(density.APIS, ("cooler", "shelf"), builds, 2))
        for api in density.APIS:
            for view in pace.VIEWS:
                self.assertEqual([(b, n) for a, v, b, n in rows if (a, v) == (api, view)],
                                 [("current", 1), ("reference", 1), ("reference", 2), ("current", 2)])

    def test_rejects_wrong_view_and_tracks_workload(self):
        api = density.APIS[0]
        world = dict(graphics=dict(active={}, preset="Medium"), rain_intensity=0, stand_stock={},
                     scene_collection=dict(objects=125), scene_preparation=dict(player_surface_triangles=4512))
        state = dict(api=api, host="runtime", mode="overworld", width=1920, height=1080,
                     render_frame=pace.FRAMES - 1, asset_loading=dict(failures=[]), gpu="A", environment=world,
                     exploration=dict(player=pace.VIEWS["shelf"], camera=dict(yaw=-1.57)))
        baseline = pace.workload(state, api, "shelf")
        with self.assertRaises(ValueError):
            pace.workload(state, api, "cooler")
        world["scene_collection"]["objects"] = 124
        self.assertNotEqual(baseline, pace.workload(state, api, "shelf"))
        world["graphics"]["preset"] = "Low"
        with self.assertRaises(ValueError):
            pace.workload(state, api, "shelf")

    def test_missing_serial_interval_and_detailed_profile(self):
        def summary(data, warmup, samples):
            return {k: dict(samples=sum(f.get(k) is not None for f in data["frames"][warmup:]))
                    for k in pace.METRICS}
        rows = [dict.fromkeys(pace.METRICS, 1.) | dict(frame=n, begin_wait_ms=0., spans=[])
                for n in range(1, pace.FRAMES + 1)]
        profile = dict(api="vulkan", frames=rows)
        self.assertEqual(len(pace.checked_frames(profile, "vulkan", summary)), pace.FRAMES - pace.WARMUP)
        rows[-1]["spans"] = [{}]
        with self.assertRaisesRegex(ValueError, "totals only"):
            pace.checked_frames(profile, "vulkan", summary)
        rows[-1]["spans"] = []
        for key, bad in (("cpu_frame_ms", 1.5), ("begin_wait_ms", .1), ("present_ms", float("nan")),
                         ("begin_wait_ms", None)):
            original = rows[-1][key]
            rows[-1][key] = bad
            with self.assertRaisesRegex(ValueError, "Inconsistent host timing"):
                pace.checked_frames(profile, "vulkan", summary)
            rows[-1][key] = original
        rows[-1]["cpu_interval_ms"] = None
        with self.assertRaisesRegex(ValueError, "adjacent intervals"):
            pace.checked_frames(profile, "vulkan", summary)
        rows.pop()
        with self.assertRaisesRegex(ValueError, "missing profile"):
            pace.checked_frames(profile, "vulkan", summary)

    def test_counts_are_strict_and_do_not_round_the_threshold(self):
        rows = [dict.fromkeys(pace.METRICS, 1.) | dict(cpu_interval_ms=t, begin_wait_ms=0., frame=i)
                for i, t in enumerate((25., 30., 1000 / 30, 33.34), 1)]
        result = pace.measure(rows, lambda _: {})
        self.assertEqual(result["samples"], 4)
        self.assertEqual(result["cpu_interval_ms"], dict(over_25_ms=3, over_30_ms=2, over_30fps_budget=1))
        self.assertEqual(result["gpu_interval_ms"]["over_30_ms"], 0)
        for name, stats in result["host_intervals"].items():
            self.assertEqual(stats["over"]["samples"], result["cpu_interval_ms"][name])

    def test_host_segments_keep_process_boundaries_and_exclude_nested_waits(self):
        rows = [dict(frame=i, cpu_interval_ms=t, cpu_frame_ms=t - 1, begin_wait_ms=4.,
                     present_ms=2., fence_wait_ms=3., gpu_ms=17.)
                for i, t in ((31, 31.), (32, 33.), (31, 32.), (32, 30.), (33, 31.))]
        result = pace.host_intervals(rows, 30)
        self.assertEqual(result["longest_over"], 2)
        self.assertEqual(result["at_or_below"]["samples"], 1)
        slow = result["over"]
        self.assertEqual(slow["samples"], 4)
        self.assertEqual(slow["mean_host_ms"], dict(between_frames=1., begin=4., other_in_frame=24.75, present=2.))
        self.assertEqual(sum(slow["mean_host_ms"].values()), slow["mean_interval_ms"])
        self.assertEqual(slow["mean_gpu_ms"], 17.)
        self.assertEqual(pace.host_intervals(rows, 33)["over"], dict(samples=0))
        self.assertEqual(pace.host_intervals(rows, 25)["at_or_below"], dict(samples=0))


if __name__ == "__main__":
    unittest.main()
