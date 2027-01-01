#!/usr/bin/env python3
"""Single-entry-point orchestrator for RadioLib hardware-in-the-loop tests."""

from __future__ import annotations

import argparse
import copy
import datetime as dt
import hashlib
from itertools import product
import json
import os
from pathlib import Path
import platform
import re
import subprocess
import sys
from typing import Any, Optional

HIL_DIR = Path(__file__).resolve().parent.parent
REPO_ROOT = HIL_DIR.parents[2]
sys.path.insert(0, str(HIL_DIR / "python"))

from board import normalize_rf_switch, normalize_tcxo  # noqa: E402
from hackrf import HackRFError, execute_case, hackrf_tool  # noqa: E402
from modem import (  # noqa: E402
    OPERATIONS, normalize_crc, normalize_operation, operation_from_case,
    reject_removed_operation_fields,
)
from report import collect_coverage, json_default, write_reports  # noqa: E402


DEFAULT_CONFIG = HIL_DIR / "config" / "lr1120_gnice_rev_e.json"
HACKRF_DEFAULT_CONFIG = HIL_DIR / "config" / "hackrf_default.json"
DRIVER_REGISTRY = {
    "LR1120": {"runner": "radiolib-hil-runner"},
}


def _load_config(path: Path) -> dict[str, Any]:
    if not path.exists():
        raise ValueError(f"configuration file does not exist: {path}")
    if path.suffix.lower() in (".yaml", ".yml"):
        try:
            import yaml
        except ImportError as exc:
            raise ValueError("YAML configuration requires PyYAML; use JSON instead") from exc
        data = yaml.safe_load(path.read_text())
    else:
        data = json.loads(path.read_text())
    if not isinstance(data, dict):
        raise ValueError("configuration root must be an object")
    return data


def _load_rf_defaults() -> dict[str, Any]:
    defaults = _load_config(HACKRF_DEFAULT_CONFIG)
    rf = defaults.get("rf", defaults)
    if not isinstance(rf, dict):
        raise ValueError("RF defaults must be an object in 'rf'")
    return rf


def _remove_coverage_data(build_dir: Path) -> None:
    for path in build_dir.rglob("*.gcda"):
        path.unlink()


def _build_runner(build_dir: Path) -> Path:
    configure = [
        "cmake", "-S", str(HIL_DIR), "-B", str(build_dir),
        "-DCMAKE_BUILD_TYPE=Debug",
    ]
    subprocess.run(configure, check=True)
    _remove_coverage_data(build_dir)
    subprocess.run([
        "cmake", "--build", str(build_dir), "--clean-first", "-j", str(os.cpu_count() or 2),
    ], check=True)
    runner = build_dir / "radiolib-hil-runner"
    if not runner.exists():
        raise RuntimeError(f"build completed but runner was not found: {runner}")
    return runner


def _payload(value: str) -> str:
    if not isinstance(value, str):
        raise ValueError("payload_hex must be a string")
    value = re.sub(r"\s+", "", value)
    if len(value) % 2 or not re.fullmatch(r"[0-9a-fA-F]*", value):
        raise ValueError(f"payload must be an even-length hexadecimal string: {value!r}")
    if len(value) // 2 > 255:
        raise ValueError("RadioLib LR11x0 payloads are limited to 255 bytes")
    return value.lower()


def _mode(value: Any, name: str, default: str, allowed: set[str]) -> str:
    if value is None:
        value = default
    if value in (0, "0") and default == "explicit":
        value = "explicit"
    elif value in (1, "1") and default == "explicit":
        value = "implicit"
    elif value in (0, "0") and default == "variable":
        value = "fixed"
    elif value in (1, "1") and default == "variable":
        value = "variable"
    text = str(value).strip().lower().replace("-", "_")
    aliases = {
        "explicit_header": "explicit",
        "implicit_header": "implicit",
        "fixed_length": "fixed",
        "variable_length": "variable",
    }
    text = aliases.get(text, text)
    if text not in allowed:
        raise ValueError(f"{name} must be one of: {', '.join(sorted(allowed))}")
    return text


def _packet_length(value: Any, name: str) -> int:
    if isinstance(value, bool):
        raise ValueError(f"{name} must be an integer byte count")
    try:
        length = int(value)
    except (TypeError, ValueError, OverflowError) as exc:
        raise ValueError(f"{name} must be an integer byte count") from exc
    try:
        numeric = float(value)
    except (TypeError, ValueError, OverflowError) as exc:
        raise ValueError(f"{name} must be an integer byte count") from exc
    if numeric != length or not 1 <= length <= 255:
        raise ValueError(f"{name} must be in the range 1..255 bytes")
    return length


