"""Negative controls for the background-independent message-panel oracle."""
import math
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from battle_message_visual import check_message_panel


def fixture(width, height, opacity=.5, feather=True, shift=0, body=True):
    scale = min(1, height / 480, width / 640)
    background = bytearray(width * height * 3)
    rendered = bytearray(len(background))
    # Deliberately discontinuous bright particles/terrain, including the old
    # check's failure case: darker scenery under the feather than under text.
    for x in range(width):
        color = (240, 225, 255) if x % 11 < 5 else (72, 41, 92)
        edge = next((i for i in range(math.ceil(30 * scale))
                     if math.floor(53 * scale - i - 1 + .5) + shift == x), None)
        alpha = 0 if edge is None else opacity
        if body and round(53 * scale) + shift <= x < round(180 * scale) + shift:
            alpha = opacity
        if edge is not None and feather:
            alpha *= max(0, min(1, (30 * scale - edge - .5) / (15 * scale)))
        for y in range(height):
            offset = (y * width + x) * 3
            background[offset:offset+3] = bytes(color)
            rendered[offset:offset+3] = bytes(round(c * (1-alpha)) for c in color)
    return rendered, background


class MessageOracleTests(unittest.TestCase):
    def test_correct_panel_over_varying_scene(self):
        for w, h in ((832, 468), (840, 360)):
            actual, background = fixture(w, h)
            for lines in (1, 2, 3):
                check_message_panel(actual, background, w, h, lines)

    def test_rejects_missing_solid_wrong_opacity_and_shifted_panel(self):
        for w, h in ((832, 468), (840, 360)):
            for mutation in ({"opacity": 0}, {"feather": False},
                             {"opacity": .35}, {"shift": 3}, {"body": False}):
                with self.subTest(size=(w, h), mutation=mutation):
                    actual, background = fixture(w, h, **mutation)
                    with self.assertRaises(AssertionError):
                        check_message_panel(actual, background, w, h, 2)

    def test_rejects_uninformative_background(self):
        black = bytes(832 * 468 * 3)
        with self.assertRaises(AssertionError):
            check_message_panel(black, black, 832, 468, 2)


if __name__ == "__main__":
    unittest.main()
