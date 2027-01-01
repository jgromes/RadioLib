#!/usr/bin/env python3
"""HackRF process control and synchronization for the RadioLib HIL runner."""

from __future__ import annotations

import json
import math
import multiprocessing as mp
import os
from pathlib import Path
import select
import shutil
import signal
import subprocess
import time
from typing import Any, Optional

from board import rf_switch_cli
from modem import crc_cli, operation_from_case


class HackRFError(RuntimeError):
    pass


def _analysis_worker(path: str, case: dict[str, Any], sample_rate: int, connection: Any) -> None:
    try:
        from waveforms import analyze_capture
        result = analyze_capture(path, case, sample_rate)
        message = ("result", result)
    except Exception as exc:
        message = ("error", f"{type(exc).__name__}: {exc}")
    try:
        connection.send(message)
    except (BrokenPipeError, OSError):
        pass
    finally:
        connection.close()


def _analyze_capture_with_timeout(
    path: str, case: dict[str, Any], sample_rate: int, timeout_ms: int
) -> dict[str, Any]:
    if timeout_ms <= 0:
        from waveforms import analyze_capture
        return analyze_capture(path, case, sample_rate)
    try:
        context = mp.get_context("fork")
    except ValueError as exc:
        raise HackRFError("RF analysis timeout requires fork support") from exc

    read_connection, write_connection = context.Pipe(duplex=False)
    process = context.Process(
        target=_analysis_worker,
        args=(path, case, sample_rate, write_connection),
    )
    try:
        process.start()
    except Exception as exc:
        read_connection.close()
        write_connection.close()
        raise HackRFError(f"could not start RF analysis worker: {exc}") from exc
    write_connection.close()

    try:
        process.join(timeout_ms / 1000.0)
        if process.is_alive():
            process.terminate()
            process.join(1.0)
            if process.is_alive():
                process.kill()
                process.join(1.0)
            raise HackRFError(f"RF analysis timed out after {timeout_ms} ms")
        if read_connection.poll():
            status, payload = read_connection.recv()
            if status == "error":
                raise HackRFError(f"RF analysis worker failed: {payload}")
            return payload
        raise HackRFError(
            f"RF analysis worker exited without a result (code {process.exitcode})"
        )
    finally:
        read_connection.close()
        if process.is_alive():
            process.kill()
            process.join(1.0)
        if process.exitcode is not None:
            process.close()


def hackrf_tool() -> str:
    tool = shutil.which("hackrf_transfer")
    if not tool:
        raise HackRFError(
            "hackrf_transfer was not found; install the hackrf package "
            "(and libhackrf-dev when building from source)"
        )
    return tool


def _as_int(value: Any) -> int:
    return int(value, 0) if isinstance(value, str) else int(value)


def _base_command(case: dict[str, Any], operation: str, path: Path) -> list[str]:
    rf = case["rf"]
    cmd = [
        hackrf_tool(),
        operation,
        str(path),
        "-f",
        str(int(case["frequency_hz"])),
        "-s",
        str(int(rf["sample_rate_hz"])),
    ]
    if operation == "-r":
        gain = rf.get("rx_gain_db")
        if gain is not None:
            # hackrf_transfer -g is the receive VGA gain.
            cmd.extend(["-g", str(gain)])
        lna_gain = rf.get("rx_lna_gain_db")
        if lna_gain is not None:
            cmd.extend(["-l", str(lna_gain)])
    else:
        gain = rf.get("tx_gain_db")
        if gain is not None:
            # hackrf_transfer -x is the transmit VGA gain.
            cmd.extend(["-x", str(gain)])
    return cmd


def start_rx(case: dict[str, Any], path: Path) -> subprocess.Popen[str]:
    """Start a finite IQ capture; the caller stops it during cleanup."""
    cmd = _base_command(case, "-r", path)
    seconds = float(case["rf"].get("capture_seconds", 8))
    if seconds > 0:
        cmd.extend(["-n", str(max(1, int(case["rf"]["sample_rate_hz"] * seconds)))])
    try:
        return subprocess.Popen(
            cmd,
            stdout=subprocess.DEVNULL,
            stderr=subprocess.PIPE,
            text=True,
        )
    except OSError as exc:
        raise HackRFError(f"could not start HackRF RX: {exc}") from exc


