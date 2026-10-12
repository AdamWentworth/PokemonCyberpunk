import json
import os
from pathlib import Path
import time
import traceback
import unreal

ROOT = Path(__file__).resolve().parent
MOTION = os.environ.get('PHLOSION_RAIN_REFERENCE_MOTION') == '1'
OUT = ROOT / ('motion-captures' if MOTION else 'captures')
OUT.mkdir(exist_ok=True)
unreal.EditorPythonScripting.set_keep_python_script_alive(True)
level = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
map_path = '/Game/RainReference/MotionCalibration' if MOTION else '/Game/RainReference/Calibration'
if unreal.EditorAssetLibrary.does_asset_exist(map_path):
    if not level.load_level(map_path):
        raise RuntimeError('Cannot load isolated reference map: ' + map_path)
elif not level.new_level(map_path):
    raise RuntimeError('Cannot create isolated reference map: ' + map_path)
world = unreal.EditorLevelLibrary.get_editor_world()
cube = unreal.load_asset('/Engine/BasicShapes/Cube.Cube')

def block(label, position, scale):
    actor = actors.spawn_actor_from_class(unreal.StaticMeshActor, unreal.Vector(*position))
    actor.set_actor_label(label)
    component = actor.static_mesh_component
    component.set_static_mesh(cube)
    component.set_mobility(unreal.ComponentMobility.MOVABLE)
    actor.set_actor_scale3d(unreal.Vector(*scale))
    return actor

block('Ground_50m', (0, 0, -25), (50, 50, 0.5))
block('Roof_6x8m', (0, 0, 350), (6, 8, 0.2))
block('RoofPost_Left', (0, -350, 170), (0.2, 0.2, 3.4))
block('RoofPost_Right', (0, 350, 170), (0.2, 0.2, 3.4))
block('SolidWall', (650, 0, 160), (0.25, 8, 3.2))
block('ExposedBlock', (-450, 200, 75), (1.5, 1.5, 1.5))

sun = actors.spawn_actor_from_class(unreal.DirectionalLight, unreal.Vector(0, 0, 1000), unreal.Rotator(pitch=-45, yaw=-35, roll=0))
sun.light_component.set_mobility(unreal.ComponentMobility.MOVABLE)
sun.light_component.set_intensity(4.0)
sky = actors.spawn_actor_from_class(unreal.SkyLight, unreal.Vector(0, 0, 800))
sky.light_component.set_mobility(unreal.ComponentMobility.MOVABLE)
sky.light_component.set_intensity(1.0)
actors.spawn_actor_from_class(unreal.SkyAtmosphere, unreal.Vector(0, 0, 0))
sun.light_component.set_editor_property('atmosphere_sun_light', True)
sky.light_component.recapture_sky()

camera = actors.spawn_actor_from_class(unreal.CameraActor, unreal.Vector(-1200, -900, 170), unreal.Rotator(pitch=-3, yaw=37, roll=0))
camera.camera_component.set_field_of_view(60.0)
system = unreal.load_asset('/Game/AllRainSystem/Rain/Rain_NS.Rain_NS')
parameter_probe = {}
for prop in ('system_update_script', 'exposed_parameters', 'emitter_handles'):
    try:
        value = system.get_editor_property(prop)
        parameter_probe[prop] = str(value)
        if prop == 'system_update_script':
            try:
                store = value.get_editor_property('rapid_iteration_parameters')
                parameter_probe['rapid_iteration_parameters'] = str(store)
            except Exception as exc:
                parameter_probe['rapid_iteration_error'] = str(exc)
    except Exception as exc:
        parameter_probe[prop] = str(exc)
(ROOT / 'parameter-probe.json').write_text(json.dumps(parameter_probe, indent=2))
rain_components = []
for index in range(4):
    rain_actor = actors.spawn_actor_from_class(unreal.NiagaraActor, unreal.Vector(0, 0, 1400))
    rain = rain_actor.get_component_by_class(unreal.NiagaraComponent)
    rain.set_asset(system)
    rain.set_random_seed_offset(index * 97)
    rain.set_editor_property('auto_activate', True)
    rain.activate(True)
    rain_components.append(rain)

audio = unreal.load_asset('/Game/AllRainSystem/Rain/RainFX.RainFX')
task = unreal.AssetExportTask()
task.object = audio
task.filename = str(ROOT / 'RainFX-reference-only.wav')
task.automated = True
task.prompt = False
task.replace_identical = True
task.exporter = unreal.SoundExporterWAV()
audio_exported = unreal.Exporter.run_asset_export_task(task)

unreal.EditorLevelLibrary.editor_set_game_view(True)
editor = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem)
editor.set_level_viewport_camera_info(camera.get_actor_location(), camera.get_actor_rotation())
unreal.SystemLibrary.execute_console_command(world, 'r.ScreenPercentage 100')
unreal.SystemLibrary.execute_console_command(world, 'r.EyeAdaptationQuality 0')
unreal.SystemLibrary.execute_console_command(world, 'r.MotionBlurQuality 0')
unreal.SystemLibrary.execute_console_command(world, 'r.TonemapperFilm 1')

