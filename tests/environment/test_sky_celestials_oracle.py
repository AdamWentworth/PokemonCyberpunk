"""Negative controls for celestial pixel evidence, without private assets/GPU."""
import sys
import unittest
from pathlib import Path
from PIL import Image, ImageDraw

sys.path.insert(0,str(Path(__file__).resolve().parents[2]/"tools"))
from verify_sky_celestials import disk_evidence, star_evidence
from verify_sky_moonlight import check_moonlight


class CelestialOracle(unittest.TestCase):
    def test_moonlight_direction(self):
        check_moonlight([45,60,90],[40,50,75])
        for front,back in (([45,60,90],[45,60,90]),([40,50,75],[45,60,90])):
            with self.assertRaises(AssertionError):
                check_moonlight(front,back)

    def test_disk_projection_and_detail(self):
        image = Image.new("RGB",(100,100),(10,15,25))
        draw = ImageDraw.Draw(image)
        draw.ellipse((44,44,56,56),fill=(170,185,200))
        draw.ellipse((46,46,49,49),fill=(95,110,130))
        disk_evidence(image,(50,50),6,"moon")
        with self.assertRaises(AssertionError):
            disk_evidence(image,(25,25),6,"moon")
        with self.assertRaises(AssertionError):
            disk_evidence(Image.new("RGB",(100,100),(180,180,180)),(50,50),6,"moon")
        draw.ellipse((44,44,56,56),fill=(170,185,200))
        with self.assertRaises(AssertionError):
            disk_evidence(image,(50,50),6,"moon")

    def test_stars_sparse_and_visible(self):
        image=Image.new("RGB",(100,100),(10,15,25))
        for y in range(10,90,20):
            for x in range(10,90,20):
                image.putpixel((x,y),(100,120,140))
        star_evidence(image)
        with self.assertRaises(AssertionError):
            star_evidence(Image.new("RGB",(100,100),(10,15,25)))
        for y in range(0,100,3):
            for x in range(0,100,3):
                image.putpixel((x,y),(255,255,255))
        with self.assertRaises(AssertionError):
            star_evidence(image)


if __name__ == "__main__":
    unittest.main()
