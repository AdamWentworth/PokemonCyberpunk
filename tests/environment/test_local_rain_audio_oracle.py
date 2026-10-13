import sys
import unittest
from copy import deepcopy
from pathlib import Path
sys.path.insert(0,str(Path(__file__).resolve().parents[2]/'tools'))
from verify_local_rain_audio import check_local


class LocalRainOracle(unittest.TestCase):
    def sample(self):
        sources=[{'id':i+1 if i<3 else 0,'kind':'roof' if i<2 else 'drip',
                  'position':[0,3 if i<2 else .1,0],'gain':.1 if i<3 else 0} for i in range(4)]
        return {'rain_intensity':1,'rain_resolved':{'audio':{'roof_gain':.1,'drip_gain':.1}},
                'weather_audio':{'voices':11,'bed_voices':7,'local_voices':4,'max_voices':11,
                    'local_enabled':True,'peak':.1,'sample_frames':800,'local_sources':sources,
                    'local_exposure':1,'listener_position':[0,0,0],'listener_right':[1,0,0]}}

    def test_valid(self):
        check_local(self.sample())

    def test_missing_or_unbounded_owner(self):
        for key,value in [('voices',10),('bed_voices',10),('local_voices',5),('max_voices',10),('local_enabled',False)]:
            row=self.sample();row['weather_audio'][key]=value
            with self.assertRaises(AssertionError): check_local(row)

    def test_bad_listener_or_gain(self):
        for key,value in [('listener_right',[0,0,0]),('listener_position',[float('nan'),0,0]),('local_exposure',2)]:
            row=self.sample();row['weather_audio'][key]=value
            with self.assertRaises(AssertionError): check_local(row)
        row=self.sample();row['weather_audio']['local_sources'][0]['gain']=.3
        with self.assertRaises(AssertionError): check_local(row)

    def test_missing_or_unsupported_source(self):
        for slot,key,value in [(0,'id',0),(1,'id',1),(3,'id',4),(0,'position',[0,0,0]),(2,'position',[0,3,0])]:
            row=deepcopy(self.sample());row['weather_audio']['local_sources'][slot][key]=value
            with self.assertRaises(AssertionError): check_local(row)


if __name__=='__main__': unittest.main()
