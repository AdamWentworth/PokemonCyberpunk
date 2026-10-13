import sys
import unittest
import math
import random
import tempfile
import wave
from array import array
from copy import deepcopy
from pathlib import Path
sys.path.insert(0,str(Path(__file__).resolve().parents[2]/'tools'))
from verify_wet_weather import audio_capture, check_surfaces, visibility


class WetOracle(unittest.TestCase):
    def sample(self):
        return {'environment':{'uniforms':[[0]*4]*19,'surface_wetness':.99,'puddle_amount':.5},
            'surfaces':{'enabled':True,'puddles_enabled':True,'puddles':7,'rejected_puddles':1,
                        'shelters':2,'visible_amount':.5},
            'weather_audio':{'active':True,'voices':11,'max_voices':11,'bed_voices':7,'local_voices':4,'sample_frames':96000,'peak':.1}}

    def test_valid_controls(self):
        check_surfaces(self.sample())
        dry=self.sample();dry['environment'].update(surface_wetness=0,puddle_amount=0)
        dry['surfaces']['visible_amount']=0;check_surfaces(dry,dry=True)
        off=self.sample();off['surfaces'].update(enabled=False,visible_amount=0);check_surfaces(off,'off')

    def test_missing_or_invalid_wetness(self):
        for key,value in (('surface_wetness',0),('surface_wetness',float('nan')),('puddle_amount',2)):
            state=self.sample();state['environment'][key]=value
            with self.assertRaises(AssertionError): check_surfaces(state)

    def test_missing_cover_and_pockets(self):
        for key,value in (('shelters',0),('shelters',1),('shelters',5),('puddles',0),('puddles',9),('visible_amount',0)):
            state=deepcopy(self.sample());state['surfaces'][key]=value
            with self.assertRaises(AssertionError): check_surfaces(state)

    def test_actor_opt_in_and_audio_reset(self):
        state=deepcopy(self.sample());state['environment']['uniforms'][12][0]=1
        with self.assertRaises(AssertionError): check_surfaces(state)
        for key,value in (('voices',1),('bed_voices',10),('local_voices',5),('max_voices',10),('sample_frames',0),('peak',1)):
            state=self.sample();state['weather_audio'][key]=value
            with self.assertRaises(AssertionError): check_surfaces(state)

    def test_missing_pixels(self):
        image=bytes([50,50,50])*100
        for water in (False,True):
            with self.assertRaises(AssertionError): visibility(image,image,water)

    def audio_fixture(self, path, values):
        cycle=array('h',(round(value*32767) for value in values for _ in range(2)))
        with wave.open(str(path),'wb') as wav:
            wav.setparams((2,2,48000,0,'NONE','not compressed'))
            wav.writeframes(cycle.tobytes()*(48000*21//len(values)))

    def test_quiet_audio_and_loudness_rejection(self):
        with tempfile.TemporaryDirectory() as folder:
            path=Path(folder)/'weather.wav'
            for amplitude in (.012,.15,0):
                self.audio_fixture(path,[amplitude*math.sin(i*math.tau/480) for i in range(480)])
                if amplitude==.012: audio_capture(path)
                else:
                    with self.assertRaises(AssertionError): audio_capture(path)

    def test_quiet_white_noise_rejected(self):
        generator=random.Random(417)
        with tempfile.TemporaryDirectory() as folder:
            path=Path(folder)/'weather.wav'
            self.audio_fixture(path,[generator.uniform(-.015,.015) for _ in range(480)])
            with self.assertRaisesRegex(AssertionError,'hiss'): audio_capture(path)

    def test_quiet_disconnected_stereo_rejected(self):
        with tempfile.TemporaryDirectory() as folder:
            path=Path(folder)/'weather.wav'
            cycle=array('h',(round(.012*32767*math.sin(i*math.tau/period))
                             for i in range(480) for period in (480,240)))
            with wave.open(str(path),'wb') as wav:
                wav.setparams((2,2,48000,0,'NONE','not compressed'))
                wav.writeframes(cycle.tobytes()*(48000*21//480))
            with self.assertRaisesRegex(AssertionError,'incoherent stereo'): audio_capture(path)


if __name__=='__main__': unittest.main()
