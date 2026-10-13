import sys
import unittest
from copy import deepcopy
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2]/'tools'))
from verify_rain_presets import check_contacts


class ContactOracle(unittest.TestCase):
    def sample(self):
        return {'impact_model': 'drop-contacts/v1', 'impact_atlas': 'cyberpunk-rain-dance-contact-v1',
                'max_impact_quads': 1701, 'impacts': 2, 'solid_impacts': 1, 'water_impacts': 1,
                'max_glow_quads': 81, 'max_mist_quads': 784, 'glow_quads': 0, 'mist_quads': 0, 'mist_texture': 'cyberpunk-rain-dance-mist-v1', 'max_queries': 1345, 'queries': 100, 'max_spray_quads': 648, 'max_contact_quads': 2430, 'spray_quads': 1, 'total_contact_quads': 4,
                'impact_quads': 3, 'new_impacts': 2, 'resolved': {'visual': {'impact_lifetime': .55, 'spray_opacity': .2, 'mist_opacity': .4, 'glow_opacity': .1}},
                'contacts': [
                    {'id': 7, 'age': .12, 'water': 0, 'point': [0, 0, 1], 'normal': [0, 1, 0]},
                    {'id': 8, 'age': .15, 'water': 1, 'point': [1, 0, 1], 'normal': [0, 1, 0]}]}

    def test_solid_water_and_dry(self):
        check_contacts(self.sample())
        sample = self.sample()
        for key in ('impacts', 'solid_impacts', 'water_impacts', 'impact_quads', 'new_impacts', 'spray_quads', 'total_contact_quads'):
            sample[key] = 0
        sample['contacts'] = []
        check_contacts(sample)

    def test_spray_only_contact_tail(self):
        sample = self.sample()
        sample.update(impact_quads=0, spray_quads=2, total_contact_quads=2)
        check_contacts(sample)
        sample['resolved']['visual']['spray_opacity'] = 0
        with self.assertRaises(AssertionError): check_contacts(sample)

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
                             ('new_impacts', 82), ('impact_quads', 163), ('water_impacts', 0),
                             ('mist_quads', 785), ('glow_quads', 82), ('queries', 1346), ('spray_quads', 649), ('spray_quads', -1), ('total_contact_quads', 3), ('max_contact_quads', 244)):
            sample = self.sample();sample[field] = value
            with self.assertRaises(AssertionError): check_contacts(sample)


if __name__ == '__main__': unittest.main()
