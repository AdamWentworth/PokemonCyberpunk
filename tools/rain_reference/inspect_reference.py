import json
from pathlib import Path
import unreal

ROOT = Path(__file__).resolve().parent
registry = unreal.AssetRegistryHelpers.get_asset_registry()
registry.search_all_assets(True)
assets = registry.get_assets_by_path('/Game/AllRainSystem', recursive=True)
report = {'engine': unreal.SystemLibrary.get_engine_version(), 'assets': [], 'api': {}}
for name in ('NiagaraSystem', 'NiagaraComponent', 'NiagaraEditorScriptingUtilities',
             'ObjectExporterT3D', 'AssetExportTask', 'AutomationLibrary'):
    cls = getattr(unreal, name, None)
    report['api'][name] = [x for x in dir(cls) if not x.startswith('_')] if cls else None

for entry in assets:
    obj = entry.get_asset()
    item = {'path': obj.get_path_name(), 'class': obj.get_class().get_name(), 'properties': {}}
    for prop in ('duration', 'num_channels', 'volume', 'pitch', 'looping',
                 'fixed_bounds', 'determinism', 'random_seed', 'warmup_time',
                 'warmup_tick_count', 'warmup_tick_delta', 'local_space',
                 'override_parameters', 'exposed_parameters'):
        try:
            item['properties'][prop] = str(obj.get_editor_property(prop))
        except Exception:
            pass
    try:
        task = unreal.AssetExportTask()
        task.object = obj
        task.filename = str(ROOT / (obj.get_name() + '.copy'))
        task.automated = True
        task.prompt = False
        task.replace_identical = True
        task.exporter = unreal.ObjectExporterT3D()
        item['text_export'] = unreal.Exporter.run_asset_export_task(task)
    except Exception as exc:
        item['export_error'] = str(exc)
    report['assets'].append(item)

(ROOT / 'asset-inspection.json').write_text(json.dumps(report, indent=2), encoding='utf-8')
unreal.log('RAIN_REFERENCE_INSPECTION_COMPLETE: ' + str(len(report['assets'])))
