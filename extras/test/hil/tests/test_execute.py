import json
import os
from pathlib import Path
import stat
import sys
import tempfile
import time
import types
import unittest
from unittest.mock import patch

HIL_DIR = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(HIL_DIR / "python"))

import hackrf


FAKE_RUNNER = r'''#!/usr/bin/env python3
import json, os, sys, time
args = sys.argv[1:]
def value(name):
    return args[args.index(name) + 1]
ready = value("--ready-file")
go = value("--go-file")
open(ready, "w").close()
while not os.path.exists(go):
    time.sleep(0.005)
result = {"operation_state": 0, "received_hex": value("--payload-hex")}
print(json.dumps(result))
'''


class TestExecuteCase(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        root = Path(self.temp.name)
        self.runner = root / "fake-runner"
        self.runner.write_text(FAKE_RUNNER)
        self.runner.chmod(self.runner.stat().st_mode | stat.S_IXUSR)
        self.case = {
            "module": "LR1120",
            "board": {"irq": 16, "rst": 18, "gpio": 20},
            "modem": {
                "modem": "lora", "bandwidth_hz": 125000,
                "spreading_factor": 7, "coding_rate": 5,
                "sync_word": 18, "preamble_length": 8, "crc": False,
            },
            "frequency_hz": 434000000,
            "power_dbm": 0,
            "operation": "tx_blocking",
            "payload_hex": "0102",
            "timeout_ms": 1000,
            "rf": {
                "sample_rate_hz": 2000000,
                "ready_timeout_ms": 2000,
                "runner_timeout_ms": 2000,
                "go_timeout_ms": 2000,
                "start_delay_ms": 0,
                "post_capture_ms": 0,
            },
        }
        self.waveforms = types.ModuleType("waveforms")
        self.waveforms.make_waveform = lambda case, payload, rate, path: Path(path).write_bytes(b"iq")
        self.waveforms.analyze_capture = lambda path, case, rate: {
            "ok": True, "payload_decoded": True, "payload_hex": case["payload_hex"],
            "payload": bytes.fromhex(case["payload_hex"]),
        }

    def tearDown(self):
        self.temp.cleanup()

    def test_ready_go_and_tx_analysis(self):
        def fake_start_rx(case, path):
            path.write_bytes(b"\\x00\\x00")
            return None
        with patch.dict(sys.modules, {"waveforms": self.waveforms}), \
             patch.object(hackrf, "start_rx", side_effect=fake_start_rx), \
             patch.object(hackrf, "stop_process", return_value={"returncode": 0}):
            result = hackrf.execute_case(self.case, self.runner, Path(self.temp.name) / "work")
        self.assertEqual(result["operation_state"], 0)
        self.assertTrue(result["rf_analysis"]["payload_decoded"])
        self.assertEqual(result["rf_analysis"]["payload"], bytes.fromhex("0102"))

    def test_tx_analysis_rejects_wrong_payload(self):
        self.waveforms.analyze_capture = lambda path, case, rate: {
            "ok": True, "payload_decoded": True, "payload_hex": "ff", "errors": [],
        }

        def fake_start_rx(case, path):
            path.write_bytes(b"\\x00\\x00")
            return None

        with patch.dict(sys.modules, {"waveforms": self.waveforms}), \
                patch.object(hackrf, "start_rx", side_effect=fake_start_rx), \
                patch.object(hackrf, "stop_process", return_value={"returncode": 0}):
            result = hackrf.execute_case(self.case, self.runner, Path(self.temp.name) / "work-wrong")
        self.assertFalse(result["rf_analysis"]["ok"])

    def test_tx_analysis_timeout_returns_partial_result(self):
        self.case["rf"]["analysis_timeout_ms"] = 50

        def hanging_analysis(path, case, rate):
            time.sleep(30)
            return {"ok": True}

        self.waveforms.analyze_capture = hanging_analysis

        def fake_start_rx(case, path):
            path.write_bytes(b"\\x00\\x00")
            return None

        start = time.monotonic()
        with patch.dict(sys.modules, {"waveforms": self.waveforms}), \
                patch.object(hackrf, "start_rx", side_effect=fake_start_rx), \
                patch.object(hackrf, "stop_process", return_value={"returncode": 0}):
            result = hackrf.execute_case(self.case, self.runner, Path(self.temp.name) / "work-timeout")
        self.assertLess(time.monotonic() - start, 5)
        self.assertEqual(result["operation_state"], 0)
        self.assertFalse(result["rf_analysis"]["ok"])
        self.assertIn("timed out after 50 ms", result["rf_analysis"]["error"])
        self.assertFalse((Path(self.temp.name) / "work-timeout" / "capture.iq").exists())

    def test_rx_reference_and_payload(self):
        self.case["operation"] = "rx_blocking"
        with patch.dict(sys.modules, {"waveforms": self.waveforms}), \
             patch.object(hackrf, "start_tx", return_value=None), \
             patch.object(hackrf, "stop_process", return_value={"returncode": 0}):
            result = hackrf.execute_case(self.case, self.runner, Path(self.temp.name) / "work-rx")
        self.assertEqual(result["operation_state"], 0)
        self.assertEqual(result["received_hex"], "0102")
        self.assertTrue(result["rf_analysis"]["ok"])
        self.assertNotIn("waveform", result["rf_analysis"])
        self.assertFalse((Path(self.temp.name) / "work-rx" / "reference.iq").exists())

    def test_capture_iq_is_removed_by_default(self):
        def fake_start_rx(case, path):
            path.write_bytes(b"iq")
            return None

        workdir = Path(self.temp.name) / "work-temporary-capture"
        with patch.dict(sys.modules, {"waveforms": self.waveforms}), \
                patch.object(hackrf, "start_rx", side_effect=fake_start_rx), \
                patch.object(hackrf, "stop_process", return_value={"returncode": 0}):
            result = hackrf.execute_case(self.case, self.runner, workdir)
        self.assertEqual(result["operation_state"], 0)
        self.assertFalse((workdir / "capture.iq").exists())

    def test_reference_iq_can_be_retained(self):
        self.case["operation"] = "rx_blocking"
        self.case["rf"]["store_iq"] = True
        workdir = Path(self.temp.name) / "work-retained-reference"
        with patch.dict(sys.modules, {"waveforms": self.waveforms}), \
                patch.object(hackrf, "start_tx", return_value=None), \
                patch.object(hackrf, "stop_process", return_value={"returncode": 0}):
            result = hackrf.execute_case(self.case, self.runner, workdir)
        self.assertEqual(result["operation_state"], 0)
        self.assertTrue((workdir / "reference.iq").exists())
        self.assertEqual(result["rf_analysis"]["waveform"], str(workdir / "reference.iq"))


if __name__ == "__main__":
    unittest.main()
