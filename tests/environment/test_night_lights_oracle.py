import sys
import unittest
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parents[2]/"tools"))
from verify_night_lights import check_packet, check_probes, check_native_local


class NightLightOracle(unittest.TestCase):
    def test_body_must_respond_even_when_surrounding_terrain_changes(self):
        day = bytes([50, 50, 50]*30 + [180, 180, 180]*30)
        off = bytes([10, 10, 10]*60)
        on = bytes([20, 20, 20]*60)
        check_native_local(day, on, off, "Umbreon")
        floor_only = bytes([10, 10, 10]*30 + [100, 100, 100]*30)
        with self.assertRaises(AssertionError):
            check_native_local(day, floor_only, off, "Umbreon")

    def test_color_and_finite_range(self):
        check_probes([40, 20, 5], [2, 15, 35], [0, 0, 0])
        for bad in (([0, 0, 0], [2, 15, 35], [0, 0, 0]),
                    ([5, 20, 40], [2, 15, 35], [0, 0, 0]),
                    ([40, 20, 5], [35, 15, 2], [0, 0, 0]),
                    ([40, 20, 5], [2, 15, 35], [8, 8, 8])):
            with self.assertRaises(AssertionError):
                check_probes(*bad)

    def test_packet_requires_world_positions_and_unused_reset(self):
        packet = [[-1, 3.8, -1.8, 11], [22, 11, 4, 0], [-8, 4.2, 2.5, 10],
                  [16, 8, 3, 0], [6.5, 3.3, -4, 9], [2, 10, 15, 0], [0]*4, [0]*4]
        check_packet(packet)
        for index in (0, 1, 6, 7):
            bad = [v[:] for v in packet]
            bad[index][0] += 1
            with self.assertRaises(AssertionError):
                check_packet(bad)


if __name__ == "__main__":
    unittest.main()