cases = [(lighting, profile, view) for lighting in ('noon', 'night')
         for profile in ('off', 'light', 'steady', 'heavy')
         for view in ('exposed', 'sheltered', 'moving')]
if MOTION:
    cases = [(lighting, profile, 'moving') for lighting in ('noon', 'night')
             for profile in ('light', 'steady', 'heavy')]
state = {'index': -1, 'stage': 'warmup', 'deadline': time.monotonic() + 25, 'task': None,
         'frames': [], 'audio_exported': audio_exported}

def configure(case):
    lighting, profile, view = case
    count = {'off': 0, 'light': 1, 'steady': 2, 'heavy': 4}[profile]
    sun.light_component.set_intensity(4.0 if lighting == 'noon' else 0.12)
    sun.light_component.set_light_color(unreal.LinearColor(1.0, 0.95, 0.85) if lighting == 'noon' else unreal.LinearColor(0.55, 0.65, 1.0))
    if view == 'sheltered': position, rotation = (0, -220, 170), (-3, 0, 0)
    elif view == 'moving': position, rotation = (-750, -1000, 170), (-3, 53, 0)
    else: position, rotation = (-1200, -900, 170), (-3, 37, 0)
    camera.set_actor_location(unreal.Vector(*position), False, False)
    camera.set_actor_rotation(unreal.Rotator(pitch=rotation[0], yaw=rotation[1], roll=rotation[2]), False)
    editor.set_level_viewport_camera_info(camera.get_actor_location(), camera.get_actor_rotation())
    for index, rain in enumerate(rain_components):
        rain.set_paused(False)
        rain.set_visibility(index < count, True)
        rain.reinitialize_system()
        if index < count:
            rain.advance_simulation(180, 1.0 / 60.0)
            if MOTION:
                rain.set_paused(True)
        else:
            rain.deactivate()
    return count

def tick(delta):
    try:
        if time.monotonic() < state['deadline']:
            return
        if state['stage'] in ('warmup', 'next'):
            state['index'] += 1
            if state['index'] == len(cases):
                (ROOT / ('motion-report.json' if MOTION else 'capture-report.json')).write_text(json.dumps(state, indent=2), encoding='utf-8')
                unreal.unregister_slate_post_tick_callback(handle)
                unreal.log('RAIN_REFERENCE_CAPTURE_COMPLETE')
                unreal.SystemLibrary.quit_editor()
                return
            case = cases[state['index']]
            count = configure(case)
            state['case'] = {'lighting': case[0], 'profile': case[1], 'view': case[2], 'system_count': count}
            state['motion_frame'] = 0
            state['stage'] = 'capture'
            state['deadline'] = time.monotonic() + 2
            (ROOT / 'capture-stage.json').write_text(json.dumps({k: v for k, v in state.items() if k != 'task'}, indent=2))
        elif state['stage'] == 'capture':
            case = cases[state['index']]
            name = '-'.join(case)
            if case[2] == 'moving':
                frame = state['motion_frame']
                camera.set_actor_location(unreal.Vector(-750 + frame * (4 if MOTION else 20), -1000 + frame * (1.6 if MOTION else 8), 170), False, False)
                camera.set_actor_rotation(unreal.Rotator(pitch=-3, yaw=53 + frame * (0.1 if MOTION else 0.5), roll=0), False)
                for rain in rain_components[:state['case']['system_count']]:
                    if MOTION:
                        rain.set_paused(False)
                    rain.advance_simulation(2 if MOTION else 6, 1.0 / 60.0)
                    if MOTION:
                        rain.set_paused(True)
                name += '-' + str(frame).zfill(3)
            name += '.png'
            state['pending_file'] = name
            state['task'] = unreal.AutomationLibrary.take_high_res_screenshot(1280, 720, str(OUT / name), camera)
            state['stage'] = 'wait'
            state['deadline'] = time.monotonic() + (0.01 if MOTION else 0.05)
        elif state['stage'] == 'wait':
            if state['task'].is_task_done():
                item = dict(state['case'])
                item['file'] = state['pending_file']
                state['frames'].append(item)
                state['task'] = None
                if cases[state['index']][2] == 'moving' and state['motion_frame'] < (59 if MOTION else 11):
                    state['motion_frame'] += 1
                    state['stage'] = 'capture'
                else:
                    state['stage'] = 'next'
            else:
                state['deadline'] = time.monotonic() + (0.01 if MOTION else 0.05)
    except Exception:
        (ROOT / 'capture-error.txt').write_text(traceback.format_exc(), encoding='utf-8')
        unreal.unregister_slate_post_tick_callback(handle)
        unreal.log_error(traceback.format_exc())
        unreal.SystemLibrary.quit_editor()

handle = unreal.register_slate_post_tick_callback(tick)
unreal.log('RAIN_REFERENCE_CAPTURE_READY')