def start_tx(case: dict[str, Any], path: Path) -> subprocess.Popen[str]:
    cmd = _base_command(case, "-t", path)
    try:
        return subprocess.Popen(
            cmd,
            stdout=subprocess.DEVNULL,
            stderr=subprocess.PIPE,
            text=True,
        )
    except OSError as exc:
        raise HackRFError(f"could not start HackRF TX: {exc}") from exc


def wait_for_stream_ready(proc: Optional[subprocess.Popen[str]], timeout: float) -> None:
    """Wait until hackrf_transfer has submitted its streaming transfers.

    The tool prints this line after hackrf_start_rx/hackrf_start_tx returns.
    Read the pipe directly so buffered text I/O cannot hide a line from select.
    """
    if proc is None or proc.stderr is None:
        return
    try:
        fd = proc.stderr.fileno()
    except (AttributeError, OSError, ValueError):
        return

    prefix = bytearray()
    deadline = time.monotonic() + max(0.0, timeout)
    while True:
        if b"Stop with Ctrl-C" in prefix:
            proc._hil_stderr_prefix = bytes(prefix)
            return
        remaining = deadline - time.monotonic()
        if remaining <= 0:
            if proc.poll() is None:
                proc.kill()
            try:
                _, err = proc.communicate(timeout=1)
            except (OSError, subprocess.SubprocessError):
                err = ""
            if err:
                prefix.extend(err.encode(errors="replace"))
            proc._hil_stderr_prefix = bytes(prefix)
            diagnostics = bytes(prefix).decode(errors="replace").strip()
            raise HackRFError(f"HackRF did not become ready within {timeout:.3f} s: {diagnostics}")
        if proc.poll() is not None:
            readable, _, _ = select.select([fd], [], [], 0)
            if readable:
                chunk = os.read(fd, 4096)
                if chunk:
                    prefix.extend(chunk)
                    continue
            proc._hil_stderr_prefix = bytes(prefix)
            diagnostics = bytes(prefix).decode(errors="replace").strip()
            raise HackRFError(f"HackRF exited before streaming was ready: {diagnostics}")
        readable, _, _ = select.select([fd], [], [], min(0.1, remaining))
        if not readable:
            continue
        chunk = os.read(fd, 4096)
        if not chunk:
            proc._hil_stderr_prefix = bytes(prefix)
            diagnostics = bytes(prefix).decode(errors="replace").strip()
            raise HackRFError(f"HackRF closed its diagnostics before streaming was ready: {diagnostics}")
        prefix.extend(chunk)


def stop_process(proc: Optional[subprocess.Popen[str]], timeout: float = 3.0) -> dict[str, Any]:
    """Stop a HackRF process and return its exit diagnostics."""
    if proc is None:
        return {"returncode": None, "stderr": ""}
    prefix = getattr(proc, "_hil_stderr_prefix", b"")
    if isinstance(prefix, str):
        prefix = prefix.encode()
    if proc.poll() is None:
        proc.send_signal(signal.SIGINT)
    try:
        _, stderr = proc.communicate(timeout=timeout)
    except subprocess.TimeoutExpired:
        proc.kill()
        _, stderr = proc.communicate()
    prefix_text = bytes(prefix).decode(errors="replace")
    return {"returncode": proc.returncode, "stderr": prefix_text + (stderr or "")}


def _capture_target_samples(case: dict[str, Any], airtime_s: float) -> int:
    rf = case["rf"]
    sample_rate = int(rf["sample_rate_hz"])
    start_delay_s = max(0, int(rf.get("start_delay_ms", 250))) / 1000.0
    post_capture_s = max(0, int(rf.get("post_capture_ms", 250))) / 1000.0
    return int(math.ceil((start_delay_s + airtime_s + post_capture_s) * sample_rate))