def _prepare_modem(modem: dict[str, Any], payload_hex: str) -> dict[str, Any]:
    """Validate mode-specific options and supply their concrete lengths."""
    result = dict(modem)
    normalize_crc(result.get("crc"))
    payload_length = len(payload_hex) // 2
    modem_type = result.get("modem")
    if modem_type == "lora":
        header = _mode(
            result.get("header_mode", result.get("header_type")),
            "LoRa header_mode", "explicit", {"explicit", "implicit"},
        )
        result["header_mode"] = header
        if header == "implicit":
            configured = result.get("packet_length", result.get("implicit_length"))
            if configured is None:
                configured = payload_length
            length = _packet_length(configured, "LoRa implicit packet_length")
            if length != payload_length:
                raise ValueError("implicit LoRa packet_length must match the payload length")
            result["packet_length"] = length
    elif modem_type == "gfsk":
        packet_mode = _mode(
            result.get("packet_length_mode", result.get("packet_type")),
            "GFSK packet_length_mode", "variable", {"fixed", "variable"},
        )
        result["packet_length_mode"] = packet_mode
        configured = result.get("packet_length", result.get("packet_length_bytes"))
        if configured is None:
            configured = result.get("max_packet_length")
        if configured is None:
            configured = payload_length if packet_mode == "fixed" else 255
        length = _packet_length(configured, "GFSK packet_length")
        if packet_mode == "fixed" and length != payload_length:
            raise ValueError("fixed GFSK packet_length must match the payload length")
        if packet_mode == "variable" and length < payload_length:
            raise ValueError("variable GFSK maximum packet_length cannot be smaller than the payload")
        result["packet_length"] = length
    else:
        raise ValueError("modem must be 'lora' or 'gfsk'")
    return result


def _expand_value(value: Any, path: str) -> list[Any]:
    """Expand arrays and nested objects into alternative configuration values."""
    if isinstance(value, list):
        if not value:
            raise ValueError(f"{path} must contain at least one value")
        expanded: list[Any] = []
        for index, item in enumerate(value):
            expanded.extend(_expand_value(item, f"{path}[{index}]"))
        return expanded
    if isinstance(value, dict):
        return _expand_mapping(value, path)
    return [value]


def _expand_mapping(
    mapping: dict[str, Any], path: str, exclude: Optional[set[str]] = None
) -> list[dict[str, Any]]:
    excluded = exclude or set()
    keys = [key for key in mapping if key not in excluded]
    if not keys:
        return [{}]
    choices = [
        _expand_value(mapping[key], f"{path}.{key}") for key in keys
    ]
    return [dict(zip(keys, values)) for values in product(*choices)]


def _scalar_values(value: Any, path: str) -> list[Any]:
    values = _expand_value(value, path)
    if any(isinstance(item, (dict, list)) for item in values):
        raise ValueError(f"{path} must contain scalar values")
    return values


def _id_slug(value: Any) -> str:
    slug = re.sub(r"[^A-Za-z0-9_.-]+", "_", str(value)).strip("_")
    return slug or "value"


def _finalize_case_ids(cases: list[dict[str, Any]], hash_duplicates: bool = False) -> None:
    """Keep case IDs unique when expanded values share a base ID."""
    groups: dict[str, list[dict[str, Any]]] = {}
    for case in cases:
        groups.setdefault(case["id"], []).append(case)

    for base, group in groups.items():
        if len(group) == 1:
            continue
        varying: list[tuple[str, str]] = []
        for section in ("board", "modem", "rf"):
            keys = set().union(*(set(case[section]) for case in group))
            for key in sorted(keys):
                values = {
                    json.dumps(case[section].get(key), sort_keys=True, default=str)
                    for case in group
                }
                if len(values) > 1:
                    varying.append((section, key))
        for key in ("payload_hex", "timeout_ms"):
            if len({case[key] for case in group}) > 1:
                varying.append(("case", key))
        for index, case in enumerate(group, 1):
            parts = []
            for section, key in varying:
                value = case[key] if section == "case" else case[section].get(key)
                parts.append(f"{section}_{key}_{_id_slug(value)}")
            if not parts:
                parts = [f"case_{index}"]
            suffix = "_".join(parts)
            if hash_duplicates or len(suffix) > 64:
                suffix = hashlib.sha1(suffix.encode("utf-8")).hexdigest()[:12]
            case["id"] = base + "_" + suffix

    used: set[str] = set()
    for case in cases:
        base = case["id"]
        candidate = base
        suffix = 2
        while candidate in used:
            candidate = f"{base}_{suffix}"
            suffix += 1
        case["id"] = candidate
        used.add(candidate)


