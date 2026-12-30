import json
import sys
import unittest
from pathlib import Path

HIL_DIR = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(HIL_DIR / "python"))

from board import normalize_rf_switch, normalize_tcxo, rf_switch_cli  # noqa: E402


class TestBoardProfiles(unittest.TestCase):
    def test_curated_gnice_profile_is_referenced(self):
        config = json.loads((HIL_DIR / "config" / "lr1120_gnice_rev_e.json").read_text())
        self.assertEqual(config["board"]["rf_switch"], "gnice_lr1120")
        self.assertEqual(config["board"]["spi_channel"], 0)
        self.assertEqual(normalize_rf_switch(config["board"]["rf_switch"]), "gnice_lr1120")
        self.assertEqual(rf_switch_cli(config["board"]["rf_switch"]), ["--rf-switch", "gnice_lr1120"])

    def test_gpio_dio_and_list_modes_are_supported(self):
        profile = {
            "pins": ["GPIO16", "DIO7", "NC"],
            "modes": [
                {"mode": "standby", "values": [0, 1]},
                {"mode": "rx", "values": ["high", "low"]},
                ["tx", "low,high"],
            ],
        }
        normalized = normalize_rf_switch(profile)
        self.assertEqual(normalized["pins"], ["16", "DIO7", "NC"])
        self.assertEqual(normalized["modes"][0], ("standby", ["low", "high"]))
        command = rf_switch_cli(profile)
        self.assertIn("16,DIO7,NC,NC,NC", command)
        self.assertIn("standby=low,high,low,low,low", command)

    def test_nc_columns_are_forced_low_in_runner_commands(self):
        profile = {"pins": ["DIO5", "NC"], "modes": {"rx": ["high", "high"]}}
        command = rf_switch_cli(profile)
        mode = command[command.index("--rf-switch-mode") + 1]
        self.assertEqual(mode, "rx=high,low,low,low,low")

    def test_named_profiles_are_passed_to_runner(self):
        self.assertEqual(rf_switch_cli("gnice_lr1120"), ["--rf-switch", "gnice_lr1120"])
        self.assertEqual(rf_switch_cli("none"), ["--rf-switch", "none"])
        for profile in ("gnice", "GNICE_LR1120", " gnice_lr1120 ", "unknown-board"):
            with self.assertRaises(ValueError):
                rf_switch_cli(profile)

    def test_tcxo_voltage_names_are_normalized(self):
        self.assertEqual(normalize_tcxo("Voltage2V7"), "2V7")
        self.assertEqual(normalize_tcxo("none"), "none")
        with self.assertRaises(ValueError):
            normalize_tcxo("5V0")

    def test_invalid_profiles_are_rejected(self):
        with self.assertRaises(ValueError):
            normalize_rf_switch({"pins": ["NC"], "modes": {"rx": ["high"]}})
        with self.assertRaises(ValueError):
            normalize_rf_switch({"pins": ["DIO5"], "modes": {"rx": ["high", "low"]}})
        with self.assertRaises(ValueError):
            normalize_rf_switch({"pins": ["DIO9"], "modes": {"rx": ["high"]}})
        with self.assertRaises(ValueError):
            normalize_rf_switch({"pins": ["DIO5"], "modes": {}})


if __name__ == "__main__":
    unittest.main()