def _wait_for_capture_samples(
    capture: Path,
    proc: subprocess.Popen[str],
    target_samples: int,
    deadline: float,
) -> bool:
    """Wait for a complete interleaved I/Q capture, or for RX to exit."""
    target_bytes = target_samples * 2
    while True:
        try:
            size = capture.stat().st_size
        except FileNotFoundError:
            size = 0
        if size >= target_bytes:
            return True
        if proc.poll() is not None:
            return False
        remaining = deadline - time.monotonic()
        if remaining <= 0:
            return False
        time.sleep(min(0.01, remaining))


def wait_for_ready(
    ready: Path,
    proc: subprocess.Popen[str],
    timeout_ms: int,
) -> None:
    deadline = time.monotonic() + timeout_ms / 1000.0
    while time.monotonic() < deadline:
        if ready.exists():
            return
        if proc.poll() is not None:
            out, err = proc.communicate()
            raise HackRFError(
                f"runner exited before ready (code {proc.returncode}): "
                f"{err.strip() or out.strip()}"
            )
        time.sleep(0.01)
    proc.kill()
    out, err = proc.communicate()
    raise HackRFError(
        f"runner did not become ready within {timeout_ms} ms: "
        f"{err.strip() or out.strip()}"
    )


def runner_command(case: dict[str, Any], runner: Path, ready: Path, go: Path) -> list[str]:
    """Translate a test case into the C++ runner's deliberately small CLI."""
    board = case["board"]
    modem = case["modem"]
    operation = operation_from_case(case)
    cmd = [
        str(runner),
        "--module", str(case["module"]),
        "--spi-speed", str(board.get("spi_speed_hz", 2000000)),
        "--spi-channel", str(board.get("spi_channel", 0)),
        "--cs", str(board.get("cs", "NC")),
        "--irq", str(board["irq"]),
        "--rst", str(board["rst"]),
        "--gpio", str(board["gpio"]),
        "--tcxo", str(board.get("tcxo", "1V6")),
        "--modem", str(modem["modem"]),
        "--frequency-hz", str(int(case["frequency_hz"])),
        "--power-dbm", str(int(case["power_dbm"])),
        "--operation", operation,
        "--payload-hex", str(case["payload_hex"]),
        "--timeout-ms", str(int(case.get("timeout_ms", 10000))),
        "--ready-file", str(ready),
        "--go-file", str(go),
        "--go-timeout-ms", str(int(case["rf"].get("go_timeout_ms", 15000))),
    ]
    payload_length = len(bytes.fromhex(case["payload_hex"]))
    if modem["modem"] == "lora":
        header_mode = str(modem.get("header_mode", modem.get("header_type", "explicit"))).lower()
        cmd.extend([
            "--bandwidth-hz", str(int(modem["bandwidth_hz"])),
            "--sf", str(int(modem["spreading_factor"])),
            "--cr", str(int(modem["coding_rate"])),
            "--sync-word", str(_as_int(modem.get("sync_word", 0x12))),
            "--preamble", str(int(modem.get("preamble_length", 8))),
            "--header-mode", header_mode,
        ])
        if header_mode == "implicit":
            cmd.extend(["--packet-length", str(int(modem.get("packet_length", payload_length)))])
    else:
        packet_mode = str(modem.get("packet_length_mode", modem.get("packet_type", "variable"))).lower()
        cmd.extend([
            "--bit-rate", str(int(modem["bit_rate"])),
            "--freq-deviation", str(int(modem["frequency_deviation_hz"])),
            "--rx-bandwidth", str(int(modem["receiver_bandwidth_hz"])),
            "--sync-word-hex", str(modem.get("sync_word_hex", "12ad")),
            "--preamble", str(int(modem.get("preamble_length", 16))),
            "--whitening", "1" if modem.get("whitening", False) else "0",
            "--packet-length-mode", packet_mode,
            "--packet-length", str(int(modem.get("packet_length", payload_length if packet_mode == "fixed" else 255))),
        ])
    cmd.extend(crc_cli(modem.get("crc")))
    cmd.extend(rf_switch_cli(board.get("rf_switch", "none")))
    return cmd


