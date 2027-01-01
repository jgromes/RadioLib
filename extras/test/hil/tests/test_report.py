import json
from pathlib import Path
import sys
import tempfile
import unittest

HIL_DIR = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(HIL_DIR / "python"))

from report import write_reports


class TestReport(unittest.TestCase):
    def test_html_and_json_are_written(self):
        cases = [{
            "id": "case-1",
            "status": "passed",
            "operation_state": 0,
            "operation": "tx_blocking",
            "rf_analysis": {"ok": True, "payload_decoded": True},
            "dut": {
                "rf": {"sample_rate_hz": 2000000, "power_dbm": 10},
                "modem": {"modem": "lora", "bandwidth_hz": 125000, "spreading_factor": 7},
            },
        }]
        with tempfile.TemporaryDirectory() as directory:
            output = Path(directory)
            write_reports(output, cases, {"module": "LR1120", "generated_utc": "now"},
                          {"available": False, "error": "not installed"})
            self.assertTrue((output / "report.html").exists())
            document = json.loads((output / "report.json").read_text())
            self.assertEqual(document["coverage"]["test_cases"]["passed"], 1)
            self.assertEqual(document["coverage"]["by_operation"]["tx_blocking"]["passed"], 1)
            self.assertEqual(document["cases"][0]["id"], "case-1")
            self.assertEqual(document["cases"][0]["dut"], cases[0]["dut"])
            html = (output / "report.html").read_text()
            self.assertIn("DUT settings", html)
            self.assertIn("spreading_factor", html)
            self.assertIn("125000", html)

    def test_html_case_filters(self):
        cases = [
            {"id": "one", "status": "passed", "operation_state": 0,
             "operation": "tx_blocking", "error": ""},
            {"id": "two", "status": "failed", "operation_state": -6,
             "operation": "rx_blocking", "error": "bad <packet>"},
        ]
        with tempfile.TemporaryDirectory() as directory:
            output = Path(directory)
            write_reports(output, cases, {"module": "LR1120"}, {})
            html = (output / "report.html").read_text()
            self.assertIn('id="filter-status"', html)
            self.assertIn('id="filter-state"', html)
            self.assertIn('id="filter-error"', html)
            self.assertIn('<option value="failed">failed</option>', html)
            self.assertIn('<option value="-6">-6</option>', html)
            self.assertIn("data-status='failed'", html)
            self.assertIn("data-state='-6'", html)
            self.assertIn("data-error='bad &lt;packet&gt;'", html)
            self.assertIn("filterCases", html)
            self.assertIn("Clear filters", html)


if __name__ == "__main__":
    unittest.main()
