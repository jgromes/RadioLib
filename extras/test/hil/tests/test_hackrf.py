from pathlib import Path
import subprocess
import sys
import unittest
from unittest.mock import patch

HIL_DIR = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(HIL_DIR / "python"))

import hackrf


class TestHackRFCommands(unittest.TestCase):
    def setUp(self):
        self.case = {
            "frequency_hz": 434000000,
            "rf": {
                "sample_rate_hz": 2000000,
                "rx_gain_db": 20,
                "rx_lna_gain_db": 16,
                "tx_gain_db": 30,
                "capture_seconds": 1,
            },
        }

    @patch("hackrf.hackrf_tool", return_value="/usr/bin/hackrf_transfer")
    def test_rx_uses_receive_gain_options(self, _tool):
        with patch("hackrf.subprocess.Popen") as popen:
            hackrf.start_rx(self.case, Path("capture.iq"))
        cmd = popen.call_args.args[0]
        self.assertIn("-g", cmd)
        self.assertIn("-l", cmd)
        self.assertNotIn("-x", cmd)
        self.assertIn("-n", cmd)

    @patch("hackrf.hackrf_tool", return_value="/usr/bin/hackrf_transfer")
    def test_tx_uses_transmit_gain_option(self, _tool):
        with patch("hackrf.subprocess.Popen") as popen:
            hackrf.start_tx(self.case, Path("reference.iq"))
        cmd = popen.call_args.args[0]
        self.assertIn("-x", cmd)
        self.assertNotIn("-g", cmd)
        self.assertNotIn("-n", cmd)

    def test_runner_command_includes_modem_modes_and_rf_profile(self):
        case = {
            "module": "LR1120",
            "board": {
                "irq": 16, "rst": 18, "gpio": 20,
                "spi_channel": 1,
                "rf_switch": "gnice_lr1120",
            },
            "modem": {
                "modem": "lora", "bandwidth_hz": 125000, "spreading_factor": 7,
                "coding_rate": 5, "sync_word": 18, "preamble_length": 8,
                "header_mode": "implicit", "packet_length": 2,
                "crc": {"len": 2, "init": 65535, "poly": 32773, "invert": False},
            },
            "frequency_hz": 434000000, "power_dbm": 10, "operation": "tx_blocking",
            "payload_hex": "0102", "timeout_ms": 1000,
            "rf": {"go_timeout_ms": 1000},
        }
        command = hackrf.runner_command(case, Path("runner"), Path("ready"), Path("go"))
        self.assertEqual(command[command.index("--header-mode") + 1], "implicit")
        self.assertEqual(command[command.index("--packet-length") + 1], "2")
        self.assertEqual(command[command.index("--operation") + 1], "tx_blocking")
        self.assertEqual(command[command.index("--spi-channel") + 1], "1")
        self.assertEqual(command[command.index("--crc-len") + 1], "2")
        self.assertEqual(command[command.index("--crc-init") + 1], "65535")
        self.assertEqual(command[command.index("--crc-poly") + 1], "32773")
        self.assertEqual(command[command.index("--crc-invert") + 1], "0")
        self.assertEqual(command[command.index("--rf-switch") + 1], "gnice_lr1120")
        self.assertNotIn("--rf-switch-pins", command)
        self.assertNotIn("--rf-switch-mode", command)
        self.assertNotIn("--spi-device", command)
        self.assertNotIn("--gpio-device", command)
        self.assertNotIn("--api", command)
        self.assertNotIn("--direction", command)

        legacy_case = dict(case)
        legacy_case.pop("operation")
        legacy_case.update({"api": "blocking", "direction": "tx"})
        with self.assertRaises(ValueError):
            hackrf.runner_command(legacy_case, Path("runner"), Path("ready"), Path("go"))

        missing_operation = dict(case)
        missing_operation.pop("operation")
        with self.assertRaises(ValueError):
            hackrf.runner_command(missing_operation, Path("runner"), Path("ready"), Path("go"))

    def test_stream_ready_preserves_diagnostics(self):
        proc = subprocess.Popen(
            [sys.executable, "-c",
             "import sys,time; print('call hackrf_set_freq', file=sys.stderr, flush=True); "
             "print('Stop with Ctrl-C', file=sys.stderr, flush=True); time.sleep(30)"],
            stdout=subprocess.DEVNULL,
            stderr=subprocess.PIPE,
            text=True,
        )
        try:
            hackrf.wait_for_stream_ready(proc, 2)
            self.assertIsNone(proc.poll())
        finally:
            diagnostics = hackrf.stop_process(proc, 2)
        self.assertIn("call hackrf_set_freq", diagnostics["stderr"])
        self.assertIn("Stop with Ctrl-C", diagnostics["stderr"])

    def test_stream_ready_rejects_early_exit(self):
        proc = subprocess.Popen(
            [sys.executable, "-c", "import sys; print('early exit', file=sys.stderr, flush=True)"],
            stdout=subprocess.DEVNULL,
            stderr=subprocess.PIPE,
            text=True,
        )
        with self.assertRaises(hackrf.HackRFError):
            hackrf.wait_for_stream_ready(proc, 2)
        hackrf.stop_process(proc, 2)


if __name__ == "__main__":
    unittest.main()
