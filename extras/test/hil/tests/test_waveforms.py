#!/usr/bin/env python3
"""Deterministic software-only tests for the HIL reference waveforms."""

import os
import sys
import tempfile
import unittest
from unittest.mock import patch

import numpy as np


HIL_DIR = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(HIL_DIR, "python"))

import waveforms  # noqa: E402
from waveforms import analyze_capture, make_waveform  # noqa: E402


class WaveformTests(unittest.TestCase):
    def setUp(self):
        self.tempdir = tempfile.TemporaryDirectory(prefix="radiolib-waveforms-")
        self.addCleanup(self.tempdir.cleanup)

    def path(self, name):
        return os.path.join(self.tempdir.name, name)

    def gfsk_case(self, **updates):
        case = {
            "modem": "gfsk",
            "frequency_hz": 434000000,
            "bit_rate": 4800,
            "frequency_deviation_hz": 5000,
            "receiver_bandwidth_hz": 125000,
            "sync_word_hex": "12ad",
            "preamble_length": 16,
            "crc": False,
            "whitening": False,
        }
        case.update(updates)
        return case

    def lora_case(self, **updates):
        case = {
            "modem": "lora",
            "frequency_hz": 434000000,
            "bandwidth_hz": 125000,
            "spreading_factor": 7,
            "coding_rate": 5,
            "sync_word": 0x12,
            "preamble_length": 8,
            "crc": False,
        }
        case.update(updates)
        return case

    def test_gfsk_crc_whitening_loopback_and_hackrf_format(self):
        case = self.gfsk_case(crc=True, whitening=True)
        payload = bytes(range(32))
        sample_rate = 48000
        output = self.path("gfsk.iq")
        metadata = make_waveform(case, payload, sample_rate, output)

        raw = np.fromfile(output, dtype=np.int8)
        self.assertEqual(raw.size % 2, 0)
        self.assertEqual(raw.size // 2, metadata["samples"])
        iq = raw.reshape(-1, 2)
        leading = metadata["leading_silence_samples"]
        trailing = metadata["trailing_silence_samples"]
        self.assertGreater(leading, 0)
        self.assertGreater(trailing, 0)
        self.assertTrue(np.all(iq[:leading] == 0))
        self.assertTrue(np.all(iq[-trailing:] == 0))

        result = analyze_capture(output, case, sample_rate)
        self.assertTrue(result["detected"])
        self.assertTrue(result["sync_detected"])
        self.assertTrue(result["payload_decoded"], result["errors"])
        self.assertEqual(result["payload"], payload)
        self.assertTrue(result["crc_ok"])
        self.assertEqual(result["errors"], [])

    def test_gfsk_no_crc_and_deterministic_output(self):
        case = self.gfsk_case()
        payload = b"deterministic GFSK"
        first = self.path("first.iq")
        second = self.path("second.iq")
        make_waveform(case, payload, 48000, first)
        make_waveform(case, payload, 48000, second)
        with open(first, "rb") as stream:
            first_bytes = stream.read()
        with open(second, "rb") as stream:
            self.assertEqual(first_bytes, stream.read())

        result = analyze_capture(first, case, 48000)
        self.assertTrue(result["payload_decoded"], result["errors"])
        self.assertEqual(result["payload"], payload)
        self.assertIsNone(result["crc_ok"])
        self.assertFalse(result["crc_enabled"])

    def test_gfsk_fixed_and_variable_packet_lengths(self):
        payload = b"packet modes"
        for mode in ("variable", "fixed"):
            for crc in (False, True):
                case = self.gfsk_case(
                    packet_length_mode=mode, crc=crc, whitening=True,
                )
                output = self.path(f"gfsk-{mode}-{int(crc)}.iq")
                make_waveform(case, payload, 48000, output)
                result = analyze_capture(output, case, 48000)
                self.assertTrue(result["payload_decoded"], result["errors"])
                self.assertEqual(result["payload"], payload)
                self.assertEqual(result["packet_length_mode"], mode)
                self.assertEqual(result["packet_length"], len(payload))
                if crc:
                    self.assertTrue(result["crc_ok"])

        variable, *_ = waveforms._gfsk_packet(self.gfsk_case(), payload)
        fixed, *_ = waveforms._gfsk_packet(
            self.gfsk_case(packet_length_mode="fixed", packet_length=len(payload)), payload
        )
        self.assertEqual(len(variable) - len(fixed), 8)

    def test_gfsk_full_crc_configuration_loopback(self):
        payload = b"full CRC"
        configurations = [
            {"len": 1, "init": 0x1D0F, "poly": 0x1021, "invert": True},
            {"len": 2, "init": 0xFFFF, "poly": 0x8005, "invert": False},
        ]
        for config in configurations:
            case = self.gfsk_case(crc=config, whitening=True)
            output = self.path(f"gfsk-crc-{config['len']}-{int(config['invert'])}.iq")
            make_waveform(case, payload, 48000, output)
            result = analyze_capture(output, case, 48000)
            self.assertTrue(result["payload_decoded"], result["errors"])
            self.assertEqual(result["payload"], payload)
            self.assertTrue(result["crc_ok"])
            self.assertEqual(result["crc_length"], config["len"])

    def test_lora_implicit_header_loopback(self):
        payload = b"implicit LoRa"
        for sf in (5, 7, 12):
            for crc in (False, True):
                case = self.lora_case(
                    spreading_factor=sf, preamble_length=12, crc=crc,
                    header_mode="implicit",
                )
                output = self.path(f"lora-implicit-sf{sf}-{int(crc)}.iq")
                make_waveform(case, payload, 2000000, output)
                result = analyze_capture(output, case, 2000000)
                self.assertTrue(result["payload_decoded"], result["errors"])
                self.assertEqual(result["payload"], payload)
                self.assertEqual(result["header_mode"], "implicit")
                self.assertEqual(result["header_length"], len(payload))
                if crc:
                    self.assertTrue(result["crc_ok"])

    def test_lora_explicit_header_crc_disabled_loopback(self):
        case = self.lora_case()
        payload = b"RadioLib HIL\x00\xff"
        output = self.path("lora.iq")
        metadata = make_waveform(case, payload, 1000000, output)
        self.assertEqual(metadata["sync_symbols"], [8, 16])
        self.assertFalse(metadata["ldro"])

        result = analyze_capture(output, case, 1000000)
        self.assertTrue(result["detected"])
        self.assertTrue(result["sync_detected"])
        self.assertTrue(result["payload_decoded"], result["errors"])
        self.assertEqual(result["payload"], payload)
        self.assertEqual(result["header_length"], len(payload))
        self.assertEqual(result["header_coding_rate"], 5)
        self.assertIsNone(result["crc_ok"])
        self.assertEqual(result["errors"], [])

    def test_lora_sf5_sf6_loopback(self):
        for sf in (5, 6):
            for crc in (False, True):
                case = self.lora_case(
                    spreading_factor=sf, coding_rate=5, crc=crc, preamble_length=12
                )
                payload = f"SF{sf}-CRC{int(crc)}".encode()
                output = self.path(f"lora-sf{sf}-crc{int(crc)}.iq")
                metadata = make_waveform(case, payload, 2000000, output)
                self.assertFalse(metadata["ldro"])
                self.assertEqual(metadata["fine_sync_symbols"], [1, 1])
                params = waveforms._lora_params(case, 2000000)
                symbol_samples = params["symbol_seconds"] * params["sample_rate"]
                fine_start = metadata["leading_silence_samples"] + (
                    case["preamble_length"] + 2 + 2.25
                ) * symbol_samples
                iq = waveforms._read_hackrf(output)
                for index in (0, 1):
                    peak, _ = waveforms._demod_lora_symbol(
                        iq, fine_start + index * symbol_samples, params
                    )
                    self.assertEqual(peak, 1)
                result = analyze_capture(output, case, 2000000)
                self.assertTrue(result["payload_decoded"], result["errors"])
                self.assertEqual(result["payload"], payload)

    def test_lora_cfo_fallback_loopback(self):
        case = self.lora_case(spreading_factor=9, preamble_length=12)
        original = self.path("lora-cfo-original.iq")
        make_waveform(case, b"RadidLib HIF", 2000000, original)
        iq = waveforms._read_hackrf(original)
        cfo_hz = 6000
        shifted = iq * np.exp(2j * np.pi * cfo_hz * np.arange(iq.size) / 2000000)
        output = self.path("lora-cfo-shifted.iq")
        waveforms._write_hackrf(output, shifted)

        result = analyze_capture(output, case, 2000000)
        self.assertTrue(result["payload_decoded"], result["errors"])
        self.assertEqual(result["payload"], b"RadidLib HIF")
        self.assertNotEqual(result.get("cfo_hz", 0), 0)

    def test_lora_large_cfo_fallback_loopback(self):
        case = self.lora_case(
            spreading_factor=7, coding_rate=5, preamble_length=12, crc=True,
            header_mode="explicit", leading_silence_ms=60,
            trailing_silence_ms=20, amplitude=0.5,
        )
        payload = b"RadidLib HIF"
        output = self.path("lora-large-cfo.iq")
        make_waveform(case, payload, 2000000, output)
        iq = waveforms._read_hackrf(output)
        iq = np.roll(iq, 500) * np.exp(2j * np.pi * 40000 * np.arange(iq.size) / 2000000)
        rng = np.random.default_rng(7)
        noisy = iq + (
            rng.integers(-4, 5, size=iq.size)
            + 1j * rng.integers(-4, 5, size=iq.size)
        )
        raw = np.empty(iq.size * 2, dtype=np.int8)
        raw[0::2] = np.clip(np.rint(noisy.real), -127, 127).astype(np.int8)
        raw[1::2] = np.clip(np.rint(noisy.imag), -127, 127).astype(np.int8)
        raw[:64] = 127
        raw.tofile(output)

        result = analyze_capture(output, case, 2000000)
        self.assertTrue(result["payload_decoded"], result["errors"])
        self.assertEqual(result["payload"], payload)
        self.assertTrue(result["crc_ok"])
        self.assertNotEqual(result.get("cfo_hz", 0), 0)

    def test_lora_ldro_long_preamble_and_standard_sync_symbols(self):
        case = self.lora_case(
            spreading_factor=8,
            coding_rate=8,
            sync_word=0x34,
            preamble_length=12,
            ldro=True,
        )
        payload = bytes((index * 19) & 0xFF for index in range(37))
        output = self.path("lora-ldro.iq")
        metadata = make_waveform(case, payload, 1000000, output)
        self.assertTrue(metadata["ldro"])
        self.assertEqual(metadata["sync_symbols"], [24, 32])

        result = analyze_capture(output, case, 1000000)
        self.assertTrue(result["payload_decoded"], result["errors"])
        self.assertEqual(result["payload"], payload)
        self.assertTrue(result["ldro"])

    def test_lora_sf12_batch_search_and_exact_payload_early_exit(self):
        case = self.lora_case(
            spreading_factor=12, coding_rate=5, crc=True,
            header_mode="explicit", preamble_length=12,
            leading_silence_ms=60, trailing_silence_ms=20,
        )
        payload = b"RadidLib HIF"
        case["payload_hex"] = payload.hex()
        output = self.path("lora-sf12-batch.iq")
        metadata = make_waveform(case, payload, 2000000, output)
        params = waveforms._lora_params(case, 2000000)
        iq = waveforms._read_hackrf(output)
        starts = np.asarray([
            metadata["leading_silence_samples"],
            metadata["leading_silence_samples"] + 1,
        ])
        symbol_samples = params["symbol_seconds"] * params["sample_rate"]
        for symbol_index in (0, params["preamble"], params["preamble"] + 1):
            peaks, ratios = waveforms._demod_lora_symbol_batch(
                iq, starts, symbol_index, params
            )
            for row, start in enumerate(starts):
                expected = waveforms._demod_lora_symbol(
                    iq, start + symbol_index * symbol_samples, params,
                )
                self.assertEqual(int(peaks[row]), expected[0])
                self.assertAlmostEqual(float(ratios[row]), expected[1], places=12)

        region = waveforms._active_region(iq, 2000000)
        original_decode = waveforms._decode_lora_at
        calls = []

        def counted_decode(*args, **kwargs):
            calls.append((args, kwargs))
            return original_decode(*args, **kwargs)

        waveforms._decode_lora_at = counted_decode
        self.addCleanup(setattr, waveforms, "_decode_lora_at", original_decode)
        result = waveforms._analyze_lora(iq, case, 2000000, region_override=region)
        self.assertTrue(result["payload_decoded"], result["errors"])
        self.assertEqual(result["payload"], payload)
        self.assertEqual(len(calls), 1)

    def test_lora_regions_prefer_expected_packet_window(self):
        case = self.lora_case(
            spreading_factor=12, coding_rate=8, crc=True,
            header_mode="implicit", preamble_length=12,
        )
        payload = b"RadidLib HIF"
        case["payload_hex"] = payload.hex()
        case["rf"] = {"start_delay_ms": 250}
        initial = (1270000, 1718000)
        packet = (516000, 3156000)
        seen = []

        def analyzer(iq, case, sample_rate, region_override=None):
            seen.append(region_override)
            result = waveforms._base_result("lora", sample_rate, iq, case)
            result.update({
                "payload": payload, "payload_hex": payload.hex(),
                "payload_decoded": True, "errors": [],
            })
            return result

        iq = np.zeros(16, dtype=np.complex128)
        with patch.object(waveforms, "_active_region", return_value=initial), \
                patch.object(waveforms, "_alternate_regions", return_value=[packet]):
            result = waveforms._analyze_with_regions(iq, case, 2000000, analyzer)
        self.assertEqual(seen, [packet])
        self.assertTrue(result["payload_decoded"])

    def test_packet_airtime_matches_reference_waveforms(self):
        lora = self.lora_case(
            spreading_factor=12, coding_rate=8, crc=True,
            header_mode="implicit", preamble_length=12,
        )
        lora_payload = b"RadidLib HIF"
        lora["payload_hex"] = lora_payload.hex()
        gfsk = self.gfsk_case(bit_rate=4800)
        gfsk_payload = b"airtime"
        cases = [
            (lora, lora_payload, 2000000, "lora-airtime.iq"),
            (gfsk, gfsk_payload, 48000, "gfsk-airtime.iq"),
        ]
        for case, payload, sample_rate, name in cases:
            with self.subTest(modem=case["modem"]):
                output = self.path(name)
                metadata = make_waveform(case, payload, sample_rate, output)
                on_air_samples = (
                    metadata["samples"]
                    - metadata["leading_silence_samples"]
                    - metadata["trailing_silence_samples"]
                )
                expected = on_air_samples / sample_rate
                actual = waveforms.packet_airtime(case, payload, sample_rate)
                self.assertAlmostEqual(actual, expected, delta=0.001)

    def test_lora_semtech_known_answer_vector(self):
        case = self.lora_case(
            spreading_factor=12,
            coding_rate=8,
            crc=True,
            ldro=True,
        )
        params = waveforms._lora_params(case, 2000000)
        symbols, _, _ = waveforms._lora_data_symbols(bytes(range(1, 10)), params)
        expected = [
            2541, 1153, 673, 2397, 1189, 3509, 41, 3089,
            3237, 3917, 2729, 2765, 1417, 2833, 1389, 801,
        ]
        self.assertEqual(symbols[:16], expected)
        length, coding_rate, has_crc, _, errors = waveforms._lora_header_from_symbols(
            symbols[:8], params
        )
        self.assertEqual((length, coding_rate, has_crc, errors), (9, 4, True, 0))

    def test_lora_startup_pulse_does_not_hide_packet(self):
        case = self.lora_case()
        output = self.path("lora-startup.iq")
        make_waveform(case, b"startup test", 2000000, output)
        raw = np.fromfile(output, dtype=np.int8).reshape(-1, 2)
        startup = np.zeros((2000, 2), dtype=np.int8)
        startup[:32] = 127
        np.concatenate((startup, raw), axis=0).tofile(output)

        result = analyze_capture(output, case, 2000000)
        self.assertTrue(result["payload_decoded"], result["errors"])
        self.assertEqual(result["payload"], b"startup test")

    def test_lora_weak_packet_retries_sustained_region(self):
        case = self.lora_case(
            spreading_factor=5, coding_rate=5, preamble_length=12, crc=False,
            header_mode="explicit", leading_silence_ms=60,
            trailing_silence_ms=20, amplitude=4,
        )
        payload = b"x"
        output = self.path("lora-weak-window.iq")
        make_waveform(case, payload, 2000000, output)
        iq = waveforms._read_hackrf(output)
        rng = np.random.default_rng(7)
        noisy = iq + (
            rng.integers(-4, 5, size=iq.size)
            + 1j * rng.integers(-4, 5, size=iq.size)
        )
        raw = np.empty(iq.size * 2, dtype=np.int8)
        raw[0::2] = np.clip(np.rint(noisy.real), -127, 127).astype(np.int8)
        raw[1::2] = np.clip(np.rint(noisy.imag), -127, 127).astype(np.int8)
        raw[:64] = 127
        raw.tofile(output)

        result = analyze_capture(output, case, 2000000)
        self.assertTrue(result["payload_decoded"], result["errors"])
        self.assertEqual(result["payload"], payload)

    def test_gfsk_weak_packet_retries_sustained_region(self):
        case = self.gfsk_case(
            bit_rate=4800, frequency_deviation_hz=5000,
            receiver_bandwidth_hz=125000, preamble_length=16,
            crc={"len": 2, "init": 7439, "poly": 4129, "invert": True},
            whitening=False, packet_length_mode="fixed", packet_length=1,
            leading_silence_ms=60, trailing_silence_ms=20, amplitude=4,
        )
        payload = b"x"
        output = self.path("gfsk-weak-window.iq")
        make_waveform(case, payload, 2000000, output)
        iq = waveforms._read_hackrf(output)
        rng = np.random.default_rng(7)
        noisy = iq + (
            rng.integers(-4, 5, size=iq.size)
            + 1j * rng.integers(-4, 5, size=iq.size)
        )
        raw = np.empty(iq.size * 2, dtype=np.int8)
        raw[0::2] = np.clip(np.rint(noisy.real), -127, 127).astype(np.int8)
        raw[1::2] = np.clip(np.rint(noisy.imag), -127, 127).astype(np.int8)
        raw[:64] = 127
        raw.tofile(output)

        result = analyze_capture(output, case, 2000000)
        self.assertTrue(result["payload_decoded"], result["errors"])
        self.assertEqual(result["payload"], payload)
        self.assertTrue(result["crc_ok"])

    def test_lora_empty_payload(self):
        case = self.lora_case(preamble_length=4)
        output = self.path("lora-empty.iq")
        make_waveform(case, b"", 1000000, output)
        result = analyze_capture(output, case, 1000000)
        self.assertTrue(result["payload_decoded"], result["errors"])
        self.assertEqual(result["payload"], b"")
        self.assertEqual(result["header_length"], 0)

    def test_zero_capture_and_malformed_capture_report_errors(self):
        case = self.gfsk_case()
        zero_path = self.path("zero.iq")
        np.zeros(2000, dtype=np.int8).tofile(zero_path)
        result = analyze_capture(zero_path, case, 48000)
        self.assertFalse(result["detected"])
        self.assertFalse(result["payload_decoded"])
        self.assertTrue(result["errors"])

        odd_path = self.path("odd.iq")
        with open(odd_path, "wb") as stream:
            stream.write(b"\x01")
        result = analyze_capture(odd_path, case, 48000)
        self.assertFalse(result["payload_decoded"])
        self.assertTrue(result["errors"])

    def test_lora_short_payload_at_high_spreading_factor(self):
        case = self.lora_case(spreading_factor=12, preamble_length=4)
        output = self.path("lora-sf12-short.iq")
        make_waveform(case, b"\x00", 1000000, output)
        result = analyze_capture(output, case, 1000000)
        self.assertTrue(result["payload_decoded"], result["errors"])
        self.assertEqual(result["payload"], b"\x00")

    def test_noise_is_not_reported_as_a_decoded_packet(self):
        case = self.gfsk_case()
        output = self.path("noise.iq")
        noise = np.random.default_rng(7).integers(-100, 101, size=4000, dtype=np.int16)
        noise.astype(np.int8).tofile(output)
        result = analyze_capture(output, case, 48000)
        self.assertTrue(result["energy_detected"])
        self.assertFalse(result["detected"])
        self.assertFalse(result["payload_decoded"])
        self.assertTrue(result["errors"])

    def test_invalid_generation_is_an_error_not_a_waveform(self):
        with self.assertRaises(ValueError):
            make_waveform(self.gfsk_case(bit_rate=0), b"x", 48000, self.path("bad.iq"))
        with self.assertRaises(ValueError):
            make_waveform(self.lora_case(spreading_factor=4), b"x", 1000000, self.path("bad-lora.iq"))


if __name__ == "__main__":
    unittest.main()