def _legacy_case_ids(cases: list[dict[str, Any]]) -> list[str]:
    """Recreate power-bearing IDs so older failed-results files remain usable."""
    legacy_cases = []
    for case in cases:
        legacy = dict(case)
        modem_name = case["modem"].get("name", case["modem"]["modem"])
        legacy["id"] = (
            f"{case['module']}_{modem_name}_{case['frequency_hz']}_"
            f"{case['power_dbm']}_{case['operation']}"
        )
        legacy_cases.append(legacy)
    _finalize_case_ids(legacy_cases)
    return [case["id"] for case in legacy_cases]


def _operation_config(mapping: dict[str, Any], fallback: Any) -> Any:
    if "operations" in mapping:
        return mapping["operations"]
    if "operation" in mapping:
        return mapping["operation"]
    return fallback


def expand_cases(config: dict[str, Any], module: str, args: argparse.Namespace) -> list[dict[str, Any]]:
    if config.get("module", module) != module:
        raise ValueError(
            f"configuration module {config.get('module')!r} does not match requested {module!r}"
        )
    tests = config.get("tests", {})
    rf_overrides = config.get("rf", {})
    board = config.get("board", {})
    if not isinstance(tests, dict) or not isinstance(rf_overrides, dict) or not isinstance(board, dict):
        raise ValueError("tests, rf, and board configuration entries must be objects")
    removed_board_fields = {"spi_device", "gpio_device"}.intersection(board)
    if removed_board_fields:
        fields = ", ".join(sorted(removed_board_fields))
        raise ValueError(f"board fields are no longer supported and are fixed to 0: {fields}")
    reject_removed_operation_fields(tests, "tests")
    # Shared HackRF settings are loaded first; module-specific RF values win.
    rf = {**_load_rf_defaults(), **rf_overrides}
    modem_configs = tests.get("modems", [])
    if isinstance(modem_configs, dict):
        modem_configs = [modem_configs]
    if not isinstance(modem_configs, list) or not modem_configs:
        raise ValueError("tests.modems must contain at least one modem configuration")

    requested_modems = set(
        _scalar_values(args.modem, "modem filter") if getattr(args, "modem", None) else []
    )
    operation_filter = getattr(args, "operation", None)
    requested_operations = {
        normalize_operation(value)
        for value in _scalar_values(operation_filter, "operation filter")
    } if operation_filter else set()
    operation_values = [
        normalize_operation(value)
        for value in _scalar_values(
            _operation_config(tests, list(OPERATIONS)), "operations"
        )
    ]
    frequency_filter = getattr(args, "frequency", None)
    power_filter = getattr(args, "power", None)
    frequency_config = frequency_filter or tests.get(
        "frequencies_hz",
        tests.get("frequency_hz", rf.get("frequencies_hz", rf.get("frequency_hz", [434000000]))),
    )
    power_config = power_filter or tests.get(
        "powers_dbm", tests.get("power_dbm", rf.get("powers_dbm", rf.get("power_dbm", [10])))
    )
    frequencies = _scalar_values(frequency_config, "frequencies_hz")
    powers = _scalar_values(power_config, "powers_dbm")
    if not frequencies or not powers:
        raise ValueError("at least one frequency and output power are required")
    requested_frequencies = {int(value) for value in frequencies} if frequency_filter else None
    requested_powers = {int(value) for value in powers} if power_filter else None

    # Frequencies and powers are selected separately to preserve modem overrides.
    # An RF-switch table is board data, not a Cartesian-product parameter.
    raw_board = {key: value for key, value in board.items() if key != "rf_switch"}
    raw_switch_profiles = board.get("rf_switch", None)
    if isinstance(raw_switch_profiles, list):
        if not raw_switch_profiles:
            raise ValueError("board.rf_switch cannot be an empty list")
        switch_profiles = raw_switch_profiles
    else:
        switch_profiles = [raw_switch_profiles]
    board_combinations = []
    for board_values in _expand_mapping(raw_board, "board"):
        for switch_profile in switch_profiles:
            normalized_board = dict(board_values)
            if "tcxo" in normalized_board:
                normalized_board["tcxo"] = normalize_tcxo(normalized_board["tcxo"])
            if "rf_switch" in board:
                normalized_switch = normalize_rf_switch(switch_profile)
                normalized_board["rf_switch"] = normalized_switch if normalized_switch is not None else "none"
            board_combinations.append(normalized_board)
    rf_combinations = _expand_mapping(
        rf, "rf", {"frequencies_hz", "frequency_hz", "powers_dbm", "power_dbm"}
    )
    test_special = {
        "modems", "operations", "operation",
        "frequencies_hz", "frequency_hz", "powers_dbm", "power_dbm",
    }
    modem_override_keys = {"payload_hex", "timeout_ms"}
    modem_special = {
        "frequencies_hz", "frequency_hz", "powers_dbm", "power_dbm",
        "operations", "operation",
    }

    cases: list[dict[str, Any]] = []
    for modem_index, raw_modem in enumerate(modem_configs):
        if not isinstance(raw_modem, dict):
            raise ValueError(f"tests.modems[{modem_index}] must be an object")
        modem_path = f"tests.modems[{modem_index}]"
        reject_removed_operation_fields(raw_modem, modem_path)
        test_exclude = test_special | {key for key in modem_override_keys if key in raw_modem}
        test_combinations = _expand_mapping(tests, "tests", test_exclude)
        modem_frequencies = _scalar_values(
            raw_modem.get("frequencies_hz", raw_modem.get("frequency_hz", frequencies)),
            modem_path + ".frequencies_hz",
        )
        modem_powers = _scalar_values(
            raw_modem.get("powers_dbm", raw_modem.get("power_dbm", powers)),
            modem_path + ".powers_dbm",
        )
        if requested_frequencies is not None:
            modem_frequencies = [
                value for value in modem_frequencies if int(value) in requested_frequencies
            ]
        if requested_powers is not None:
            modem_powers = [value for value in modem_powers if int(value) in requested_powers]
        modem_operations = [
            normalize_operation(value)
            for value in _scalar_values(
                _operation_config(raw_modem, operation_values), modem_path + ".operations"
            )
        ]
        if requested_operations:
            modem_operations = [operation for operation in modem_operations if operation in requested_operations]
        modem_combinations = _expand_mapping(raw_modem, modem_path, modem_special)

        for modem in modem_combinations:
            if not modem.get("modem"):
                raise ValueError(f"{modem_path} must define 'modem'")
            if requested_modems and modem["modem"] not in requested_modems and modem.get("name") not in requested_modems:
                continue
            modem_name = modem.get("name") or modem["modem"]
            for board_values in board_combinations:
                for rf_values in rf_combinations:
                    for defaults in test_combinations:
                        combinations = product(
                            modem_frequencies,
                            modem_powers,
                            modem_operations,
                        )
                        rx_power = modem_powers[0] if modem_powers else None
                        for frequency, power, operation in combinations:
                            # Output power affects TX only; avoid duplicate RX cases.
                            if operation.startswith("rx_") and power != rx_power:
                                continue
                            frequency = int(frequency)
                            power = int(power)
                            if frequency <= 0:
                                raise ValueError("frequency_hz must be positive")
                            case_rf = dict(rf_values)
                            case_rf["frequency_hz"] = frequency
                            case_rf["power_dbm"] = power
                            # Retain the legacy plural keys as concrete singleton lists.
                            case_rf["frequencies_hz"] = [frequency]
                            case_rf["powers_dbm"] = [power]
                            sample_rate = int(case_rf["sample_rate_hz"])
                            if not 2000000 <= sample_rate <= 20000000:
                                raise ValueError("HackRF sample_rate_hz must be between 2 and 20 MHz")
                            payload_hex = _payload(
                                modem.get("payload_hex", defaults.get("payload_hex", "00"))
                            )
                            prepared_modem = _prepare_modem(modem, payload_hex)
                            case = {
                                "id": f"{module}_{modem_name}_{frequency}_{operation}",
                                "module": module,
                                "board": dict(board_values),
                                "modem": prepared_modem,
                                "frequency_hz": frequency,
                                "power_dbm": power,
                                "operation": operation,
                                "payload_hex": payload_hex,
                                "timeout_ms": int(
                                    modem.get("timeout_ms", defaults.get("timeout_ms", 10000))
                                ),
                                "rf": case_rf,
                            }
                            cases.append(case)
    if not cases:
        raise ValueError("no test cases remain after applying the filters")
    _finalize_case_ids(cases, hash_duplicates=True)
    return cases


