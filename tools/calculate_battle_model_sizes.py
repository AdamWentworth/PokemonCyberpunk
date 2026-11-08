"""Calculate engine-independent battle model sizes from measured idle dimensions."""
import argparse
import json
import math
from pathlib import Path
import struct


def uniform_scale(reference, model):
    """Balance relative width, height and length error without changing proportions."""
    if len(reference) != 3 or len(model) != 3:
        raise ValueError('Expected width, height and length in the same units')
    if any(isinstance(v, bool) or not isinstance(v, (int, float)) or
           not math.isfinite(v) or v <= 0 for v in [*reference, *model]):
        raise ValueError('Dimensions must be finite and positive')
    return math.exp(sum(math.log(r) - math.log(m) for r, m in zip(reference, model)) / 3)


def calculate(document):
    if document['method'] != 'geometric_mean_extent_ratio_v1':
        raise ValueError('Unknown sizing method')
    result = {}
    for species in document['species']:
        name = species['name']
        if name in result:
            raise ValueError(f'Duplicate species: {name}')
        values = {}
        for engine in ['phlosion', 'unreal']:
            model = species['models'][species[engine + '_model']]
            size = model['idle_median_size_m']
            scale = uniform_scale(species['reference']['idle_median_size_m'], size)
            normalization = model.get('phlosion_normalization', 1) if engine == 'phlosion' else 1
            if not math.isfinite(normalization) or normalization <= 0:
                raise ValueError(f'Invalid renderer normalization: {name}')
            values[engine] = {
                'model': species[engine + '_model'],
                'geometry_scale': scale,
                'actor_scale': scale / normalization,
                'scaled_size_m': [v * scale for v in size],
            }
        result[name] = values
    return result


def check_scene(root, document, result, check_assets):
    scene = json.loads((root / 'config/scenes/outskirt_battle_preview.json').read_text())
    for species in document['species']:
        name = species['name']
        actors = [a for a in scene['actors'] if a['display_name'] == name]
        if len(actors) != 1:
            raise ValueError(f'Expected one battle actor: {name}')
        actor = actors[0]
        model = species['models'][species['phlosion_model']]
        if not math.isclose(actor.get('scale', 1), result[name]['phlosion']['actor_scale'], rel_tol=1e-6):
            raise ValueError(f'Battle scale differs from calibration: {name}')
        if 'native_object' in actor:
            if actor['native_sha256'] != model['phlosion_object_sha256']:
                raise ValueError(f'Remeasure the changed model package: {name}')
            if check_assets:
                data = (root / actor['native_object']).with_name('model.phmesh').read_bytes()
                if data[:4] != b'PHME':
                    raise ValueError(f'Invalid cooked mesh: {name}')
                offset = struct.unpack_from('<Q', data, 64)[0]
                actual = struct.unpack_from('<f', data, offset)[0]
                if not math.isclose(actual, model['phlosion_normalization'], rel_tol=1e-6):
                    raise ValueError(f'Renderer normalization changed: {name}')
        elif actor['sha256'] != model['mesh_sha256']:
            raise ValueError(f'Remeasure the changed GLB: {name}')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output', type=Path, help='Write portable scale values for an authoring tool')
    parser.add_argument('--check', action='store_true', help='Check the authored Phlosion scene')
    parser.add_argument('--check-assets', action='store_true', help='Also check private cooked normalization')
    args = parser.parse_args()
    root = Path(__file__).resolve().parent.parent
    document = json.loads((root / 'config/assets/battle_model_sizes.json').read_text())
    result = calculate(document)
    if args.check or args.check_assets:
        check_scene(root, document, result, args.check_assets)
    text = json.dumps(result, indent=2) + '\n'
    if args.output:
        args.output.write_text(text)
    print(text, end='')


if __name__ == '__main__':
    main()
