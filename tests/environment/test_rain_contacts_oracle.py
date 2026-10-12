import sys
import unittest
from copy import deepcopy
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2]/'tools'))
from verify_rain_presets import check_contacts


class ContactOracle(unittest.TestCase):
    def sample(self):
        return {'impact_model': 'drop-contacts/v1', 'impact_atlas': 'cyberpunk-rain-impact-atlas-v3',
                'max_impact_quads': 162, 'impacts': 2, 'solid_impacts': 1, 'water_impacts': 1,
                'impact_quads': 3, 'new_impacts': 2, 'resolved': {'visual': {'impact_lifetime': .55}},
                'contacts': [
                    {'id': 7, 'age': .12, 'water': 0, 'point': [0, 0, 1], 'normal': [0, 1, 0]},
                    {'id': 8, 'age': .15, 'water': 1, 'point': [1, 0, 1], 'normal': [0, 1, 0]}]}

    def test_solid_water_and_dry(self):
        check_contacts(self.sample())
        sample = self.sample()
        for key in ('impacts', 'solid_impacts', 'water_impacts', 'impact_quads', 'new_impacts'):
            sample[key] = 0
        sample['contacts'] = []
        check_contacts(sample)

    def test_missing_duplicate_and_expired_contacts(self):
        for defect in ('missing', 'duplicate', 'expired'):
            sample = self.sample()
            if defect == 'missing': sample['contacts'].pop()
            elif defect == 'duplicate': sample['contacts'][1]['id'] = 7
            else: sample['contacts'][0]['age'] = .55
            with self.assertRaises(AssertionError): check_contacts(sample)

    def test_invalid_surface_metadata(self):
        for field, value in (('point', [0, float('nan'), 0]), ('normal', [0, .1, 0]), ('water', 2)):
            sample = deepcopy(self.sample());sample['contacts'][0][field] = value
            with self.assertRaises(AssertionError): check_contacts(sample)

    def test_wrong_assets_and_unbounded_work(self):
        for field, value in (('impact_model', 'world-rings/v1'), ('impact_atlas', 'old'),
                             ('new_impacts', 82), ('impact_quads', 163), ('water_impacts', 0)):
            sample = self.sample();sample[field] = value
            with self.assertRaises(AssertionError): check_contacts(sample)


if __name__ == '__main__': unittest.main()