def _parse_runner_output(proc: subprocess.Popen[str], timeout_ms: int) -> tuple[dict[str, Any], dict[str, Any]]:
    try:
        out, err = proc.communicate(timeout=timeout_ms / 1000.0)
    except subprocess.TimeoutExpired:
        proc.kill()
        out, err = proc.communicate()
        raise HackRFError(f"runner timed out after {timeout_ms} ms: {err.strip()}")
    lines = [line for line in out.splitlines() if line.strip()]
    if not lines:
        raise HackRFError(f"runner produced no JSON result: {err.strip()}")
    try:
        result = json.loads(lines[-1])
    except json.JSONDecodeError as exc:
        raise HackRFError(f"invalid runner JSON: {lines[-1]}; stderr: {err.strip()}") from exc
    if "operation_state" not in result and "operation_status" in result:
        result["operation_state"] = result["operation_status"]
    diagnostics = {
        "returncode": proc.returncode,
        "stdout": out,
        "stderr": err,
    }
    return result, diagnostics


def execute_case(case: dict[str, Any], runner: Path, workdir: Path) -> dict[str, Any]:
    """Run one case with a ready/go handshake and optional HackRF capture."""
    from waveforms import analyze_capture, make_waveform, packet_airtime

    workdir.mkdir(parents=True, exist_ok=True)
    ready = workdir / "ready"
    go = workdir / "go"
    capture = workdir / "capture.iq"
    waveform = workdir / "reference.iq"
    for stale in (ready, go, capture, waveform):
        if stale.exists():
            stale.unlink()
    operation = operation_from_case(case)
    direction = operation.split("_", 1)[0]
    proc: Optional[subprocess.Popen[str]] = None
    rf_proc: Optional[subprocess.Popen[str]] = None
    rx_started: Optional[float] = None
    rf_diagnostics: dict[str, Any] = {}
    analysis: dict[str, Any] = {}
    store_iq = bool(case["rf"].get("store_iq", False))

    try:
        if direction == "rx":
            waveform_case = dict(case)
            waveform_case.update({
                "leading_silence_ms": case["rf"].get("tx_pre_roll_ms", 750),
                "trailing_silence_ms": case["rf"].get("tx_post_roll_ms", 250),
                "amplitude": case["rf"].get("tx_amplitude", 0.5),
            })
            make_waveform(waveform_case, bytes.fromhex(case["payload_hex"]),
                          int(case["rf"]["sample_rate_hz"]), str(waveform))

        proc = subprocess.Popen(
            runner_command(case, runner, ready, go),
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            text=True,
        )
        wait_for_ready(ready, proc, int(case["rf"].get("ready_timeout_ms", 30000)))

        if direction == "tx":
            rf_proc = start_rx(case, capture)
            rx_started = time.monotonic()
        else:
            rf_proc = start_tx(case, waveform)
        if rf_proc is not None:
            wait_for_stream_ready(
                rf_proc, float(case["rf"].get("hackrf_ready_timeout_ms", 15000)) / 1000.0
            )

        time.sleep(max(0, int(case["rf"].get("start_delay_ms", 250))) / 1000.0)
        if rf_proc is not None and rf_proc.poll() is not None:
            diagnostics = stop_process(rf_proc)
            rf_proc = None
            raise HackRFError(f"HackRF exited during startup: {diagnostics}")
        go.touch()
        result, runner_diagnostics = _parse_runner_output(
            proc, int(case["rf"].get("runner_timeout_ms", 30000))
        )
        proc = None

        if direction == "tx":
            post_capture_ms = max(0, int(case["rf"].get("post_capture_ms", 250)))
            time.sleep(post_capture_ms / 1000.0)
            capture_target_reached = None
            if rf_proc is not None:
                sample_rate = int(case["rf"]["sample_rate_hz"])
                airtime_s = packet_airtime(
                    case, bytes.fromhex(case["payload_hex"]), sample_rate
                )
                target_samples = _capture_target_samples(case, airtime_s)
                capture_seconds = float(case["rf"].get("capture_seconds", 8))
                if capture_seconds > 0:
                    started = rx_started if rx_started is not None else time.monotonic()
                    deadline = started + capture_seconds
                else:
                    deadline = time.monotonic() + max(1.0, airtime_s + 1.0)
                capture_target_reached = _wait_for_capture_samples(
                    capture, rf_proc, target_samples, deadline
                )
            rf_diagnostics = stop_process(rf_proc)
            if capture_target_reached is not None:
                rf_diagnostics["capture_target_reached"] = capture_target_reached
            rf_proc = None
            capture_returncode = rf_diagnostics.get("returncode")
            if capture_returncode not in (0, None):
                error = f"HackRF capture failed with return code {capture_returncode}"
                analysis = {"ok": False, "error": error, "errors": [error]}
            elif capture.exists() and capture.stat().st_size:
                try:
                    analysis = _analyze_capture_with_timeout(
                        str(capture), case, int(case["rf"]["sample_rate_hz"]),
                        int(case["rf"].get("analysis_timeout_ms", 30000)),
                    )
                except HackRFError as exc:
                    analysis = {
                        "ok": False,
                        "error": str(exc),
                        "errors": [str(exc)],
                    }
                expected_payload = case.get("payload_hex")
                decoded_payload = analysis.get("payload_hex")
                if isinstance(expected_payload, bytes):
                    expected_payload = expected_payload.hex()
                if isinstance(decoded_payload, bytes):
                    decoded_payload = decoded_payload.hex()
                payload_matches = (
                    expected_payload is None
                    or str(decoded_payload).lower() == str(expected_payload).lower()
                )
                analysis["ok"] = bool(
                    analysis.get("payload_decoded") and payload_matches
                    and not analysis.get("errors")
                )
            else:
                analysis = {"ok": False, "error": "HackRF produced an empty capture"}
        else:
            rf_diagnostics = stop_process(rf_proc)
            rf_proc = None
            analysis = {
                "ok": True,
                "reference": "generated",
            }
            if store_iq:
                analysis["waveform"] = str(waveform)

        result["runner_diagnostics"] = runner_diagnostics
        result["hackrf"] = rf_diagnostics
        result["rf_analysis"] = analysis
        return result
    except Exception as exc:
        if proc is not None and proc.poll() is None:
            proc.kill()
            out, err = proc.communicate()
            result = {
                "operation_state": -999,
                "error": str(exc),
                "runner_diagnostics": {"stdout": out, "stderr": err},
            }
        else:
            result = {"operation_state": -999, "error": str(exc)}
        if rf_proc is not None:
            rf_diagnostics = stop_process(rf_proc)
            rf_proc = None
        result["hackrf"] = rf_diagnostics
        result["rf_analysis"] = analysis
        return result
    finally:
        if rf_proc is not None:
            stop_process(rf_proc)
        if proc is not None and proc.poll() is None:
            proc.kill()
            proc.communicate()
        if not store_iq:
            for iq_path in (capture, waveform):
                try:
                    iq_path.unlink()
                except FileNotFoundError:
                    pass


def read_iq(path: str):
    """Read HackRF's interleaved signed 8-bit I/Q format."""
    import numpy as np

    raw = np.fromfile(path, dtype=np.int8)
    raw = raw[: len(raw) // 2 * 2].astype(np.float32) / 128.0
    return raw[0::2] + 1j * raw[1::2]


def write_iq(path: str, samples, amplitude: float = 0.5) -> None:
    """Write complex samples in HackRF's interleaved signed 8-bit format."""
    import numpy as np

    samples = np.asarray(samples, dtype=np.complex64)
    if not len(samples):
        Path(path).write_bytes(b"")
        return
    peak = max(float(np.max(np.abs(samples))), 1e-9)
    scaled = samples / peak * (127.0 * amplitude)
    raw = np.empty(2 * len(scaled), dtype=np.int8)
    raw[0::2] = np.clip(np.rint(scaled.real), -128, 127).astype(np.int8)
    raw[1::2] = np.clip(np.rint(scaled.imag), -128, 127).astype(np.int8)
    raw.tofile(path)
