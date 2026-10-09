"""Verify native camera cadence, persistent turn RNG, reset and subframe sampling."""

import argparse
import hashlib
import json
import math
from collections import defaultdict
from pathlib import Path


def read(path):
    return json.loads(Path(path).read_text(encoding="utf-8-sig"))


def advance_random(state, draws):
    assert 0 <= draws < 1000, ("invalid move-camera draw count", draws)
    for _ in range(draws):
        state = (state * 0x343FD + 0x269EC3) & 0xFFFFFFFF
    return state


def distance(a, b):
    assert len(a) == len(b) == 3
    return math.dist(a, b)


def verify_second_turn(samples):
    groups = defaultdict(list)
    for record, state in samples:
        groups[record["move"], record["hz"]].append((record, state))
    for key, records in groups.items():
        anchors = [(record, state) for record, state in records if record["stage"] == "anchor"]
        assert len(anchors) == 1, (key, "missing command anchor")
        anchor_record, anchor = anchors[0]
        anchor_tick = anchor_record.get("battle_ticks", 1164 if key[0] == "bite" else 1684)
        assert abs(anchor["tick"] + 60 * anchor["camera_presentation_remainder_seconds"] - anchor_tick) < .001
        assert anchor["rules"]["turn"] == 2 and anchor["rules"]["screen"] == "command", key
        assert all(member["hp"] > 0 and member["max_hp"] == 999 for member in anchor["rules"]["party"]), key
        initial = anchor["move_camera_random"]
        assert initial["draw_count"] > 0, (key, "first turn did not consume shot RNG")
        seeds = [state for record, state in records if record["stage"] == "seed"]
        if "battle_ticks" in anchor_record:
            assert len(seeds) == 1, (key, "missing selection seed")
        seed = seeds[0]["move_camera_random"] if seeds else initial
        assert seed["draw_count"] == initial["draw_count"], (key, "selection reset/consumed move RNG")
        phase_counts = {}
        for record, state in records:
            if record["stage"] in ("anchor", "seed", "reset"):
                continue
            rules = state["rules"]
            assert rules["turn"] == 2 and rules["screen"] == "resolving", key
            assert rules["current_action"]["vfx_cue"] == key[0], key
            action_offset = record.get("action_offset_ticks", 24 if key[0] == "bite" else 0)
            origin = record.get("resolution_origin_tick", anchor_tick)
            assert rules["action_delay"] == state["tick"] - origin - action_offset, (key, rules["action_delay"])
            random = state["move_camera_random"]
            draws = random["draw_count"] - seed["draw_count"]
            assert draws > 0 and random["state"] == advance_random(seed["state"], draws), (key, "RNG did not continue")
            phases = state["move_camera_phases"]
            assert phases and all(phase["turn"] == 2 and phase["cue"] == key[0] for phase in phases), key
            active = max(phases, key=lambda phase: phase["phase"])
            assert active["subject"] == state["camera_subject"] and active["motion"] == state["camera_motion"], key
            assert state["camera_mode"] in (("impact",) if active["phase"] == 1 else ("attack", "effect")), key
            phase_counts[active["phase"]] = random["draw_count"]
        assert set(phase_counts) == {0, 1} and phase_counts[1] > phase_counts[0], (key, "need attack and damage shots")
    return len(groups)


def verify_subframes(samples):
    groups = defaultdict(list)
    for record, state in samples:
        assert record["hz"] == 240, "subframe probe requires 240 Hz"
        groups[record["move"]].append((record, state))
    movement = {}
    for move, records in groups.items():
        records.sort(key=lambda item: item[0]["source_ticks"])
        assert [record["source_ticks"] for record, _ in records] == [260, 260.25, 260.5, 260.75], move
        reference = records[0][1]
        for _, state in records:
            assert state["tick"] == 260 and state["rules"] == reference["rules"], (move, "fixed state advanced")
            assert state["move_camera_random"] == reference["move_camera_random"], (move, "render consumed RNG")
            assert state["move_camera_phases"] == reference["move_camera_phases"], (move, "render mutated cached shot")
            assert state["camera_mode"] == "impact" and state["camera_subject"] == 2, move
            phase = next(phase for phase in state["move_camera_phases"] if phase["phase"] == 1)
            follow = phase["follow"]
            fraction = min(1.0, (follow["elapsed_seconds"] + state["camera_presentation_remainder_seconds"]) /
                           follow["duration_seconds"])
            root = state["actors"][phase["subject"]]["position"]
            expected = [origin + start + (end - start) * fraction
                        for origin, start, end in zip(root, follow["start"], follow["end"])]
            assert distance(state["camera"]["target"], expected) < .0002, (move, "target omitted fractional follow")
        steps = {field: [distance(left[1]["camera"][field], right[1]["camera"][field])
                         for left, right in zip(records, records[1:])] for field in ("position", "target")}
        assert all(step > 1e-7 for values in steps.values() for step in values), (move, "frozen subframe camera", steps)
        movement[move] = steps
    return movement