def _runner_result_status(case: dict[str, Any], result: dict[str, Any]) -> str:
    state = result.get("operation_state", -999)
    if state == -999:
        return "error"
    diagnostics = result.get("runner_diagnostics", {})
    if (
        state != 0
        or result.get("init_status", 0) != 0
        or result.get("cleanup_status", 0) != 0
        or result.get("error")
        or diagnostics.get("returncode", 0) != 0
    ):
        return "failed"

    hackrf_diagnostics = result.get("hackrf", {})
    if hackrf_diagnostics.get("returncode") not in (0, None):
        return "failed"

    operation = operation_from_case(case)
    if operation.startswith("rx_"):
        received_value = result.get("received_hex", "")
        if isinstance(received_value, bytes):
            received_value = received_value.hex()
        received = str(received_value).lower()
        if received != case["payload_hex"]:
            return "failed"
        return "passed" if result.get("rf_analysis", {}).get("ok", False) else "partial"

    analysis = result.get("rf_analysis", {})
    # A spectrum/energy observation alone is not payload verification.
    payload_decoded = analysis.get("payload_decoded")
    decoded_hex = analysis.get("payload_hex")
    if isinstance(decoded_hex, bytes):
        decoded_hex = decoded_hex.hex()
    if decoded_hex is not None and str(decoded_hex).lower() != case["payload_hex"]:
        return "failed"
    if payload_decoded is not True:
        return "partial"
    return "passed" if analysis.get("ok", False) else "partial"


