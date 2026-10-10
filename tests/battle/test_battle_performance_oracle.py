"""A dropped record invalidates timing evidence before gameplay state is read."""
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0,str(Path(__file__).resolve().parents[2]/"tools"))
from verify_battle_performance import verify


class PerformanceOracle(unittest.TestCase):
    def test_rejects_overflow(self):
        with tempfile.TemporaryDirectory() as directory:
            root=Path(directory)
            (root/"16x9-resolving-vulkan-editor.log").write_text(
                '[BattlePerformance] {"stage":"trace-overflow","tick":-1,"actor":-1,"ms":0,"dropped_records":1}\n')
            with self.assertRaisesRegex(AssertionError,"incomplete timing trace"):
                verify(root,reentry=True)


if __name__ == "__main__":
    unittest.main()