def verify(manifest):
    assert manifest["schema"] in ("cyberpunk-camera-time-v1", "cyberpunk-camera-time-v2")
    current = manifest["schema"] == "cyberpunk-camera-time-v2"
    case = manifest.get("case", "first-turn")
    assert case in ("first-turn", "second-turn", "opponent", "reset", "subframe", "starter", "umbreon-damage"), case
    assert manifest["records"], "empty capture manifest"
    if current:
        assert manifest["sample_clock"] == ("battle" if case == "subframe" else "resolution"), "wrong sample clock"
    groups = defaultdict(list)
    samples = []
    identities = set()
    for record in manifest["records"]:
        capture = read(record["path"])
        state = capture["state"]
        if not current and case == "starter" and record["move"] == "swift" and record["source_ticks"] == 580:
            record = dict(record, stage="handoff")
        stage = record.get("stage", "sample")
        label = f'{record["move"]}/{record["hz"]}/{record.get("trial", case)}/{stage}/{record["source_ticks"]}'
        if current:
            assert stage in ("reset", "seed", "anchor", "sample", "before-reset", "handoff"), (label, "unknown stage")
            if stage in ("sample", "handoff", "before-reset"):
                origin = 0 if manifest["sample_clock"] == "battle" else record["resolution_origin_tick"]
                assert abs(record["battle_ticks"] - origin - record["source_ticks"]) < 1e-8, (label, "sample clock metadata")
            elif stage == "seed":
                assert record["battle_ticks"] == record["resolution_origin_tick"], (label, "selection clock metadata")
            elif stage == "reset":
                assert record["battle_ticks"] == record["source_ticks"] == 0, (label, "reset clock metadata")
        assert label not in identities, (label, "duplicate capture")
        identities.add(label)
        assert capture["api"] == manifest["renderer"], label
        if "render_frame" in record:
            assert capture["render_frame"] == record["render_frame"], (label, "capture frame")
        remainder = state["camera_presentation_remainder_seconds"]
        assert 0 <= remainder <= 1 / 60, label
        presented_tick = state["tick"] + 60 * remainder
        assert abs(presented_tick - record.get("battle_ticks", record["source_ticks"])) < 0.001, (label, presented_tick)
        rules = state["rules"]
        delay = rules["action_delay"] + 60 * remainder
        if current and stage in ("seed", "anchor", "reset"):
            expected_screen = ("command",) if stage in ("anchor", "reset") else ("move", "target")
            assert rules["screen"] in expected_screen and rules["current_action"] is None, (label, "selection/reset state")
            assert rules["action_delay"] == 0, label
            assert rules["turn"] == (1 if stage == "reset" else record["expected_turn"]), label
            if stage == "reset":
                assert state["tick"] == 0 and not state["move_camera_phases"], label
                assert state["move_camera_random"]["draw_count"] == 0, label
        elif stage == "handoff":
            assert case == "starter" and record["move"] == "swift" and record["source_ticks"] == 580, (label, "unknown handoff")
            assert rules["turn"] == 1 and rules["screen"] == "resolving" and rules["action_index"] == 1, (label, "reaction handoff")
            assert rules["action_delay"] == 0, (label, "handoff action clock")
            assert rules["current_action"]["actor"] == 1 and rules["current_action"]["move"] == "Wait", (label, "handoff action")
            assert not state["camera_group"] and not any(state["actors"][i]["damage_reaction"] for i in (2, 3)), (label, "stale paired reaction")
            assert state["camera_subject"] == 1, (label, "handoff camera owner")
            # The director retains diagnostic history when the next move has no
            # profile; its lookup rejects caches from the previous action.
            assert all(p["cue"] == "swift" and p["turn"] == 1 and p["action_index"] == 0
                       for p in state["move_camera_phases"]), (label, "handoff cached history")
        elif stage != "anchor" and record["source_ticks"] > 0:
            action = rules["current_action"]
            assert rules["screen"] == "resolving" and isinstance(action, dict) and \
                action.get("vfx_cue") == record["move"], (label, "requested action did not run", action)
            actor = record.get("expected_actor", 3 if case in ("opponent", "umbreon-damage") else
                               0 if case == "starter" or record["move"] == "bite" else 1)
            assert action["actor"] == actor, (label, "requested action actor")
            targets = record.get("expected_targets", [0] if case == "umbreon-damage" else
                                 [1] if case == "opponent" or record["move"] == "helping-hand" else
                                 [0] if record["move"] in ("moonlight", "morning-sun") else
                                 [0, 1] if record["move"] == "reflect" else
                                 [2, 3] if record["move"] == "swift" else [2])
            assert rules["turn"] == record.get("expected_turn", 2 if case == "second-turn" else 1) and \
                action["targets"] == targets, (label, "requested action turn/targets")
            if current:
                assert abs(delay - (presented_tick - record["resolution_origin_tick"] - record["action_offset_ticks"])) < .001, (label, "action clock")
            phases = state["move_camera_phases"]
            assert all(p["cue"] == record["move"] and p["turn"] == rules["turn"] and
                       p["action_index"] == rules["action_index"] for p in phases), (label, "stale camera phase")
            camera_start = 56 if record["move"] == "bite" else 54 if record["move"] == "confusion" else 64
            # Reflect's simultaneous recipient shot uses group framing instead
            # of an individual cached phase.
            if record["move"] != "reflect" and delay >= camera_start:
                assert phases, (label, "requested action has no camera phases")
        if not current and record["source_ticks"] == 0:
            assert state["tick"] == 0 and state["rules"]["action_delay"] == 0, label
            assert state["rules"]["screen"] == "resolving", label
            assert state["move_camera_random"] == {"state": 64, "draw_count": 0, "previous_motion": -1}, label
        if case == 'umbreon-damage':
            actor = state['actors'][0]
            delay = state['rules']['action_delay']
            reacting = 181 <= delay < 479
            assert actor['animation'] == ('GC_Umbreon_Damage' if reacting else 'GC_Umbreon_Idle'), label
            assert actor['damage_reaction'] == reacting, label
            if reacting:
                assert abs(actor['animation_time']-(delay-181)/60) < .0001, label
            if 161 <= delay < 547:
                assert state['camera_subject'] == 0 and state['rules']['current_action']['target'] == 0, label
                assert state['rules']['minimum_action_completion_tick'] == 480, label
        if case == 'first-turn' and record['move'] == 'bite':
            actor = state['actors'][0]
            delay = state['rules']['action_delay']
            attacking = 56 <= delay < 161
            assert actor['animation'] == ('GC_Umbreon_Physical' if attacking else 'GC_Umbreon_Idle'), label
            if attacking:
                assert abs(actor['animation_time']-(delay-56)/60) < .0001, label
            if 56 <= delay < 240:
                assert state['camera_subject'] == (2 if delay >= 158 else 0), (label, 'clip cutoff')
                if delay >= 158:
                    target_phase = next(p for p in state['move_camera_phases'] if p['phase'] == 1)
                    assert target_phase['start_delay'] == 161, (label, 'native camera clock moved')
        if case == 'first-turn' and record['move'] == 'confusion':
            actor = state['actors'][1]
            delay = state['rules']['action_delay']
            attacking = 54 <= delay < 304
            assert actor['animation'] == ('GC_Espeon_Attack' if attacking else 'GC_Espeon_Idle'), label
            if attacking:
                assert abs(actor['animation_time']-(delay-54)/60) < .0001, label
        if case == "opponent" and stage == "sample":
            action = state["rules"]["current_action"]
            assert action["actor"] == 3 and action["target"] == 1 and action["vfx_cue"] == record["move"], label
            expected_subject = 1 if delay >= (161 if record["move"] == "bite" else 198) else 3
            if delay >= (56 if record["move"] == "bite" else 54):
                assert state["camera_subject"] == expected_subject, label
                assert state["move_camera_phases"][-1]["subject"] == expected_subject, label
            else:
                assert not state["move_camera_phases"], label
        if case == "starter" and stage == "sample":
            action = state["rules"]["current_action"]
            assert action["actor"] == 0 and action["vfx_cue"] == record["move"], (label, action)
            if record['move'] == 'reflect' and delay >= 64:
                assert len(state['camera_group']) == 2, (label, 'missing barrier group shot')
            if record['move'] == 'quick-attack':
                expected = action['targets'][0] if delay >= 168 else 0
                assert state['camera_subject'] == expected, (label,'lunge recovery on attacker shot')
                actor = state['actors'][0]
                delay = state['rules']['action_delay']
                attacking = 32 <= delay < 246
                assert actor['animation'] == ('GC_Umbreon_Physical' if attacking else 'GC_Umbreon_Idle'), label
                if attacking:
                    assert abs(actor['animation_time']-(delay-32)/60*.75) < .0001, label
        if case == 'starter' and state['camera_group']:
            group = state['camera_group']
            assert len(group) == 2 and group[0]['radius'] == group[1]['radius'], label
            mean = [sum(a['center'][k] for a in group)/2 for k in range(3)]
            assert distance(mean, state['camera_group_mean']) < 1e-5, (label,'biased group target')
            assert distance(state['camera_group_focus'], state['camera']['target']) < 1e-5, (label,'lost filtered target')
            if record['move'] == 'reflect':
                assert distance(mean, state['camera_group_focus']) < 1e-5, (label,'filtered barrier shot')
            assert [a['slot'] for a in group] == state['rules']['current_action']['targets'], label
        if case == 'starter' and record['move'] == 'swift':
            tick = record["source_ticks"] if stage == "handoff" else delay
            if 224 <= tick < 580:
                assert state['rules']['current_action']['vfx_cue'] == 'swift', (label,'early reaction handoff')
                assert len(state['camera_group']) == 2, (label,'lost paired reaction shot')
                assert state['rules']['minimum_action_completion_tick'] == 580, label
            if tick >= 264 and tick < 579:
                assert not state['actors'][3]['damage_reaction'] and state['actors'][2]['damage_reaction'], (label,'unequal clip completion')
            if tick == 580:
                assert not state['camera_group'] and state['rules']['action_index'] == 1, (label,'late reaction handoff')
        for field in ("position", "target", "fov"):
            values = [state["camera"][field]] if field == "fov" else state["camera"][field]
            assert len(values) == (1 if field == "fov" else 3) and all(math.isfinite(value) for value in values), label
        if stage != "before-reset":
            groups[record["move"], stage, record["source_ticks"]].append((record, state))
        else:
            assert state["move_camera_random"]["draw_count"] > 0, (label, "reset never exercised a move stream")
        samples.append((record, state))

    maxima = {"position": 0.0, "target": 0.0, "fov": 0.0}
    comparisons = 0
    for key, records in groups.items():
        reference = next((state for record, state in records if record["hz"] == 60), records[0][1])
        for record, state in records:
            label = f'{key}/{record["hz"]}'
            for field in ("camera_mode", "camera_subject", "camera_motion", "move_camera_random"):
                assert state[field] == reference[field], (label, field)
            if case == 'umbreon-damage' or (case == 'first-turn' and record['move'] in ('bite','confusion')) or (case == 'starter' and record['move'] == 'quick-attack'):
                index = 1 if case == 'first-turn' and record['move'] == 'confusion' else 0
                actor, expected = state['actors'][index], reference['actors'][index]
                assert actor['animation'] == expected['animation'], label
                rate = .75 if record['move'] == 'quick-attack' and actor['animation'] == 'GC_Umbreon_Physical' else 1
                actual_time = actor['animation_time'] + state['camera_presentation_remainder_seconds']*rate
                expected_time = expected['animation_time'] + reference['camera_presentation_remainder_seconds']*rate
                assert abs(actual_time-expected_time) < .0001, (label, 'animation time')
            if case == "starter":
                for field in ("move_effects", "actor_afterimages"):
                    assert state[field] == reference[field], (label, field)
                for field in ("helping_hand", "reflect_turns", "last_move_succeeded", "result_message"):
                    assert state["rules"][field] == reference["rules"][field], (label, field)
                assert state['rules']['pending_heal'] == reference['rules']['pending_heal'], label
                assert max(abs(a-b) for a,b in zip(state['displayed_hp'], reference['displayed_hp'])) < .02, (label, 'frame-dependent healing')
                if state['camera_group']:
                    assert distance(state['camera_group_focus'], reference['camera_group_focus']) < .0002, (label, 'frame-dependent damping')
                assert len(state['camera_group']) == len(reference['camera_group']), label
                for actual, expected in zip(state['camera_group'],reference['camera_group']):
                    assert actual['slot'] == expected['slot'] and distance(actual['center'],expected['center']) < .0002, label
            for field in ("turn", "screen", "action_index", "current_action", "party", "history"):
                assert state["rules"][field] == reference["rules"][field], (label, field)
            # Float CLI deltas may land just below an exact fixed-tick boundary.
            # Fractional presentation must still match; lifecycle remains fixed.
            delay_difference = state["rules"]["action_delay"] - reference["rules"]["action_delay"]
            assert delay_difference == (state["tick"] - reference["tick"] if state["rules"]["screen"] == "resolving" else 0), label
            for field in maxima:
                values, expected = state["camera"][field], reference["camera"][field]
                if field == "fov":
                    values, expected = [values], [expected]
                assert all(math.isfinite(value) for value in values), label
                difference = max(abs(a - b) for a, b in zip(values, expected))
                maxima[field] = max(maxima[field], difference)
                assert difference < 0.0002, (label, field, difference)
            comparisons += 1
    checks = {}
    streams = defaultdict(list)
    for record, state in samples:
        streams[record["move"], record["hz"], record.get("trial", case)].append((record, state))
    for key, records in streams.items():
        assert any(record.get("stage", "sample") == "sample" and record["source_ticks"] > 0
                   for record, _ in records), (key, "requested action samples missing")
        if current:
            assert sum(record["stage"] == "seed" for record, _ in records) == 1, (key, "selection seed missing/duplicated")
            if key[2] == "reset":
                assert sum(record["stage"] == "before-reset" for record, _ in records) == 1, (key, "reset did not exercise prior stream")
    checks["requested_action_streams"] = len(streams)
    if case == 'starter':
        recoil = [state for record,state in samples if record['move'] == 'swift' and
                  record['hz'] == manifest['records'][0]['hz'] and state['camera_group']]
        if len(recoil) > 1:
            movement = max(distance(recoil[0]['camera']['target'], s['camera']['target']) for s in recoil[1:])
            fractional = all(s['tick'] == recoil[0]['tick'] for s in recoil)
            assert movement > (1e-7 if fractional else .001), ('paired camera stayed at the static slots',movement)
            if fractional:
                assert all(distance(a['camera']['target'],b['camera']['target']) > 1e-7
                           for a,b in zip(recoil,recoil[1:])), 'paired camera froze between simulation ticks'
            checks['paired_recoil_follow_distance'] = movement
    if case == "second-turn":
        checks["persistent_rng_groups"] = verify_second_turn(samples)
    elif case == "subframe":
        checks["subframe_step_distances"] = verify_subframes([(record, state) for record, state in samples if record["stage"] == "sample"])
    elif case == "reset":
        assert manifest["reset_at_source_tick"] >= 280
        for key, records in groups.items():
            for hz in {record["hz"] for record, _ in records}:
                assert {record["trial"] for record, _ in records if record["hz"] == hz} == {"fresh", "reset"}, key
        assert all((move, "reset" if current else "sample", 0) in groups for move, _, _ in groups), "reset needs tick-zero samples"
        checks["reset_matches_fresh_groups"] = len(groups)
    if manifest.get("draw_capture", False):
        from PIL import Image

        assert case == "subframe", "draw capture is restricted to the subframe probe"
        hashes = defaultdict(dict)
        pixel_hashes = defaultdict(dict)
        for record, state in samples:
            if record.get("stage") != "sample":
                continue
            png = Path(record["screenshot"]).read_bytes()
            assert png.startswith(b"\x89PNG\r\n\x1a\n"), record["screenshot"]
            hashes[record["move"]][str(record["source_ticks"])] = hashlib.sha256(png).hexdigest()
            with Image.open(record["screenshot"]) as image:
                x, y, width, height = state["viewport"]
                assert x >= 0 and y >= 0 and width > 0 and height > 0 and \
                    x + width <= image.width and y + height <= image.height, (record["screenshot"], "invalid game viewport")
                pixels = image.crop((x, y, x + width, y + height)).convert("RGB").tobytes()
            pixel_hashes[record["move"]][str(record["source_ticks"])] = hashlib.sha256(pixels).hexdigest()
        assert all(len(set(values.values())) > 1 for values in pixel_hashes.values()), "subframe game pixels are unchanged"
        checks["draw_capture_sha256"] = dict(hashes)
        checks["draw_capture_game_pixel_sha256"] = dict(pixel_hashes)
    return {"passed": True, "case": case, "captures": comparisons, "time_points": len(groups),
              "rates": sorted({record["hz"] for record in manifest["records"]}),
              "maximum_difference": maxima,
              "checks": checks,
              "scope": "native clock/sequence/RNG/pose sampling; visual rendering checked separately"}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("manifest", type=Path)
    args = parser.parse_args()
    report = verify(read(args.manifest))
    (args.manifest.parent / "report.json").write_text(json.dumps(report, indent=2) + "\n")
    print(json.dumps(report, indent=2))


if __name__ == "__main__":
    main()