def _preflight_devices(config: dict[str, Any], board: Optional[dict[str, Any]] = None) -> None:
    if board is None:
        board = config.get("board", {})
    devices = [Path("/dev/spidev0.0"), Path("/dev/gpiochip0")]
    missing = [str(device) for device in devices if not device.exists()]
    if missing:
        raise RuntimeError("required device nodes are missing: " + ", ".join(missing))
    inaccessible = [str(device) for device in devices if not os.access(device, os.R_OK | os.W_OK)]
    if inaccessible:
        raise RuntimeError("device nodes are not readable/writable: " + ", ".join(inaccessible))


def _metadata(module: str, config_path: Path, output_dir: Path) -> dict[str, Any]:
    try:
        commit = subprocess.check_output(
            ["git", "rev-parse", "HEAD"], cwd=REPO_ROOT, text=True
        ).strip()
    except (OSError, subprocess.CalledProcessError):
        commit = "unknown"
    return {
        "module": module,
        "config": str(config_path),
        "output": str(output_dir),
        "generated_utc": dt.datetime.now(dt.timezone.utc).isoformat(),
        "radiolib_commit": commit,
        "hostname": platform.node(),
        "platform": platform.platform(),
        "python": sys.version.split()[0],
    }


def _read_failed_case_ids(path: Path) -> set[str]:
    ids: set[str] = set()
    with path.open() as stream:
        for line_number, line in enumerate(stream, 1):
            if not line.strip():
                continue
            try:
                row = json.loads(line)
            except json.JSONDecodeError as exc:
                raise ValueError(f"invalid JSON in {path}:{line_number}: {exc}") from exc
            if not isinstance(row, dict) or not isinstance(row.get("id"), str):
                raise ValueError(f"missing case ID in {path}:{line_number}")
            if row.get("status") != "passed":
                ids.add(row["id"])
    return ids


