import argparse
import copy
import json
from pathlib import Path
import subprocess
import sys
import unittest

HIL_DIR = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(HIL_DIR / "python"))

import hil


def args(**overrides):
    values = {
        "modem": None,
        "operation": None,
        "frequency": None,
        "power": None,
    }
    values.update(overrides)
    return argparse.Namespace(**values)


class TestCaseExpansion(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.config = json.loads((HIL_DIR / "config" / "lr1120_gnice_rev_e.json").read_text())

    @classmethod
    def minimal_config(cls):
        config = copy.deepcopy(cls.config)
        config["rf"]["frequencies_hz"] = [434000000]
        config["rf"]["powers_dbm"] = [10]
        config["tests"]["operations"] = ["rx_blocking", "rx_interrupt", "tx_blocking", "tx_interrupt"]
        for modem in config["tests"]["modems"]:
            for key, value in list(modem.items()):
                if isinstance(value, list):
                    modem[key] = value[0]
        return config

    def test_default_matrix(self):
        cases = hil.expand_cases(self.minimal_config(), "LR1120", args())
        self.assertEqual(len(cases), 8)
        self.assertEqual(
            {case["operation"] for case in cases},
            {"rx_blocking", "rx_interrupt", "tx_blocking", "tx_interrupt"},
        )
        self.assertEqual({case["modem"]["modem"] for case in cases}, {"lora", "gfsk"})

    def test_shared_rf_defaults_can_be_overridden(self):
        config = self.minimal_config()
        default_rx_gain = hil._load_rf_defaults()["rx_gain_db"]
        self.assertNotIn("rx_gain_db", config["rf"])
        config["rf"].update({"sample_rate_hz": 4000000, "capture_seconds": 2})
        cases = hil.expand_cases(config, "LR1120", args())
        self.assertEqual(len(cases), 8)
        for case in cases:
            self.assertEqual(case["rf"]["sample_rate_hz"], 4000000)
            self.assertEqual(case["rf"]["capture_seconds"], 2)
            self.assertEqual(case["rf"]["rx_gain_db"], default_rx_gain)

    def test_analysis_timeout_default_and_override(self):
        config = self.minimal_config()
        cases = hil.expand_cases(config, "LR1120", args())
        self.assertEqual(
            {case["rf"]["analysis_timeout_ms"] for case in cases},
            {hil._load_rf_defaults()["analysis_timeout_ms"]},
        )
        config["rf"]["analysis_timeout_ms"] = 1234
        cases = hil.expand_cases(config, "LR1120", args())
        self.assertEqual({case["rf"]["analysis_timeout_ms"] for case in cases}, {1234})

    def test_iq_storage_default_and_override(self):
        config = self.minimal_config()
        cases = hil.expand_cases(config, "LR1120", args())
        self.assertEqual({case["rf"]["store_iq"] for case in cases}, {False})
        config["rf"]["store_iq"] = True
        cases = hil.expand_cases(config, "LR1120", args())
        self.assertEqual({case["rf"]["store_iq"] for case in cases}, {True})

    def test_rx_does_not_expand_output_power(self):
        config = copy.deepcopy(self.minimal_config())
        config["tests"]["modems"] = config["tests"]["modems"][:1]
        config["tests"]["operations"] = ["rx_blocking", "tx_blocking"]
        config["rf"]["powers_dbm"] = [10, 20]
        cases = hil.expand_cases(config, "LR1120", args())
        rx_cases = [case for case in cases if case["operation"] == "rx_blocking"]
        tx_cases = [case for case in cases if case["operation"] == "tx_blocking"]
        self.assertEqual(len(rx_cases), 1)
        self.assertEqual(rx_cases[0]["power_dbm"], 10)
        self.assertEqual({case["power_dbm"] for case in tx_cases}, {10, 20})
        self.assertEqual(len(cases), 3)

    def test_filters(self):
        cases = hil.expand_cases(
            self.minimal_config(), "LR1120", args(modem=["lora"], operation=["rx_interrupt"])
        )
        self.assertEqual(len(cases), 1)
        self.assertEqual(cases[0]["operation"], "rx_interrupt")

    def test_frequency_and_power_override(self):
        cases = hil.expand_cases(
            self.minimal_config(), "LR1120", args(frequency=[868000000], power=[-9])
        )
        self.assertTrue(all(case["frequency_hz"] == 868000000 for case in cases))
        self.assertTrue(all(case["power_dbm"] == -9 for case in cases))

    def test_multiple_values_form_cartesian_product(self):
        config = copy.deepcopy(self.minimal_config())
        config["tests"]["modems"] = config["tests"]["modems"][:1]
        modem = config["tests"]["modems"][0]
        modem["spreading_factor"] = [7, 8]
        modem["bandwidth_hz"] = [125000, 250000]
        config["rf"]["frequencies_hz"] = [434000000, 868000000]

        cases = hil.expand_cases(config, "LR1120", args())
        actual = {
            (
                case["frequency_hz"], case["power_dbm"],
                case["modem"]["spreading_factor"], case["modem"]["bandwidth_hz"],
                case["operation"],
            )
            for case in cases
        }
        expected = {
            (frequency, 10, sf, bandwidth, operation)
            for frequency in [434000000, 868000000]
            for sf in [7, 8]
            for bandwidth in [125000, 250000]
            for operation in ["rx_blocking", "rx_interrupt", "tx_blocking", "tx_interrupt"]
        }
        self.assertEqual(actual, expected)
        self.assertEqual(len(cases), len(expected))
        self.assertEqual(len({case["id"] for case in cases}), len(cases))
        self.assertTrue(all(isinstance(case["modem"]["spreading_factor"], int) for case in cases))

    def test_multiple_values_for_rf_test_and_board_entries(self):
        config = copy.deepcopy(self.minimal_config())
        config["tests"]["modems"] = config["tests"]["modems"][:1]
        modem = config["tests"]["modems"][0]
        modem["coding_rate"] = [5, 6]
        modem["crc"] = [False, True]
        config["rf"]["sample_rate_hz"] = [2000000, 4000000]
        config["tests"]["payload_hex"] = ["0102", "0304"]
        config["board"]["irq"] = [16, 17]
        config["tests"]["operations"] = ["tx_blocking"]

        cases = hil.expand_cases(config, "LR1120", args())
        self.assertEqual(len(cases), 32)
        self.assertEqual(len({case["id"] for case in cases}), 32)
        self.assertEqual(
            {
                (
                    case["modem"]["coding_rate"], case["modem"]["crc"],
                    case["rf"]["sample_rate_hz"], case["payload_hex"], case["board"]["irq"],
                )
                for case in cases
            },
            {
                (coding_rate, crc, sample_rate, payload, irq)
                for coding_rate in [5, 6]
                for crc in [False, True]
                for sample_rate in [2000000, 4000000]
                for payload in ["0102", "0304"]
                for irq in [16, 17]
            },
        )
        self.assertTrue(all(not isinstance(case["rf"]["sample_rate_hz"], list) for case in cases))

    def test_modem_frequency_and_power_overrides_are_expanded(self):
        config = copy.deepcopy(self.minimal_config())
        config["tests"]["modems"] = config["tests"]["modems"][:1]
        modem = config["tests"]["modems"][0]
        modem["frequencies_hz"] = [433000000, 434000000]
        modem["powers_dbm"] = [5, 10]
        config["rf"]["frequencies_hz"] = [868000000]
        config["rf"]["powers_dbm"] = [20]
        config["tests"]["operations"] = ["tx_blocking"]

        cases = hil.expand_cases(config, "LR1120", args())
        self.assertEqual(len(cases), 4)
        self.assertEqual({case["frequency_hz"] for case in cases}, {433000000, 434000000})
        self.assertEqual({case["power_dbm"] for case in cases}, {5, 10})

    def test_empty_array_is_rejected(self):
        config = copy.deepcopy(self.minimal_config())
        config["tests"]["modems"][0]["spreading_factor"] = []
        with self.assertRaises(ValueError):
            hil.expand_cases(config, "LR1120", args())

    def test_extended_config_covers_modem_options(self):
        frequencies = self.config["rf"]["frequencies_hz"]
        self.assertTrue(frequencies)
        required = {
            "lora": {
                "bandwidth_hz", "spreading_factor", "coding_rate", "sync_word",
                "preamble_length", "crc", "header_mode",
            },
            "gfsk": {
                "bit_rate", "frequency_deviation_hz", "receiver_bandwidth_hz",
                "sync_word_hex", "preamble_length", "crc", "whitening",
                "packet_length_mode",
            },
        }
        for modem in self.config["tests"]["modems"]:
            self.assertTrue(required[modem["modem"]].issubset(modem))
        self.assertNotIn("spi_device", self.config["board"])
        self.assertEqual(self.config["board"]["spi_channel"], 0)
        self.assertNotIn("gpio_device", self.config["board"])
        self.assertIn("operations", self.config["tests"])
        cases = hil.expand_cases(self.config, "LR1120", args())
        expected_count = 432 * len(frequencies)
        self.assertEqual(len(cases), expected_count)
        self.assertEqual(len({case["id"] for case in cases}), expected_count)
        for case in cases:
            modem = case["modem"]
            if modem["modem"] == "lora" and modem["spreading_factor"] in (5, 6):
                self.assertGreaterEqual(modem["preamble_length"], 12)

    def test_modem_mode_expansion_and_lengths(self):
        config = copy.deepcopy(self.minimal_config())
        config["tests"]["operations"] = ["tx_blocking"]
        lora, gfsk = config["tests"]["modems"]
        lora["header_mode"] = ["explicit", "implicit"]
        gfsk["packet_length_mode"] = ["variable", "fixed"]
        cases = hil.expand_cases(config, "LR1120", args())
        self.assertEqual(len(cases), 4)
        implicit = [case for case in cases if case["modem"]["modem"] == "lora" and case["modem"]["header_mode"] == "implicit"]
        fixed = [case for case in cases if case["modem"]["modem"] == "gfsk" and case["modem"]["packet_length_mode"] == "fixed"]
        self.assertEqual(len(implicit), 1)
        self.assertEqual(len(fixed), 1)
        self.assertEqual(implicit[0]["modem"]["packet_length"], len(implicit[0]["payload_hex"]) // 2)
        self.assertEqual(fixed[0]["modem"]["packet_length"], len(fixed[0]["payload_hex"]) // 2)

    def test_power_is_not_in_case_name_and_legacy_ids_remain_available(self):
        config = self.minimal_config()
        config["tests"]["modems"] = config["tests"]["modems"][:1]
        config["tests"]["operations"] = ["tx_blocking"]
        config["rf"]["powers_dbm"] = [10, 20]
        cases = hil.expand_cases(config, "LR1120", args())
        self.assertEqual(len(cases), 2)
        self.assertEqual(len({case["id"] for case in cases}), 2)
        for case in cases:
            self.assertTrue(case["id"].startswith("LR1120_lora_basic_434000000_tx_blocking_"))
            self.assertNotIn("rf_power_dbm", case["id"])
        self.assertEqual(
            set(hil._legacy_case_ids(cases)),
            {
                "LR1120_lora_basic_434000000_10_tx_blocking",
                "LR1120_lora_basic_434000000_20_tx_blocking",
            },
        )

    def test_named_rf_switch_profiles_are_atomic_board_data(self):
        config = copy.deepcopy(self.minimal_config())
        config["tests"]["modems"] = config["tests"]["modems"][:1]
        config["tests"]["operations"] = ["tx_blocking"]
        config["board"]["irq"] = [16, 17]
        cases = hil.expand_cases(config, "LR1120", args())
        self.assertEqual(len(cases), 2)
        self.assertTrue(all(case["board"]["rf_switch"] == "gnice_lr1120" for case in cases))

        config["board"]["irq"] = 16
        config["board"]["rf_switch"] = ["gnice_lr1120", "none"]
        cases = hil.expand_cases(config, "LR1120", args())
        self.assertEqual(len(cases), 2)
        self.assertEqual(len({case["id"] for case in cases}), 2)
        self.assertEqual({case["board"]["rf_switch"] for case in cases}, {"gnice_lr1120", "none"})

    def test_custom_rf_switch_tables_are_atomic_board_data(self):
        config = copy.deepcopy(self.minimal_config())
        config["tests"]["modems"] = config["tests"]["modems"][:1]
        config["tests"]["operations"] = ["tx_blocking"]
        first = {
            "pins": ["DIO5", "DIO6"],
            "modes": {"standby": ["low", "low"], "rx": ["high", "low"], "tx": ["low", "high"]},
        }
        second = {
            "pins": ["GPIO16"],
            "modes": {"standby": ["low"], "rx": ["high"], "tx": ["high"]},
        }
        config["board"]["rf_switch"] = [first, second]
        cases = hil.expand_cases(config, "LR1120", args())
        self.assertEqual(len(cases), 2)
        self.assertEqual(len({case["id"] for case in cases}), 2)
        self.assertEqual({case["board"]["rf_switch"]["pins"][0] for case in cases}, {"DIO5", "16"})

    def test_invalid_packet_lengths_are_rejected(self):
        config = copy.deepcopy(self.minimal_config())
        config["tests"]["modems"] = config["tests"]["modems"][1:]
        config["tests"]["modems"][0]["packet_length_mode"] = "fixed"
        config["tests"]["modems"][0]["packet_length"] = 1
        with self.assertRaises(ValueError):
            hil.expand_cases(config, "LR1120", args())

    def test_full_crc_and_operation_configuration(self):
        config = copy.deepcopy(self.minimal_config())
        config["tests"]["modems"] = config["tests"]["modems"][:1]
        config["tests"]["operations"] = ["tx_interrupt"]
        crc = {"len": 2, "init": 65535, "poly": 32773, "invert": False}
        config["tests"]["modems"][0]["crc"] = crc
        cases = hil.expand_cases(config, "LR1120", args())
        self.assertEqual(len(cases), 1)
        self.assertEqual(cases[0]["operation"], "tx_interrupt")
        self.assertEqual(cases[0]["modem"]["crc"], crc)

    def test_legacy_operation_fields_are_rejected(self):
        for location in ("tests", "modem"):
            config = copy.deepcopy(self.minimal_config())
            config["tests"]["modems"] = config["tests"]["modems"][:1]
            if location == "tests":
                config["tests"]["apis"] = ["blocking"]
                config["tests"]["directions"] = ["rx"]
            else:
                config["tests"]["modems"][0]["api"] = "blocking"
                config["tests"]["modems"][0]["direction"] = "rx"
            with self.assertRaisesRegex(ValueError, "removed API/Direction"):
                hil.expand_cases(config, "LR1120", args())

    def test_noncanonical_operation_names_are_rejected(self):
        config = copy.deepcopy(self.minimal_config())
        config["tests"]["operations"] = ["blocking_rx"]
        with self.assertRaises(ValueError):
            hil.expand_cases(config, "LR1120", args())

    def test_modem_payload_and_timeout_override_defaults(self):
        config = copy.deepcopy(self.minimal_config())
        config["tests"]["modems"] = config["tests"]["modems"][:1]
        config["tests"]["operations"] = ["tx_blocking"]
        config["tests"]["payload_hex"] = ["aa", "bb"]
        config["tests"]["timeout_ms"] = [1000, 2000]
        modem = config["tests"]["modems"][0]
        modem["payload_hex"] = ["cc", "dd"]
        modem["timeout_ms"] = [3000, 4000]
        cases = hil.expand_cases(config, "LR1120", args())
        self.assertEqual(len(cases), 4)
        self.assertEqual(
            {(case["payload_hex"], case["timeout_ms"]) for case in cases},
            {("cc", 3000), ("cc", 4000), ("dd", 3000), ("dd", 4000)},
        )

    def test_frequency_and_power_filters_apply_to_modem_overrides(self):
        config = copy.deepcopy(self.minimal_config())
        config["tests"]["modems"] = config["tests"]["modems"][:1]
        config["tests"]["operations"] = ["tx_blocking"]
        modem = config["tests"]["modems"][0]
        modem["frequencies_hz"] = [433000000, 868000000]
        modem["powers_dbm"] = [5, 10]
        cases = hil.expand_cases(
            config, "LR1120", args(frequency=[868000000], power=[10])
        )
        self.assertEqual(len(cases), 1)
        self.assertEqual(cases[0]["frequency_hz"], 868000000)
        self.assertEqual(cases[0]["power_dbm"], 10)
        with self.assertRaises(ValueError):
            hil.expand_cases(config, "LR1120", args(frequency=[915000000]))

    def test_removed_device_fields_are_rejected(self):
        for field in ("spi_device", "gpio_device"):
            config = copy.deepcopy(self.minimal_config())
            config["board"][field] = 1
            with self.assertRaisesRegex(ValueError, field):
                hil.expand_cases(config, "LR1120", args())

    def test_payload_is_normalized(self):
        cases = hil.expand_cases(self.minimal_config(), "LR1120", args())
        self.assertTrue(all(case["payload_hex"] == case["payload_hex"].lower() for case in cases))


class TestRunScript(unittest.TestCase):
    duration_pattern = r"Elapsed test run duration: \d+\.\d{3} seconds"

    def test_elapsed_duration_is_reported_and_exit_status_is_preserved(self):
        script = HIL_DIR / "run.sh"
        completed = subprocess.run(
            [str(script), "--list-tests"], text=True, capture_output=True
        )
        self.assertEqual(completed.returncode, 0, completed.stderr)
        self.assertRegex(completed.stderr, self.duration_pattern)

        failed = subprocess.run(
            [str(script), "--dry-run", "--config", str(HIL_DIR / "missing.json")],
            text=True,
            capture_output=True,
        )
        self.assertNotEqual(failed.returncode, 0)
        self.assertRegex(failed.stderr, self.duration_pattern)


if __name__ == "__main__":
    unittest.main()
