from pathlib import Path
import sys
import unittest

HIL_DIR = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(HIL_DIR / "python"))

import hil


class TestResultStatus(unittest.TestCase):
    def setUp(self):
        self.case = {
            "operation": "tx_blocking",
            "payload_hex": "0102",
        }

    def test_tx_requires_payload_decode(self):
        result = {"operation_state": 0, "rf_analysis": {
            "ok": True, "payload_decoded": True, "payload_hex": "0102"
        }}
        self.assertEqual(hil._runner_result_status(self.case, result), "passed")
        result["rf_analysis"] = {"ok": True, "detected": True}
        self.assertEqual(hil._runner_result_status(self.case, result), "partial")

    def test_wrong_decoded_payload_fails(self):
        result = {"operation_state": 0, "rf_analysis": {
            "ok": True, "payload_decoded": True, "payload_hex": "ffff"
        }}
        self.assertEqual(hil._runner_result_status(self.case, result), "failed")

    def test_rx_requires_expected_payload(self):
        self.case["operation"] = "rx_blocking"
        result = {"operation_state": 0, "received_hex": "0102",
                  "rf_analysis": {"ok": True}}
        self.assertEqual(hil._runner_result_status(self.case, result), "passed")
        result["received_hex"] = "ffff"
        self.assertEqual(hil._runner_result_status(self.case, result), "failed")

    def test_radio_error_fails(self):
        result = {"operation_state": -6, "rf_analysis": {"ok": True}}
        self.assertEqual(hil._runner_result_status(self.case, result), "failed")

    def test_hackrf_error_fails(self):
        result = {
            "operation_state": 0,
            "hackrf": {"returncode": 1},
            "rf_analysis": {"ok": True, "payload_decoded": True, "payload_hex": "0102"},
        }
        self.assertEqual(hil._runner_result_status(self.case, result), "failed")

    def test_cleanup_error_fails(self):
        result = {
            "operation_state": 0,
            "cleanup_status": -1,
            "error": "cleanup failed",
            "rf_analysis": {"ok": True, "payload_decoded": True, "payload_hex": "0102"},
        }
        self.assertEqual(hil._runner_result_status(self.case, result), "failed")


if __name__ == "__main__":
    unittest.main()
