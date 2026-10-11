import sys
import unittest
from pathlib import Path
from PIL import Image
sys.path.insert(0,str(Path(__file__).resolve().parents[2]/"tools"))
from verify_directional_shadows import ray_box, check_probes

class ShadowOracle(unittest.TestCase):
    def test_ray_geometry(self):
        self.assertTrue(ray_box((0,0,2),(0,1,1)))
        self.assertFalse(ray_box((-3,0,2),(0,1,1)))
        self.assertFalse(ray_box((0,0,2),(0,1,-1)))

    def test_identical_images_fail(self):
        state={"environment":{"sun_radiance":[1,1,1],"moon_radiance":[0,0,0],
            "sun_direction":[0,.9,.42]},"state":{"player":[0,.905,4],"camera":{"position":[0,5.307,-1.777],"pitch":.6,"yaw":3.141592653589793}}}
        image=Image.new("RGB",(832,468),(120,120,120))
        with self.assertRaisesRegex(AssertionError,"box cast no ground shadow"):
            check_probes(state,image,image)

if __name__=="__main__": unittest.main()
