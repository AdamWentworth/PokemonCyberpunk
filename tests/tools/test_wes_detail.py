import json
from pathlib import Path
import struct
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools"))
import review_wes_detail as review


class WesDetail(unittest.TestCase):
    def setUp(self):
        self.root = Path(self.enterContext(tempfile.TemporaryDirectory()))
        self.out = self.root / "trial"
        # Only the GLB JSON chunk is needed to inventory geometry. The last mesh
        # is an unused original, kept by the offline hair splitter.
        draws = ("coat", "bangs", "bangs far", "nape", "nape far", "unused")
        self.doc = dict(asset=dict(version="2.0"), scenes=[dict(nodes=[0])],
                        nodes=[dict(name="skull", children=[1, 2, 3, 4, 5])] +
                              [dict(name=name, mesh=i) for i, name in enumerate(draws)],
                        meshes=[dict(primitives=[dict(indices=i)]) for i in range(len(draws))],
                        accessors=[dict(count=n * 3) for n in (10, 8, 4, 6, 3, 90)])
        pairs = [list(draws[1:3]), list(draws[3:5])]
        self.lod = dict(schema="phlosion-gltf-lod-v1", groups=[
            dict(nodes=names, anchor="skull", distances=[3.25], preserve_motion_history=True)
            for names in pairs])
        chunk = json.dumps(self.doc).encode()
        chunk += b" " * (-len(chunk) % 4)
        model = self.root / "wes.glb"
        model.write_bytes(struct.pack("<4sIII4s", b"glTF", 2, 20 + len(chunk), len(chunk), b"JSON") + chunk)
        digest = review.digest(model)
        self.wind = dict(schema="phlosion-field-hair-wind-v3", model_sha256=digest,
                         banks=[dict(draws=list(names), feathers=[{}]) for names in pairs])
        review.write(self.root / "lod.json", self.lod)
        review.write(self.root / "cloth.json", dict(schema="phlosion-field-cloth-v1", model_sha256=digest))
        review.write(self.root / "hair-wind.json", self.wind)

    def test_stage_only_changes_reference_view(self):
        before = {key: review.digest(self.root / key) for key in review.FILES}
        stats = review.prepare(self.root, self.out, 1440, 52)
        self.assertEqual(stats, dict(anchor="skull", pairs=2, ribbons=2, non_hair=10, close_hair=14,
                                    gameplay_hair=7, close_total=24, gameplay_total=17))
        for key, digest in before.items():
            self.assertEqual(review.digest(self.root / key), digest)
            self.assertEqual(review.digest(self.out / "distance" / key), digest)
            if key != "lod.json":
                self.assertEqual(review.digest(self.out / "projected" / key), digest)
        self.assertEqual(review.read(self.out / "projected/lod.json"),
                         dict(self.lod, reference_view=dict(height_px=1440, vertical_fov_degrees=52)))
        with self.assertRaises(FileExistsError):
            review.prepare(self.root, self.out, 1080, 45)

    def test_custom_cook_stem(self):
        for key, ext in zip(review.FILES, ("glb", "lod.json", "cloth.json", "hair.json"), strict=True):
            (self.root / key).rename(self.root / ("alternate." + ext))
        review.prepare(self.root / "alternate.glb", self.out, 1080, 45)
        self.assertEqual(review.read(self.out / "distance/lod.json"), self.lod)

    def test_reject_mixed_releases(self):
        for key in ("hair-wind.json", "cloth.json"):
            path = self.root / key
            original = review.read(path)
            review.write(path, dict(original, model_sha256="outdated"))
            with self.assertRaisesRegex(ValueError, "does not match"):
                review.prepare(self.root, self.out, 1080, 45)
            review.write(path, original)
            self.assertFalse(self.out.exists())

    def test_require_both_levels_bound_to_same_anchor(self):
        self.wind["banks"][0]["draws"].reverse()
        with self.assertRaisesRegex(ValueError, "banks"):
            review.inventory(self.doc, self.lod, self.wind)
        self.wind["banks"][0]["draws"].reverse()
        for change in (dict(anchor="other"), dict(distances=[0]), dict(preserve_motion_history=False)):
            group = self.lod["groups"][0]
            with self.subTest(change=change), self.assertRaises(ValueError):
                review.inventory(self.doc, dict(self.lod, groups=[dict(group, **change), self.lod["groups"][1]]),
                                 self.wind)
        self.doc["nodes"][0]["children"].remove(3)
        with self.assertRaisesRegex(ValueError, "Missing"):
            review.inventory(self.doc, self.lod, self.wind)

    def test_pinned_trainer_uses_published_cast(self):
        review.write(self.root / "layout.json", dict(scene_actors=[]))
        source = self.root / "source.json"
        review.write(source, dict(layout="layout.json"))
        cast = self.root / "battle.json"
        trainer = dict(sha256=review.digest(self.root / "wes.glb"), camera_target_node_name="skull")
        review.write(cast, dict(actors=[dict(slot="ally-trainer", station_character=trainer)]))
        review.prepare(self.root, self.out, 1080, 45)
        env = review.market_environment(dict(PHLOSION_OUTSKIRT_LOCATION="station", PHLOSION_BATTLE_SCENE_JSON=str(cast),
            PHLOSION_OUTSKIRT_ENCOUNTER_JSON=str(source), PHLOSION_BATTLE_SKIP_ARRIVAL="1"), self.out)
        self.assertNotIn("PHLOSION_BATTLE_SKIP_ARRIVAL", env)
        self.assertEqual(env["PHLOSION_BATTLE_SCENE_JSON"], str(cast))
        self.assertFalse((self.out / "cast.json").exists())

    def test_station_replay_is_isolated(self):
        review.write(self.root / "scene.json", dict(scene_actors=[]))
        source = self.root / "source.json"
        review.write(source, dict(layout="scene.json"))
        cast = self.root / "battle.json"
        review.write(self.root / "confusion.json", {})
        trainer = dict(sha256="original", camera_target_node_name="original")
        review.write(cast, dict(confusion_camera="confusion.json",
                                actors=[dict(slot="ally-trainer", station_character=trainer)]))
        review.prepare(self.root, self.out, 1080, 45)
        bindings = dict(PHLOSION_OUTSKIRT_LOCATION="station", PHLOSION_BATTLE_SCENE_JSON=str(cast),
                        PHLOSION_OUTSKIRT_ENCOUNTER_JSON=str(source), PHLOSION_BACKEND_SCREENSHOT_PATH="inherited",
                        PHLOSION_EXPLORATION_CAMERA_PITCH="0.52")
        env = review.market_environment(bindings, self.out)
        self.assertNotIn("PHLOSION_EXPLORATION_CAMERA_PITCH", env)
        self.assertEqual(review.read(self.out / "layout.json")["scene_actors"][0]["position"], [12.47, 1.104, 1.90])
        cooler = review.market_environment(bindings, self.out, view="cooler", pitch=.18)
        self.assertEqual(cooler["PHLOSION_EXPLORATION_CAMERA_PITCH"], "0.18")
        self.assertEqual(review.read(self.out / "layout.json")["scene_actors"][0]["position"], [14.95, 1.104, -2.68])
        self.assertNotIn("PHLOSION_BACKEND_SCREENSHOT_PATH", env)
        self.assertEqual(review.read(cast)["actors"][0]["station_character"], trainer)
        self.assertEqual(env["PHLOSION_BATTLE_SKIP_ARRIVAL"], "1")
        trial = review.read(Path(env["PHLOSION_BATTLE_SCENE_JSON"]))
        self.assertEqual(trial["actors"][0]["station_character"]["camera_target_node_name"], "skull")
        self.assertEqual(review.read(source)["layout"], "scene.json")
        self.assertEqual(review.read(self.root / "scene.json")["scene_actors"], [])
        self.assertEqual(review.read(self.out / "layout.json")["scene_actors"][0]["settings"]["marker"], "player")
        self.assertEqual(review.read(self.out / "idle.json")["schema"], "phlosion-sdl-replay-v1")
