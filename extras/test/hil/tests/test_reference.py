import json
from pathlib import Path
import sys
import tempfile
import unittest

HIL_DIR = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(HIL_DIR / "python"))

import waveforms


class TestReferenceWaveforms(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        config = json.loads((HIL_DIR / "config" / "lr1120_gnice_rev_e.json").read_text())
        cls.modems = [
            {
                key: value[0] if isinstance(value, list) else value
                for key, value in modem.items()
            }
            for modem in config["tests"]["modems"]
        ]

    def check_loopback(self, modem):
        case = dict(modem)
        case.update({"leading_silence_ms": 1, "trailing_silence_ms": 1, "amplitude": 0.5})
        payload = b"HIL"
        with tempfile.TemporaryDirectory(dir="/tmp/opencode") as directory:
            path = str(Path(directory) / "reference.iq")
            metadata = waveforms.make_waveform(case, payload, 2000000, path)
            self.assertGreater(metadata["samples"], 0)
            self.assertEqual(Path(path).stat().st_size % 2, 0)
            result = waveforms.analyze_capture(path, case, 2000000)
        self.assertTrue(result["detected"])
        self.assertTrue(result["payload_decoded"], result.get("errors"))
        self.assertEqual(result["payload_hex"], payload.hex())
        self.assertFalse(result.get("errors"))

    def test_lora_loopback(self):
        self.check_loopback(next(m for m in self.modems if m["modem"] == "lora"))

    def test_gfsk_loopback(self):
        self.check_loopback(next(m for m in self.modems if m["modem"] == "gfsk"))

    def test_unknown_modem_is_rejected(self):
        with tempfile.TemporaryDirectory(dir="/tmp/opencode") as directory:
            with self.assertRaises(ValueError):
                waveforms.make_waveform({"modem": "unknown"}, b"x", 2000000,
                                        str(Path(directory) / "x.iq"))


if __name__ == "__main__":
    unittest.main()