def main(argv: Optional[list[str]] = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--config", type=Path, default=DEFAULT_CONFIG)
    parser.add_argument("--output", type=Path, help="report output directory")
    parser.add_argument("--failed-results", type=Path, help="rerun only non-passed cases from a results.jsonl file")
    parser.add_argument("--dry-run", action="store_true", help="expand cases without building or touching hardware")
    parser.add_argument("--list-tests", action="store_true", help="list expanded cases and exit")
    parser.add_argument("--no-build", action="store_true", help="use an existing runner build")
    parser.add_argument("--fail-fast", action="store_true")
    parser.add_argument("--modem", action="append", help="filter by modem name or lora/gfsk; repeatable")
    parser.add_argument("--operation", action="append", help="filter by rx_blocking, rx_interrupt, tx_blocking, or tx_interrupt; repeatable")
    parser.add_argument("--frequency", type=int, action="append", help="frequency in Hz; repeatable")
    parser.add_argument("--power", type=int, action="append", help="output power in dBm; repeatable")
    args = parser.parse_args(argv)

    try:
        config_path = args.config.resolve()
        config = _load_config(config_path)
        module = config.get("module")
        if not isinstance(module, str) or not module:
            raise ValueError("config must define one radio module class in 'module'")
        if module not in DRIVER_REGISTRY:
            supported = ", ".join(sorted(DRIVER_REGISTRY))
            raise ValueError(f"unsupported HIL module {module!r}; registered modules: {supported}")
        cases = expand_cases(config, module, args)
        if args.failed_results is not None:
            failed_ids = _read_failed_case_ids(args.failed_results.resolve())
            legacy_ids = _legacy_case_ids(cases)
            available_ids = {case["id"] for case in cases}
            available_ids.update(legacy_ids)
            missing = failed_ids - available_ids
            if missing:
                raise ValueError(
                    f"{len(missing)} failed case IDs are not present in the current configuration; "
                    f"first missing ID: {sorted(missing)[0]}"
                )
            cases = [
                case for case, legacy_id in zip(cases, legacy_ids)
                if case["id"] in failed_ids or legacy_id in failed_ids
            ]
    except (ValueError, OSError, json.JSONDecodeError) as exc:
        parser.error(str(exc))

    if args.failed_results is not None and not cases:
        print("No failed cases to rerun")
        return 0
    if args.dry_run:
        print(json.dumps({"module": module, "cases": cases}, indent=2))
        return 0
    if args.list_tests:
        for case in cases:
            print(case["id"])
        return 0

    output_dir = args.output or HIL_DIR / "reports" / dt.datetime.now(dt.timezone.utc).strftime("%Y%m%dT%H%M%S-%fZ")
    output_dir.mkdir(parents=True, exist_ok=True)
    build_dir = HIL_DIR / "build"
    try:
        runner_name = DRIVER_REGISTRY[module]["runner"]
        if args.no_build:
            runner = build_dir / runner_name
            _remove_coverage_data(build_dir)
        else:
            runner = _build_runner(build_dir)
        if not runner.exists():
            raise RuntimeError(f"runner does not exist: {runner}; omit --no-build to compile it")
        hackrf_tool()
        seen_boards = set()
        for case in cases:
            board_key = json.dumps(case["board"], sort_keys=True, default=str)
            if board_key not in seen_boards:
                _preflight_devices(config, case["board"])
                seen_boards.add(board_key)
    except (OSError, RuntimeError, subprocess.CalledProcessError, HackRFError) as exc:
        parser.error(str(exc))

    metadata = _metadata(module, config_path, output_dir)
    if args.failed_results is not None:
        metadata["rerun_source"] = str(args.failed_results.resolve())
    results_path = output_dir / "results.jsonl"
    results: list[dict[str, Any]] = []
    with results_path.open("w") as stream:
        for index, case in enumerate(cases, 1):
            print(f"[{index}/{len(cases)}] {case['id']}", flush=True)
            workdir = output_dir / "work" / re.sub(r"[^A-Za-z0-9_.-]", "_", case["id"])
            try:
                result = execute_case(case, runner, workdir)
            except Exception as exc:  # keep the remaining hardware matrix reportable
                result = {"operation_state": -999, "error": str(exc)}
            result.update({
                "id": case["id"],
                "module": case["module"],
                "modem": case["modem"]["modem"],
                "modem_name": case["modem"].get("name", case["modem"]["modem"]),
                "operation": case["operation"],
                "frequency_hz": case["frequency_hz"],
                "power_dbm": case["power_dbm"],
                "expected_payload_hex": case["payload_hex"],
                "dut": {"rf": case["rf"], "modem": case["modem"]},
            })
            result["status"] = _runner_result_status(case, result)
            results.append(result)
            stream.write(json.dumps(result, default=json_default) + "\n")
            stream.flush()
            print(f"    {result['status']}", flush=True)
            if args.fail_fast and result["status"] != "passed":
                break

    try:
        coverage = collect_coverage(build_dir, output_dir)
    except OSError as exc:
        coverage = {"available": False, "error": str(exc)}
    metadata["cases_requested"] = len(cases)
    metadata["cases_executed"] = len(results)
    write_reports(output_dir, results, metadata, coverage)
    print(f"Report: {output_dir / 'report.html'}")
    return 0 if results and all(item["status"] == "passed" for item in results) else 1


if __name__ == "__main__":
    sys.exit(main())
