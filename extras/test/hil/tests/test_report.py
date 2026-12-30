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


if __name__ == "__main__":
    unittest.main()
