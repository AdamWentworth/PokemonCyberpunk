from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools"))
import export_outskirt_review as review


class LayoutImports(unittest.TestCase):
    def test_materials_keep_shaders_without_build_paths(self):
        root = self.project / ".phlosion/materials"
        folder = root / "world"
        folder.mkdir(parents=True)
        for leaf in ("world.vert.spv", "world.vert.spv.d", "world.hlsl", "world.glsl"):
            (folder / leaf).write_bytes(leaf.encode())
        review.copy_tree(self.stage, root, ".phlosion/materials")
        result = self.stage / ".phlosion/materials/world"
        self.assertEqual({f.name for f in result.iterdir()}, {"world.vert.spv", "world.hlsl", "world.glsl"})

    def test_scene_write_locks_stay_in_the_editor_workspace(self):
        root = self.project / "config"
        locks = root / "scenes/.phlosion/write-locks"
        locks.mkdir(parents=True)
        (locks / "main.json").touch()
        (root / "scenes/main.json").write_text("{}")
        review.copy_tree(self.stage, root, "config")
        self.assertEqual((self.stage / "config/scenes/main.json").read_text(), "{}")
        self.assertFalse((self.stage / "config/scenes/.phlosion/write-locks").exists())

    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.project = Path(temp.name)
        self.stage = self.project / "export"
        self.stage.mkdir()
        self.enterContext(patch.object(review, "PROJECT", self.project))
        self.inspect = self.enterContext(patch.object(review, "inspect_models"))
        folder = "content/phlosion/Imported/"
        self.name = folder + "objects/post-1234567890abcdef/post.phlo"
        self.image = folder + "dependencies/ktx2/finish.ktx2"
        self.model = {
            "prefab_kind": "Static Mesh", "import_sources": [{"path": "post.glb"}],
            "dependencies": [{"id": "model-1234567890abcdef." + ext}
                             for ext in ("phanim", "phmat", "phmesh", "phskel")],
            "material_references": [{"project_path": self.image, "status": "verified", "required": True}],
        }
        self.inspect.return_value = [{"path": self.name, "cooked_model": self.model}]
        self.layout = {"scene_actors": [{"settings": {"mesh": self.name}}] * 2}
        self.files = [Path(self.name), Path(self.image)]
        self.files += [Path(self.name).parent / dep["id"] for dep in self.model["dependencies"]]
        for file in self.files:
            path = self.project / file
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(file.as_posix().encode())

    def test_only_used_revision_and_dependencies(self):
        for name in ("model.phmat", "post.glb", "other.phlo"):
            (self.project / self.name).with_name(name).write_bytes(b"excluded")
        review.stage_layout_imports(self.stage, self.layout, "inspector")
        self.inspect.assert_called_once_with("inspector", [self.name])
        self.assertCountEqual(self.files, [p.relative_to(self.stage) for p in self.stage.rglob("*") if p.is_file()])
        for file in self.files:
            self.assertEqual((self.project / file).read_bytes(), (self.stage / file).read_bytes())

    def test_unplaced_material_source_includes_texture_dependencies_once(self):
        assignment = {"slot": 2, "source": self.name, "source_slot": 0, "part": "base_color"}
        layout = {"scene_actors": [{"settings": {}, "material_overrides": [assignment]}] * 2}
        review.stage_layout_imports(self.stage, layout, "inspector")
        self.inspect.assert_called_once_with("inspector", [self.name])
        self.assertCountEqual(self.files, [p.relative_to(self.stage) for p in self.stage.rglob("*") if p.is_file()])

    def test_reject_invalid_material_sources(self):
        for name in ("../post.phlo", self.image, "", None):
            with self.subTest(name=name), self.assertRaisesRegex(ValueError, "Invalid imported mesh path"):
                layout = {"scene_actors": [{"settings": {}, "material_overrides": [{"source": name}]}]}
                review.stage_layout_imports(self.stage, layout, "inspector")
        self.inspect.assert_not_called()

    def test_unrelated_layout_does_not_need_inspector(self):
        review.stage_layout_imports(self.stage, {"scene_actors": [{"settings": {"mesh": "primitive/cube"}}]}, None)
        self.inspect.assert_not_called()

    def test_reject_unverified_inputs(self):
        with self.assertRaises(ValueError):
            review.stage_layout_imports(self.stage, {"scene_actors": [{"settings": {"mesh": "../post.phlo"}}]}, None)
        self.inspect.assert_not_called()
        with patch.object(review, "inspect_models", return_value=None), self.assertRaisesRegex(ValueError, "SceneEdit"):
            review.stage_layout_imports(self.stage, self.layout, None)
        self.model["material_references"][0].update(status="invalid", diagnostic="missing")
        with self.assertRaisesRegex(ValueError, "missing"):
            review.stage_layout_imports(self.stage, self.layout, "inspector")
        self.model["dependencies"][0]["id"] = "../other.phanim"
        with self.assertRaisesRegex(ValueError, "resource"):
            review.stage_layout_imports(self.stage, self.layout, "inspector")

    def test_root_replaced_during_inspection(self):
        def replace(*_):
            (self.project / self.name).write_bytes(b"competing revision")
            return self.inspect.return_value

        self.inspect.side_effect = replace
        with self.assertRaisesRegex(ValueError, "changed"):
            review.stage_layout_imports(self.stage, self.layout, "inspector")


if __name__ == "__main__":
    unittest.main()
