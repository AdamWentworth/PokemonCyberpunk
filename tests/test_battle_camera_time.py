"""Negative controls for timing captures that never execute the requested move."""
import json
from copy import deepcopy
from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from verify_battle_camera_time import verify


class CameraTimeOracleTests(unittest.TestCase):
    def setUp(self):
        self.state = {
            "tick": 360, "camera_presentation_remainder_seconds": 0,
            "camera_mode": "idle", "camera_subject": 0, "camera_motion": 1,
            "move_camera_random": {"state": 64, "draw_count": 0, "previous_motion": -1},
            "move_camera_phases": [{"cue": "confusion", "turn": 1, "action_index": 0}],
            "camera": {"position": [0, 1, 2], "target": [0, 1, 0], "fov": 45},
            "actors": [{}, {"animation": "GC_Espeon_Attack", "animation_time": (260 - 54) / 60}],
            "rules": {"screen": "resolving", "turn": 1, "action_index": 0,
                      "action_delay": 260, "current_action": {"actor": 1, "vfx_cue": "confusion", "targets": [2]},
                      "party": [], "history": []},
        }

    def check_capture(self, state, current=True, include_sample=True):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "capture.json"
            path.write_text(json.dumps({"api": "opengl", "state": state}), encoding="utf-8")
            record = {"move": "confusion", "hz": 60, "source_ticks": 260, "path": str(path)}
            manifest = {"schema": "cyberpunk-camera-time-v2" if current else "cyberpunk-camera-time-v1",
                        "case": "first-turn", "renderer": "opengl", "records": [record]}
            if current:
                manifest["sample_clock"] = "resolution"
                record.update(stage="sample", trial="first-turn", battle_ticks=360, resolution_origin_tick=100,
                              action_offset_ticks=0, expected_actor=1, expected_turn=1, expected_targets=[2])
                seed = deepcopy(self.state)
                seed.update(tick=100, move_camera_phases=[])
                seed["actors"][1].update(animation="GC_Espeon_Idle", animation_time=100 / 60)
                seed["rules"].update(screen="target", current_action=None, action_delay=0)
                seed_path = Path(directory) / "seed.json"
                seed_path.write_text(json.dumps({"api": "opengl", "state": seed}), encoding="utf-8")
                seed_record = dict(record, stage="seed", source_ticks=0, battle_ticks=100, path=str(seed_path))
                manifest["records"] = ([record] if include_sample else []) + [seed_record]
            return verify(manifest)

    def test_accepts_distinct_selection_battle_and_action_clocks(self):
        self.assertTrue(self.check_capture(self.state)["passed"])

    def test_legacy_action_evidence_remains_valid_and_checks_targets(self):
        self.state["tick"] = 260
        self.assertTrue(self.check_capture(self.state, current=False)["passed"])
        self.state["rules"]["current_action"]["targets"] = [3]
        with self.assertRaisesRegex(AssertionError, "requested action turn/targets"):
            self.check_capture(self.state, current=False)

    def test_legacy_swift_handoff_requires_an_earlier_requested_action(self):
        self.state.update(tick=140, camera_group=[], displayed_hp=[400, 400, 999, 999],
                          move_effects=[], actor_afterimages=[],
                          move_camera_phases=[{"cue": "swift", "turn": 1, "action_index": 0}])
        self.state["rules"].update(action_delay=140, helping_hand=False, reflect_turns=0,
                                  last_move_succeeded=True, result_message="", pending_heal=None,
                                  current_action={"actor": 0, "vfx_cue": "swift", "targets": [2, 3]})
        self.state["actors"] += [{"damage_reaction": False}, {"damage_reaction": False}]
        handoff = deepcopy(self.state)
        handoff.update(tick=580, camera_subject=1,
                       move_camera_phases=[{"cue": "swift", "turn": 1, "action_index": 0}])
        handoff["rules"].update(action_index=1, action_delay=0,
                                current_action={"actor": 1, "move": "Wait", "vfx_cue": "", "targets": [2]})
        with tempfile.TemporaryDirectory() as directory:
            records = []
            for state in (self.state, handoff):
                path = Path(directory) / f'{state["tick"]}.json'
                path.write_text(json.dumps({"api": "opengl", "state": state}), encoding="utf-8")
                records.append({"move": "swift", "hz": 60, "stage": "sample",
                                "source_ticks": state["tick"], "path": str(path)})
            manifest = {"schema": "cyberpunk-camera-time-v1", "case": "starter",
                        "renderer": "opengl", "records": records}
            self.assertTrue(verify(manifest)["passed"])
            invalid = deepcopy(self.state)
            invalid["move_camera_phases"] = []
            Path(records[0]["path"]).write_text(json.dumps({"api": "opengl", "state": invalid}), encoding="utf-8")
            with self.assertRaisesRegex(AssertionError, "requested action has no camera phases"):
                verify(manifest)
            Path(records[0]["path"]).write_text(json.dumps({"api": "opengl", "state": self.state}), encoding="utf-8")
            for defect in ("camera", "reaction", "group", "clock"):
                invalid = deepcopy(handoff)
                if defect == "camera":
                    invalid["camera_subject"] = 0
                elif defect == "reaction":
                    invalid["actors"][2]["damage_reaction"] = True
                elif defect == "clock":
                    invalid["rules"]["action_delay"] = 1
                else:
                    invalid["camera_group"] = [{"slot": 2}]
                Path(records[1]["path"]).write_text(json.dumps({"api": "opengl", "state": invalid}), encoding="utf-8")
                with self.subTest(defect=defect), self.assertRaisesRegex(AssertionError, "handoff camera owner|stale paired reaction|handoff action clock"):
                    verify(manifest)
            Path(records[1]["path"]).write_text(json.dumps({"api": "opengl", "state": handoff}), encoding="utf-8")
            manifest["records"] = records[1:]
            with self.assertRaisesRegex(AssertionError, "requested action samples missing"):
                verify(manifest)

    def test_rejects_menu_capture_that_previously_passed(self):
        self.state.update(tick=260, move_camera_phases=[])
        self.state["rules"].update(screen="move", current_action=None, action_delay=0)
        self.state["actors"][1].update(animation="GC_Espeon_Idle", animation_time=260 / 60)
        with self.assertRaisesRegex(AssertionError, "requested action"):
            self.check_capture(self.state, current=False)

    def test_reflect_requires_group_framing_without_an_individual_phase(self):
        self.state.update(tick=140, move_camera_phases=[], move_effects=[],
                          actor_afterimages=[], displayed_hp=[999, 999, 999, 999], camera_group=[
            {"slot": 0, "center": [0, 0, 0], "radius": 1},
            {"slot": 1, "center": [2, 0, 0], "radius": 1}],
            camera_group_mean=[1, 0, 0], camera_group_focus=[1, 0, 0])
        self.state["camera"]["target"] = [1, 0, 0]
        self.state["rules"].update(action_delay=140, helping_hand=False, reflect_turns=5,
                                  last_move_succeeded=True, result_message="", pending_heal=None,
                                  current_action={"actor": 0, "vfx_cue": "reflect", "targets": [0, 1]})
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / 'reflect.json'
            record = {"move": "reflect", "hz": 60, "stage": "sample", "source_ticks": 140, "path": str(path)}
            manifest = {"schema": "cyberpunk-camera-time-v1", "case": "starter", "renderer": "opengl", "records": [record]}
            path.write_text(json.dumps({"api": "opengl", "state": self.state}), encoding="utf-8")
            self.assertTrue(verify(manifest)["passed"])
            self.state['camera_group'] = []
            path.write_text(json.dumps({"api": "opengl", "state": self.state}), encoding="utf-8")
            with self.assertRaisesRegex(AssertionError, 'missing barrier group shot'):
                verify(manifest)

    def test_rejects_wrong_move_actor_turn_or_targets(self):
        changes = [("vfx_cue", "bite"), ("actor", 3), ("targets", [3])]
        for key, value in changes:
            with self.subTest(key=key):
                state = deepcopy(self.state)
                state["rules"]["current_action"][key] = value
                with self.assertRaisesRegex(AssertionError, "requested action"):
                    self.check_capture(state)
        self.state["rules"]["turn"] = 2
        with self.assertRaisesRegex(AssertionError, "requested action"):
            self.check_capture(self.state)

    def test_rejects_wrong_action_clock_and_stale_camera_phase(self):
        self.state["rules"]["action_delay"] -= 1
        with self.assertRaisesRegex(AssertionError, "action clock"):
            self.check_capture(self.state)
        self.state["rules"]["action_delay"] += 1
        self.state["move_camera_phases"][0]["action_index"] = 1
        with self.assertRaisesRegex(AssertionError, "stale camera phase"):
            self.check_capture(self.state)

    def test_rejects_empty_camera_phases_and_selection_only_reports(self):
        self.state["move_camera_phases"] = []
        with self.assertRaisesRegex(AssertionError, "no camera phases"):
            self.check_capture(self.state)
        with self.assertRaisesRegex(AssertionError, "requested action samples missing"):
            self.check_capture(self.state, include_sample=False)


if __name__ == "__main__":
    unittest.main(testRunner=unittest.TextTestRunner(stream=sys.stdout))
