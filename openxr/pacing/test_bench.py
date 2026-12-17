"""Offline integrity checks for GoPace captures."""

import json
from pathlib import Path
import tempfile
import unittest

import bench


class Capture(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.folder = Path(temp.name)
        self.rows = []
        for i in range(16):
            self.rows.append(
                f"n={61+60*i} ns={10**9*(100+i)} hz=60.00 stale=0.00 early=0.00 "
                "tears=0.00 throttled=0 us=" + ",".join(["16667", "16667", "16666"] * 20)
            )
        self.panel = [dict(n=721, hz=60, battery_c=31.5)]

    def analyze(self):
        (self.folder / "frames.log").write_text("\n".join(self.rows))
        (self.folder / "monitor.json").write_text(json.dumps(self.panel))
        return bench.analyze(self.folder, 60, 4)

    def test_window_and_long_interval(self):
        self.rows[8] = self.rows[8].replace("16667,16667", "30000,3334", 1)
        self.rows[13] = self.rows[13].replace("16667,16667", "26000,7334", 1)
        result = self.analyze()
        self.assertEqual(result["frames"], 240)
        self.assertEqual(result["fps"], 60)
        self.assertEqual(result["max_ms"], 26)
        self.assertEqual(result["p99_ms"], 16.667)
        self.assertEqual(result["over_1_5_periods"], 1)

    def test_incomplete(self):
        del self.rows[-2:]
        with self.assertRaisesRegex(ValueError, "Incomplete"):
            self.analyze()

    def test_gap(self):
        del self.rows[11]
        with self.assertRaisesRegex(ValueError, "Missing"):
            self.analyze()

    def test_truncated(self):
        self.rows[11] = self.rows[11].rsplit(",", 1)[0]
        with self.assertRaisesRegex(ValueError, "interval"):
            self.analyze()

    def test_timestamps(self):
        self.rows[12] = self.rows[12].replace("112000000000", "112100000000")
        with self.assertRaisesRegex(ValueError, "monotonic"):
            self.analyze()

    def test_vrapi(self):
        self.rows[12] = self.rows[12].replace("hz=60", "hz=72")
        with self.assertRaisesRegex(ValueError, "Display"):
            self.analyze()

    def test_panel(self):
        for panel in ([], [dict(n=721, hz=72)]):
            self.panel = panel
            with self.assertRaisesRegex(ValueError, "Panel"):
                self.analyze()

    def test_wrong_binding_or_reused_texture(self):
        proof = [
            "request=60 result=0",
            "First stereo SubmitFrame2 accepted",
            "client Marlin + shared EGL images",
            "Vulkan 1.1.87 Adreno",
            *(["Vulkan swapchain 1024x1024 x3 shared"] * 2),
        ]
        proof.extend(
            f"eye={i} texture=1024x1024 rect=(0.0000 0.0000 1.0000 1.0000)" for i in range(2)
        )
        proof.extend(f"Marlin bound VrApi texture={i} immutable=1 GL=0" for i in range(1, 7))
        bench.verify_binding(proof, bench.CLIENTS["pixel"], 60)
        with self.assertRaises(ValueError):
            bench.verify_binding(proof, bench.CLIENTS["stock"], 60)
        proof[-1] = proof[-2]
        with self.assertRaisesRegex(ValueError, "distinct"):
            bench.verify_binding(proof, bench.CLIENTS["pixel"], 60)


if __name__ == "__main__":
    unittest.main()
