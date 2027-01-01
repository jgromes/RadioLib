"""Small, NumPy-only reference waveforms for the HIL tests.

The file format is the HackRF complex-baseband format: I and Q are alternating
signed int8 samples.  This module deliberately implements a reference, not a
complete radio receiver.  In particular, LoRa decoding is intended for the
explicit-header packets produced here (CRC-disabled packets are the normal
use case); unsupported or ambiguous captures are reported in ``errors``.

No radio hardware is needed.  The code is an original implementation using
the public CSS, NRZ, Hamming and diagonal-interleaving descriptions.
"""

import math
import os
import re

import numpy as np

from modem import normalize_crc


# ---------------------------------------------------------------------------
# Common utilities


class _DecodeError(Exception):
    pass


def _get(case, *names, default=None):
    for name in names:
        if name in case:
            return case[name]
    return default


def _integer(value, name, minimum=None, maximum=None):
    if isinstance(value, bool):
        value = int(value)
    try:
        result = int(value)
        numeric = float(value)
    except (TypeError, ValueError, OverflowError):
        raise ValueError("{} must be an integer".format(name))
    if not math.isfinite(numeric) or numeric != result:
        raise ValueError("{} must be an integer".format(name))
    if minimum is not None and result < minimum:
        raise ValueError("{} must be at least {}".format(name, minimum))
    if maximum is not None and result > maximum:
        raise ValueError("{} must be at most {}".format(name, maximum))
    return result


def _boolean(value, name):
    if isinstance(value, str):
        text = value.strip().lower()
        if text in ("1", "true", "yes", "on", "enabled"):
            return True
        if text in ("0", "false", "no", "off", "disabled", "auto"):
            return False if text != "auto" else None
        raise ValueError("{} must be boolean or auto".format(name))
    if value is None:
        return None
    return bool(value)


def _payload_bytes(payload):
    if not isinstance(payload, (bytes, bytearray, memoryview)):
        raise ValueError("payload must be bytes-like")
    return bytes(payload)


def _normalize_case(case):
    """Accept both a flat modem dictionary and the orchestrator's nested form."""
    if not isinstance(case, dict):
        return case
    nested = case.get("modem")
    if not isinstance(nested, dict):
        return case
    normalized = dict(case)
    normalized.update(nested)
    normalized["modem"] = nested.get("modem")
    rf = case.get("rf")
    if isinstance(rf, dict):
        aliases = {
            "leading_silence_ms": "tx_pre_roll_ms",
            "trailing_silence_ms": "tx_post_roll_ms",
            "amplitude": "tx_amplitude",
        }
        for target, source in aliases.items():
            if target not in normalized and source in rf:
                normalized[target] = rf[source]
    return normalized


def _sample_rate(value):
    return _integer(value, "sample_rate", 1)


def _silence_samples(case, sample_rate, which):
    sample_key = which + "_silence_samples"
    if sample_key in case:
        return _integer(case[sample_key], sample_key, 0)
    for key in (which + "_silence_s", which + "_silence_seconds"):
        if key in case:
            seconds = float(case[key])
            if seconds < 0 or not math.isfinite(seconds):
                raise ValueError(key + " must be a non-negative finite number")
            return max(1, int(round(seconds * sample_rate))) if seconds else 0
    key = which + "_silence_ms"
    if key in case:
        milliseconds = float(case[key])
        if milliseconds < 0 or not math.isfinite(milliseconds):
            raise ValueError(key + " must be a non-negative finite number")
        return max(1, int(round(milliseconds * sample_rate / 1000.0))) if milliseconds else 0
    # A short guard interval makes the file useful as a HackRF capture while
    # keeping small unit tests quick.
    return max(1, int(round(0.05 * sample_rate)))


def _amplitude(case):
    value = _get(case, "amplitude", "tx_amplitude", default=100.0)
    try:
        value = float(value)
    except (TypeError, ValueError):
        raise ValueError("amplitude must be numeric")
    if not math.isfinite(value) or value <= 0:
        raise ValueError("amplitude must be positive and finite")
    if value <= 1.0:
        value *= 127.0
    return min(120.0, value)


def _with_silence(signal, case, sample_rate):
    leading = _silence_samples(case, sample_rate, "leading")
    trailing = _silence_samples(case, sample_rate, "trailing")
    signal = np.asarray(signal, dtype=np.complex128)
    result = np.concatenate((
        np.zeros(leading, dtype=np.complex128),
        signal,
        np.zeros(trailing, dtype=np.complex128),
    ))
    return result, leading, trailing


def _write_hackrf(path, signal):
    path = os.fspath(path)
    parent = os.path.dirname(os.path.abspath(path))
    if parent:
        os.makedirs(parent, exist_ok=True)
    signal = np.asarray(signal)
    # -127 is used instead of -128 to keep rounding and clipping symmetric.
    i = np.clip(np.rint(signal.real), -127, 127).astype(np.int16)
    q = np.clip(np.rint(signal.imag), -127, 127).astype(np.int16)
    interleaved = np.empty(signal.size * 2, dtype=np.int8)
    interleaved[0::2] = i
    interleaved[1::2] = q
    with open(path, "wb") as stream:
        interleaved.tofile(stream)


def _read_hackrf(path):
    raw = np.fromfile(os.fspath(path), dtype=np.int8)
    if raw.size % 2:
        raise _DecodeError("HackRF capture has an odd number of bytes")
    if raw.size == 0:
        return np.empty(0, dtype=np.complex128)
    values = raw.astype(np.float64)
    return values[0::2] + 1j * values[1::2]


def _base_result(modem, sample_rate, iq, case):
    try:
        crc_enabled = normalize_crc(_get(case, "crc", default=False))["len"] > 0
    except ValueError:
        crc_enabled = False
    return {
        "modem": modem,
        "sample_rate": sample_rate,
        "samples": int(iq.size),
        "detected": False,
        "energy_detected": False,
        "sync_detected": False,
        "payload_decoded": False,
        "payload": b"",
        "payload_hex": "",
        "crc_enabled": crc_enabled,
        "crc_ok": None,
        "errors": [],
    }


def _active_region(iq, sample_rate):
    if iq.size == 0:
        return None
    dc = np.median(iq.real) + 1j * np.median(iq.imag)
    centered = iq - dc
    if not np.any(centered):
        return None

    # HackRF can emit a large one-block startup pulse.  Find sustained energy
    # bursts instead of letting that pulse define the demodulation window.
    block_size = max(16, int(round(sample_rate * 0.001)))
    full_blocks = centered.size // block_size
    if full_blocks:
        blocks = centered[:full_blocks * block_size].reshape(-1, block_size)
        rms = np.sqrt(np.mean(np.abs(blocks) ** 2, axis=1))
    else:
        rms = np.empty(0, dtype=np.float64)
    if centered.size % block_size:
        tail = centered[full_blocks * block_size:]
        rms = np.append(rms, np.sqrt(np.mean(np.abs(tail) ** 2)))
    if rms.size == 0:
        return 0, int(iq.size)

    noise = float(np.percentile(rms, 5))
    threshold = max(noise * 3.0, 1e-6)
    active = rms > threshold
    runs = []
    index = 0
    while index < active.size:
        if not active[index]:
            index += 1
            continue
        stop = index + 1
        while stop < active.size and active[stop]:
            stop += 1
        runs.append((index, stop))
        index = stop
    if not runs:
        return 0, int(iq.size)
    start, stop = max(
        runs,
        key=lambda run: (run[1] - run[0], float(np.sum(rms[run[0]:run[1]] - threshold))),
    )
    original_start = start * block_size
    region_start = original_start
    region_stop = min(int(iq.size), stop * block_size)

    # Refine the block boundary with a short moving-average envelope.
    energy = np.abs(centered[original_start:region_stop]) ** 2
    if energy.size:
        window = max(1, min(32, int(sample_rate // 100000), energy.size))
        if window > 1:
            envelope = np.sqrt(np.convolve(energy, np.ones(window) / window, mode="same"))
        else:
            envelope = np.sqrt(energy)
        indices = np.flatnonzero(envelope > max(noise * 2.0, 1e-6))
        if indices.size:
            region_start = original_start + int(indices[0])
            region_stop = min(region_stop, original_start + int(indices[-1]) + 1)
    return int(region_start), int(region_stop)


def _timing_offsets(spacing):
    """Return a small timing search without scanning millions of samples."""
    if not math.isfinite(spacing) or spacing <= 0:
        return range(-2, 3)
    full = int(math.ceil(spacing)) + 2
    if full <= 32:
        return range(-2, full + 1)
    offsets = {-2, -1, 0, 1, 2, full - 1, full}
    offsets.update(int(round(value)) for value in np.linspace(0, spacing, 8))
    return sorted(offsets)


def _interp_complex(samples, positions):
    """Linear interpolation with zero padding outside the capture."""
    positions = np.asarray(positions, dtype=np.float64)
    output = np.zeros(positions.shape, dtype=np.complex128)
    if samples.size == 0:
        return output
    valid = (positions >= 0) & (positions <= samples.size - 1)
    if not np.any(valid):
        return output
    p = positions[valid]
    left = np.floor(p).astype(np.int64)
    right = np.minimum(left + 1, samples.size - 1)
    fraction = p - left
    output[valid] = samples[left] * (1.0 - fraction) + samples[right] * fraction
    return output


def _bits_to_bytes(bits):
    bits = np.asarray(bits, dtype=np.uint8)
    if bits.size % 8:
        bits = np.pad(bits, (0, 8 - bits.size % 8))
    return np.packbits(bits, bitorder="big").tobytes()


def _bytes_to_bits(data):
    return np.unpackbits(np.frombuffer(data, dtype=np.uint8), bitorder="big").astype(np.uint8)


# ---------------------------------------------------------------------------
# CRC and whitening


def _crc16(data, initial=0x1D0F, polynomial=0x1021, final_xor=0xFFFF, width=16):
    mask = (1 << width) - 1
    crc = initial & mask
    polynomial &= mask
    for byte in data:
        crc ^= (byte << (width - 8)) & mask if width >= 8 else byte
        for _ in range(8):
            if crc & (1 << (width - 1)):
                crc = ((crc << 1) ^ polynomial) & mask
            else:
                crc = (crc << 1) & mask
    return (crc ^ final_xor) & mask


def _crc16_ccitt(data, initial=0x1D0F, final_xor=0xFFFF):
    return _crc16(data, initial=initial, polynomial=0x1021, final_xor=final_xor)


def _gfsk_crc(data, config):
    length = config["len"]
    if not length:
        return b""
    width = length * 8
    final_xor = (1 << width) - 1 if config["invert"] else 0
    value = _crc16(data, config["init"], config["poly"], final_xor, width)
    return value.to_bytes(length, "big")


def _gfsk_whiten_bits(bits, initial=0x01FF):
    """XOR a 9-bit x^9+x^5+1 sequence, with data bits MSB first.

    The LFSR output is X0 and X0 xor X5 feeds X8.  Whitening is symmetric,
    so the same function is used by TX and RX.  The preamble and sync word are
    intentionally not passed through this function.
    """
    state = int(initial) & 0x01FF
    if state == 0:
        state = 1
    output = np.empty(len(bits), dtype=np.uint8)
    for index, bit in enumerate(bits):
        output_bit = state & 1
        output[index] = (int(bit) & 1) ^ output_bit
        feedback = output_bit ^ ((state >> 5) & 1)
        state = (state >> 1) | (feedback << 8)
    return output


def _gfsk_whiten(data, initial=0x01FF):
    return _bits_to_bytes(_gfsk_whiten_bits(_bytes_to_bits(data), initial))


def _lora_whiten(data):
    """LoRa payload whitening (the public 0xff-seeded LFSR sequence)."""
    state = 0xFF
    output = bytearray()
    for byte in data:
        output.append(byte ^ state)
        feedback = ((state >> 7) ^ (state >> 5) ^ (state >> 4) ^ (state >> 3)) & 1
        state = ((state << 1) & 0xFF) | feedback
    return bytes(output)


def _lora_crc(payload):
    # LoRa's payload CRC uses CCITT with a zero seed and folds the final two
    # payload bytes into the result.  It is kept separate from the GFSK CRC.
    if not payload:
        return 0
    if len(payload) == 1:
        return payload[0]
    crc = _crc16_ccitt(payload[:-2], initial=0, final_xor=0)
    return crc ^ payload[-1] ^ (payload[-2] << 8)


# ---------------------------------------------------------------------------
# GFSK


def _parse_hex_bytes(value, name):
    if value is None:
        return b""
    if isinstance(value, (bytes, bytearray, memoryview)):
        return bytes(value)
    if isinstance(value, int):
        if value < 0:
            raise ValueError("{} cannot be negative".format(name))
        length = max(1, (value.bit_length() + 7) // 8)
        return value.to_bytes(length, "big")
    text = str(value).strip()
    if text.lower().startswith("0x"):
        text = text[2:]
    text = re.sub(r"[\s:,_-]", "", text)
    if not text:
        return b""
    if len(text) % 2:
        text = "0" + text
    try:
        return bytes.fromhex(text)
    except ValueError:
        raise ValueError("{} must be hexadecimal bytes".format(name))


def _gfsk_mode(case):
    value = case.get("packet_length_mode", case.get("packet_type", "variable"))
    if value in (0, "0", "fixed", "FIXED", "fixed_length"):
        return "fixed"
    if value in (1, "1", "variable", "VARIABLE", "variable_length"):
        return "variable"
    text = str(value).strip().lower().replace("-", "_")
    if text in ("fixed", "fixed_length"):
        return "fixed"
    if text in ("variable", "variable_length"):
        return "variable"
    raise ValueError("GFSK packet_length_mode must be fixed or variable")


def _gfsk_length(case, payload_length=None):
    value = case.get("packet_length", case.get("packet_length_bytes"))
    if value is None:
        value = case.get("max_packet_length")
    if value is None and case.get("payload_hex") is not None:
        value = len(_parse_hex_bytes(case["payload_hex"], "payload_hex"))
    if value is None:
        value = payload_length
    if value is None:
        return None
    return _integer(value, "packet_length", 1, 255)


def _gfsk_packet(case, payload):
    bit_rate = _integer(case.get("bit_rate"), "bit_rate", 1)
    deviation = _integer(case.get("frequency_deviation_hz"), "frequency_deviation_hz", 0)
    _integer(case.get("receiver_bandwidth_hz", 125000), "receiver_bandwidth_hz", 1)
    preamble_length = _integer(case.get("preamble_length", 16), "preamble_length", 0)
    sync = _parse_hex_bytes(case.get("sync_word_hex", "12ad"), "sync_word_hex")
    if len(sync) > 8:
        raise ValueError("GFSK sync word is limited to eight bytes")
    if len(payload) > 255:
        raise ValueError("GFSK variable-length payload is limited to 255 bytes")
    crc_config = normalize_crc(case.get("crc"))
    crc_enabled = crc_config["len"] > 0
    whitening = _boolean(case.get("whitening", False), "whitening") is True
    initial = _integer(case.get("whitening_initial", 0x01FF), "whitening_initial", 1, 0x1FF)

    preamble_byte = _integer(case.get("preamble_byte", 0x55), "preamble_byte", 0, 255)
    if _boolean(case.get("preamble_inverted", False), "preamble_inverted"):
        preamble_byte ^= 0xFF
    preamble = np.resize(_bytes_to_bits(bytes([preamble_byte])), preamble_length).astype(np.uint8)
    packet_mode = _gfsk_mode(case)
    if packet_mode == "fixed":
        fixed_length = _gfsk_length(case, len(payload))
        if fixed_length is None or fixed_length != len(payload) or not payload:
            raise ValueError("fixed GFSK packet_length must match a non-empty payload")
        body = payload
    else:
        maximum = _gfsk_length(case, len(payload))
        if maximum is not None and maximum < len(payload):
            raise ValueError("variable GFSK maximum packet length is smaller than the payload")
        body = bytes([len(payload)]) + payload
    if crc_enabled:
        body += _gfsk_crc(body, crc_config)
    if whitening:
        body = _gfsk_whiten(body, initial)
    bits = np.concatenate((preamble, _bytes_to_bits(sync), _bytes_to_bits(body)))
    return bits, bit_rate, deviation, sync, crc_enabled, whitening


def _gfsk_modulate(bits, sample_rate, bit_rate, deviation, amplitude):
    if bits.size == 0:
        return np.empty(0, dtype=np.complex128)
    count = max(1, int(math.ceil(bits.size * sample_rate / float(bit_rate))))
    sample_indices = np.arange(count, dtype=np.float64)
    bit_indices = np.minimum((sample_indices * bit_rate / sample_rate).astype(np.int64), bits.size - 1)
    frequency = deviation * (2.0 * bits[bit_indices].astype(np.float64) - 1.0)
    phase = 2.0 * np.pi * np.cumsum(frequency) / sample_rate
    return amplitude * np.exp(1j * phase)


def _make_gfsk(case, payload, sample_rate):
    bits, bit_rate, deviation, sync, crc_enabled, whitening = _gfsk_packet(case, payload)
    if deviation * 2 >= sample_rate:
        raise ValueError("frequency_deviation_hz must be below the Nyquist frequency")
    signal = _gfsk_modulate(bits, sample_rate, bit_rate, deviation, _amplitude(case))
    signal, leading, trailing = _with_silence(signal, case, sample_rate)
    metadata = {
        "packet_bits": int(bits.size),
        "preamble_bits": int(_integer(case.get("preamble_length", 16), "preamble_length", 0)),
        "sync_bytes": len(sync),
        "crc_enabled": crc_enabled,
        "whitening": whitening,
        "packet_length_mode": _gfsk_mode(case),
        "packet_length": _gfsk_length(case, len(payload)),
        "crc_length": normalize_crc(case.get("crc"))["len"],
        "leading_silence_samples": leading,
        "trailing_silence_samples": trailing,
    }
    return signal, metadata


def _find_pattern(bits, pattern):
    if pattern.size == 0 or bits.size < pattern.size:
        return np.empty(0, dtype=np.int64)
    # Binary correlation is exact for an exact pattern and avoids a Python
    # loop over every possible bit position.
    bits = bits.astype(np.int32)
    pattern = pattern.astype(np.int32)
    score = (np.correlate(bits, pattern, mode="valid") +
             np.correlate(1 - bits, 1 - pattern, mode="valid"))
    return np.flatnonzero(score == pattern.size)


def _gfsk_decode_at(iq, start, end, sample_rate, case):
    bit_rate = _integer(case.get("bit_rate"), "bit_rate", 1)
    sync = _parse_hex_bytes(case.get("sync_word_hex", "12ad"), "sync_word_hex")
    if not sync:
        raise _DecodeError("GFSK sync word is empty")
    preamble_length = _integer(case.get("preamble_length", 16), "preamble_length", 0)
    whitening = _boolean(case.get("whitening", False), "whitening") is True
    initial = _integer(case.get("whitening_initial", 0x01FF), "whitening_initial", 1, 0x1FF)
    crc_config = normalize_crc(case.get("crc"))
    crc_enabled = crc_config["len"] > 0
    crc_length = crc_config["len"]
    packet_mode = _gfsk_mode(case)
    fixed_length = _gfsk_length(case) if packet_mode == "fixed" else None
    if packet_mode == "fixed" and fixed_length is None:
        raise _DecodeError("GFSK fixed packet length is not configured")
    preamble_byte = _integer(case.get("preamble_byte", 0x55), "preamble_byte", 0, 255)
    if _boolean(case.get("preamble_inverted", False), "preamble_inverted"):
        preamble_byte ^= 0xFF
    expected_preamble = np.resize(_bytes_to_bits(bytes([preamble_byte])), preamble_length)
    sync_bits = _bytes_to_bits(sync)
    samples_per_bit = sample_rate / float(bit_rate)
    if samples_per_bit < 1.0:
        raise _DecodeError("sample_rate is too low for GFSK bit recovery")

    deviation = _integer(case.get("frequency_deviation_hz"), "frequency_deviation_hz", 0)
    if deviation <= 0:
        raise _DecodeError("GFSK frequency deviation must be nonzero for analysis")
    bit_samples = max(1, int(round(samples_per_bit)))
    time = np.arange(bit_samples, dtype=np.float64) / sample_rate
    window = np.hanning(bit_samples) if bit_samples > 1 else np.ones(1)
    positive_tone = np.exp(-2j * np.pi * deviation * time) * window
    negative_tone = np.exp(2j * np.pi * deviation * time) * window
    offsets = set(_timing_offsets(samples_per_bit))
    offsets.update(int(round(value)) for value in np.arange(-16, 17) * samples_per_bit)
    best = None

    # Correlate each complete bit with both deviation tones.  This is more
    # robust than single-sample phase decisions for weak int8 captures.
    for offset in sorted(offsets):
        bit_start = start + offset
        if bit_start < 0:
            continue
        max_bits = max(1, int((end - bit_start) / samples_per_bit) + 3)
        raw_bits = np.zeros(max_bits, dtype=np.uint8)
        for index in range(max_bits):
            position = int(round(bit_start + index * samples_per_bit))
            segment = iq[position:position + bit_samples]
            if segment.size < bit_samples:
                break
            positive_power = abs(np.dot(segment, positive_tone))
            negative_power = abs(np.dot(segment, negative_tone))
            raw_bits[index] = int(positive_power > negative_power)
        for inverted in (False, True):
            bits = 1 - raw_bits if inverted else raw_bits
            matches = _find_pattern(bits, sync_bits)
            for match in matches:
                match = int(match)
                for data_inverted in (False, True):
                    packet_bits = 1 - bits if data_inverted else bits
                    # A configured preamble must be present before the sync
                    # word; this rejects accidental sync patterns in noise.
                    preamble_score = 0
                    if preamble_length:
                        first = max(0, match - preamble_length)
                        actual = packet_bits[first:match]
                        if actual.size:
                            preamble_score = int(np.sum(actual == expected_preamble[-actual.size:]))
                        if preamble_score < max(0, preamble_length - 2):
                            continue
                    data_start = match + sync_bits.size
                    if data_start + 8 > packet_bits.size:
                        continue
                    data = packet_bits[data_start:]
                    if whitening:
                        data = _gfsk_whiten_bits(data, initial)
                    if packet_mode == "fixed":
                        length = fixed_length
                        total_bytes = length + crc_length
                        if total_bytes * 8 > data.size:
                            continue
                        decoded = _bits_to_bytes(data[:total_bytes * 8])
                        payload = decoded[:length]
                        crc_input = payload
                    else:
                        length = int(_bits_to_bytes(data[:8])[0])
                        total_bytes = 1 + length + crc_length
                        if total_bytes * 8 > data.size:
                            continue
                        decoded = _bits_to_bytes(data[:total_bytes * 8])
                        payload = decoded[1:1 + length]
                        crc_input = decoded[:1 + length]
                    crc_ok = None
                    if crc_enabled:
                        expected_crc = _gfsk_crc(crc_input, crc_config)
                        received_crc = decoded[-crc_length:]
                        crc_ok = expected_crc == received_crc
                    payload_matches = _payload_matches_case(
                        {"payload_hex": payload.hex()}, case
                    )
                    # Prefer the expected payload when CRC is disabled.
                    score = (
                        preamble_score + (1000 if crc_ok else 0)
                        + (10000 if payload_matches else 0)
                    )
                    candidate = (score, payload, crc_ok, match, offset, inverted, data_inverted)
                    if best is None or score > best[0]:
                        best = candidate
    if best is None:
        raise _DecodeError("GFSK sync word or complete packet not found")
    _, payload, crc_ok, match, offset, inverted, data_inverted = best
    return payload, crc_ok, {
        "sync_bit": int(match),
        "bit_offset": int(offset),
        "inverted": bool(inverted or data_inverted),
        "preamble_bits": preamble_length,
        "crc_enabled": crc_enabled,
        "packet_length_mode": packet_mode,
        "packet_length": fixed_length if packet_mode == "fixed" else length,
        "crc_length": crc_length,
    }


def _analyze_gfsk(iq, case, sample_rate, region_override=None):
    result = _base_result("gfsk", sample_rate, iq, case)
    region = _active_region(iq, sample_rate) if region_override is None else region_override
    if region is None:
        result["errors"].append("no non-zero IQ signal found")
        return result
    result["energy_detected"] = True
    result["signal_start"] = region[0]
    result["signal_end"] = region[1]
    try:
        payload, crc_ok, metadata = _gfsk_decode_at(iq, region[0], region[1], sample_rate, case)
        result.update(metadata)
        result["detected"] = True
        result["sync_detected"] = True
        result["crc_ok"] = crc_ok
        if crc_ok is False:
            result["payload_candidate"] = payload
            result["payload_candidate_hex"] = payload.hex()
            result["errors"].append("GFSK CRC mismatch")
        else:
            result["payload"] = payload
            result["payload_hex"] = payload.hex()
            result["payload_decoded"] = True
    except (_DecodeError, ValueError, IndexError) as error:
        result["errors"].append(str(error))
    return result


# ---------------------------------------------------------------------------
# LoRa CSS and packet coding


def _lora_coding_rate(value):
    if isinstance(value, str):
        match = re.fullmatch(r"\s*4\s*/\s*([5-8])\s*", value)
        if match:
            return int(match.group(1)) - 4
    number = _integer(value, "coding_rate")
    if 5 <= number <= 8:
        return number - 4
    if 1 <= number <= 4:
        return number
    raise ValueError("coding_rate must be 4/5, 4/6, 4/7, 4/8 (or 5..8)")


def _lora_sync_word(value):
    if isinstance(value, str):
        text = value.strip()
        try:
            number = int(text, 0)
        except ValueError:
            number = int(text, 16)
    else:
        number = _integer(value, "sync_word", 0)
    if number > 0xFF:
        # Accept the common 0xY4Z4 register representation as well as the
        # one-byte 0xYZ representation used by SX127x/LR11xx.
        number = ((number & 0xF000) >> 8) | ((number & 0x00F0) >> 4)
    if not 0 <= number <= 0xFF:
        raise ValueError("LoRa sync_word must fit in one byte")
    return number


def _lora_header_mode(case):
    value = case.get("header_mode", case.get("header_type", "explicit"))
    if value in (0, "0", "explicit", "EXPLICIT", "explicit_header"):
        return "explicit"
    if value in (1, "1", "implicit", "IMPLICIT", "implicit_header"):
        return "implicit"
    text = str(value).strip().lower().replace("-", "_")
    if text in ("explicit", "explicit_header"):
        return "explicit"
    if text in ("implicit", "implicit_header"):
        return "implicit"
    raise ValueError("LoRa header_mode must be explicit or implicit")


def _lora_payload_length(case):
    for key in ("packet_length", "implicit_length", "payload_length"):
        if case.get(key) is not None:
            return _integer(case[key], key, 0, 255)
    if case.get("payload_hex") is not None:
        return len(_parse_hex_bytes(case["payload_hex"], "payload_hex"))
    return None


def _lora_params(case, sample_rate):
    bandwidth = _integer(case.get("bandwidth_hz"), "bandwidth_hz", 1)
    sf = _integer(case.get("spreading_factor"), "spreading_factor", 5, 12)
    cr = _lora_coding_rate(case.get("coding_rate", 5))
    preamble = _integer(case.get("preamble_length", 8), "preamble_length", 0)
    sync = _lora_sync_word(case.get("sync_word", 0x12))
    crc = normalize_crc(case.get("crc"))["len"] > 0
    symbol_seconds = (1 << sf) / float(bandwidth)
    ldro_value = _get(case, "ldro", "ldro_enabled", "low_data_rate_optimize",
                      "low_data_rate_optimization", default=None)
    ldro = _boolean(ldro_value, "ldro")
    if ldro is None:
        ldro = symbol_seconds >= 0.016
    if sf < 7:
        ldro = False
    if bandwidth * 2 > sample_rate:
        raise ValueError("LoRa sample_rate must be at least twice bandwidth_hz")
    return {
        "bandwidth": bandwidth,
        "sf": sf,
        "cr": cr,
        "preamble": preamble,
        "sync": sync,
        "crc": crc,
        "implicit": _lora_header_mode(case) == "implicit",
        "payload_length": _lora_payload_length(case),
        "ldro": bool(ldro),
        "symbol_seconds": symbol_seconds,
        "symbols": 1 << sf,
        "sample_rate": sample_rate,
    }


def _lora_header_checksum(n0, n1, n2):
    # Five parity equations over the three header data nibbles (MSB first).
    bits = [(nibble >> shift) & 1 for nibble in (n0, n1, n2) for shift in (3, 2, 1, 0)]
    rows = (
        (1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0),
        (1, 0, 0, 0, 1, 1, 1, 0, 0, 0, 0, 1),
        (0, 1, 0, 0, 1, 0, 0, 1, 1, 0, 1, 0),
        (0, 0, 1, 0, 0, 1, 0, 1, 0, 1, 1, 1),
        (0, 0, 0, 1, 0, 0, 1, 0, 1, 1, 1, 1),
    )
    checksum = 0
    for row in rows:
        parity = 0
        for enabled, bit in zip(row, bits):
            parity ^= enabled & bit
        checksum = (checksum << 1) | parity
    return checksum


def _lora_header(payload_length, cr, has_crc):
    n0, n1 = payload_length >> 4, payload_length & 0xF
    n2 = (cr << 1) | int(has_crc)
    checksum = _lora_header_checksum(n0, n1, n2)
    return [n0, n1, n2, (checksum >> 4) & 1, checksum & 0xF]


def _hamming_encode(nibble, cr):
    # Semtech places the data nibble in the low four bits and parity above it.
    d = [(nibble >> shift) & 1 for shift in range(4)]
    p1 = d[0] ^ d[2] ^ d[3]
    p2 = d[0] ^ d[1] ^ d[3]
    p3 = d[0] ^ d[1] ^ d[2]
    p4 = d[0] ^ d[1] ^ d[2] ^ d[3]
    p5 = d[1] ^ d[2] ^ d[3]
    if cr == 1:
        bits = [p4] + d[::-1]
    elif cr == 2:
        bits = [p5, p3] + d[::-1]
    elif cr == 3:
        bits = [p2, p5, p3] + d[::-1]
    else:
        bits = [p1, p2, p5, p3] + d[::-1]
    value = 0
    for bit in bits:
        value = (value << 1) | bit
    return value


def _hamming_decode(codeword, cr):
    width = 4 + cr
    best_nibble = 0
    best_distance = width + 1
    ties = 0
    for nibble in range(16):
        distance = bin(codeword ^ _hamming_encode(nibble, cr)).count("1")
        if distance < best_distance:
            best_distance = distance
            best_nibble = nibble
            ties = 1
        elif distance == best_distance:
            ties += 1
    if best_distance == 0:
        return best_nibble, 0
    if best_distance == 1 and cr >= 3 and ties == 1:
        return best_nibble, 1
    return codeword & 0xF, -1


def _gray_to_binary(value):
    result = value
    shifted = value >> 1
    while shifted:
        result ^= shifted
        shifted >>= 1
    return result


def _binary_to_gray(value):
    return value ^ (value >> 1)


def _bytes_to_nibbles(data):
    result = []
    for byte in data:
        result.extend((byte & 0xF, byte >> 4))
    return result


def _nibbles_to_bytes(nibbles):
    output = bytearray()
    for index in range(0, len(nibbles), 2):
        low = nibbles[index] & 0xF
        high = nibbles[index + 1] & 0xF if index + 1 < len(nibbles) else 0
        output.append(low | (high << 4))
    return bytes(output)


def _interleave(nibbles, rows, width):
    nibbles = list(nibbles[:rows]) + [0xF] * max(0, rows - len(nibbles))
    codewords = [_hamming_encode(nibble, width - 4) for nibble in nibbles]
    symbols = []
    for bit_index in range(width):
        value = 0
        for output_bit in range(rows):
            row = (output_bit + bit_index) % rows
            value |= ((codewords[row] >> bit_index) & 1) << output_bit
        symbols.append(value)
    return symbols


def _deinterleave(symbols, rows, width):
    codewords = []
    for row in range(rows):
        codeword = 0
        for bit_index in range(width):
            output_bit = (row - bit_index) % rows
            bit = (symbols[bit_index] >> output_bit) & 1
            codeword |= bit << bit_index
        codewords.append(codeword)
    return codewords


def _lora_map(values, sf, reduced):
    mapped = []
    for value in values:
        binary = _gray_to_binary(value)
        if reduced:
            mapped.append((binary * 4 + 1) % (1 << sf))
        else:
            mapped.append((binary + 1) % (1 << sf))
    return mapped


def _lora_unmap(values, sf, reduced):
    result = []
    for value in values:
        if reduced:
            value = int(value) // 4
        else:
            value = (int(value) - 1) % (1 << sf)
        result.append(_binary_to_gray(value))
    return result


def _lora_data_symbols(payload, params):
    sf, cr, ldro = params["sf"], params["cr"], params["ldro"]
    low_sf = sf < 7
    if low_sf:
        ldro = False
    has_crc = params["crc"]
    payload = bytes(payload)
    crc_bytes = _lora_crc(payload).to_bytes(2, "little") if has_crc else b""
    # Only the payload itself is whitened, not CRC or padding bytes.
    data = _lora_whiten(payload) + crc_bytes
    first_rows = sf if low_sf else sf - 2
    if params["implicit"]:
        # The first block still has eight symbols, but carries payload nibbles
        # instead of the five-nibble explicit header.
        header_offset = 0 if low_sf else 2
    else:
        header_offset = 5 if low_sf else 7
    numerator = 2 * len(payload) - sf + header_offset + 4 * int(has_crc)
    denominator = sf - 2 * int(ldro)
    blocks = max(0, int(math.ceil(numerator / denominator))) if numerator > 0 else 0
    symbol_count = 8 + (4 + cr) * blocks
    nibble_count = first_rows + blocks * denominator
    data_w = bytearray(data)
    while len(data_w) * 2 < nibble_count:
        data_w.append(0xFF)
    data_nibbles = _bytes_to_nibbles(data_w)
    if len(data_nibbles) < nibble_count:
        data_nibbles.extend([0xF] * (nibble_count - len(data_nibbles)))

    if params["implicit"]:
        all_nibbles = data_nibbles
    else:
        header = _lora_header(len(payload), cr, has_crc)
        all_nibbles = header + data_nibbles
    interleaved = _interleave(all_nibbles[:first_rows], first_rows, 8)
    rows = denominator
    width = 4 + cr
    for start in range(first_rows, len(all_nibbles) - rows + 1, rows):
        interleaved.extend(_interleave(all_nibbles[start:start + rows], rows, width))

    # SF7+ uses reduced-rate header mapping; SF5/SF6 use full-SF mapping.
    symbols = _lora_map(interleaved[:8], sf, not low_sf)
    symbols.extend(_lora_map(interleaved[8:symbol_count], sf, ldro))
    return symbols, len(data_nibbles), max(0, sf - 7)


def _lora_frequency(t, symbol, params, down=False):
    sf, bandwidth = params["sf"], params["bandwidth"]
    count = 1 << sf
    symbol_seconds = params["symbol_seconds"]
    phase = (t / symbol_seconds + symbol / count) % 1.0
    if down:
        return bandwidth * (0.5 - phase)
    return bandwidth * (phase - 0.5)


def _lora_modulate(segments, params, amplitude):
    """Modulate (value, duration, down) segments with continuous phase."""
    sample_rate = params["sample_rate"]
    durations = [float(segment[1]) for segment in segments]
    boundaries = [0]
    elapsed = 0.0
    for duration in durations:
        elapsed += duration * params["symbol_seconds"]
        boundaries.append(int(round(elapsed * sample_rate)))
    frequencies = []
    elapsed_seconds = 0.0
    for segment, start, stop in zip(segments, boundaries[:-1], boundaries[1:]):
        value, _, down = segment
        indices = np.arange(start, stop, dtype=np.int64)
        local_time = indices / sample_rate - elapsed_seconds
        frequencies.append(_lora_frequency(local_time, value, params, bool(down)))
        elapsed_seconds += float(segment[1]) * params["symbol_seconds"]
    if not frequencies:
        return np.empty(0, dtype=np.complex128)
    frequency = np.concatenate(frequencies)
    phase = 2.0 * np.pi * np.cumsum(frequency) / sample_rate
    return amplitude * np.exp(1j * phase)


def _make_lora(case, payload, sample_rate):
    params = _lora_params(case, sample_rate)
    if params["implicit"]:
        if not payload:
            raise ValueError("implicit LoRa header mode requires a non-empty payload")
        if params["payload_length"] is None:
            params["payload_length"] = len(payload)
        elif params["payload_length"] != len(payload):
            raise ValueError("implicit LoRa packet length must match the payload")
    data_symbols, _, _ = _lora_data_symbols(payload, params)
    sync = params["sync"]
    sync_symbols = [((sync >> 4) & 0xF) * 8, (sync & 0xF) * 8]
    segments = [(0, 1, False)] * params["preamble"]
    segments.extend((value, 1, False) for value in sync_symbols)
    # Two full downchirps and a quarter downchirp form the SFD.
    segments.append((0, 2.25, True))
    if params["sf"] < 7:
        # Fine sync uses the Gray-offset chirp value 1, not a base up-chirp.
        segments.extend([(1, 1, False), (1, 1, False)])
    segments.extend((value, 1, False) for value in data_symbols)
    signal = _lora_modulate(segments, params, _amplitude(case))
    signal, leading, trailing = _with_silence(signal, case, sample_rate)
    metadata = {
        "ldro": params["ldro"],
        "header_mode": "implicit" if params["implicit"] else "explicit",
        "payload_length": params["payload_length"],
        "data_symbols": len(data_symbols),
        "leading_silence_samples": leading,
        "trailing_silence_samples": trailing,
        "sync_symbols": sync_symbols,
        "fine_sync_symbols": [1, 1] if params["sf"] < 7 else [],
    }
    return signal, metadata, params


def _demod_lora_symbol(iq, start, params, down=False, integrated=False, cfo_hz=0.0):
    sf = params["sf"]
    count = params["symbols"]
    bandwidth = params["bandwidth"]
    symbol_seconds = params["symbol_seconds"]
    sample_rate = params["sample_rate"]
    if sf < 7 and integrated:
        # At SF5/SF6 the symbol is short and timing/quantization errors can
        # move a chip-boundary FFT peak by one bin.  Dechirp all samples and
        # integrate each chip before the FFT to recover the header reliably.
        symbol_samples = max(1, int(round(symbol_seconds * sample_rate)))
        positions = start + np.arange(symbol_samples, dtype=np.float64)
        received = _interp_complex(iq, positions)
        t = np.arange(symbol_samples, dtype=np.float64) / sample_rate
        phase = np.pi * bandwidth / symbol_seconds * (t * t - symbol_seconds * t)
        received *= np.exp((1j if down else -1j) * phase)
        if cfo_hz:
            received *= np.exp(-2j * np.pi * cfo_hz * t)
        boundaries = np.rint(np.linspace(0, symbol_samples, count + 1)).astype(np.int64)
        sums = np.add.reduceat(received, boundaries[:-1])
        chip_values = sums / np.diff(boundaries)
        spectrum = np.abs(np.fft.fft(chip_values))
    else:
        # One sample per chip is sufficient for the FFT and avoids a large,
        # oversampled FFT when HackRF's sample rate is much higher than BW.
        # Sample at chip boundaries.  At a cyclic-chirp wrap the continuous-time
        # phase is discontinuous by a constant; chip-center sampling can therefore
        # smear the FFT peak, while boundary sampling preserves the tone bin.
        t = np.arange(count, dtype=np.float64) * symbol_seconds / count
        positions = start + t * sample_rate
        received = _interp_complex(iq, positions)
        phase = np.pi * bandwidth / symbol_seconds * (t * t - symbol_seconds * t)
        if cfo_hz:
            received = received * np.exp(-2j * np.pi * cfo_hz * t)
        reference = np.exp((-1j if down else 1j) * phase)
        spectrum = np.abs(np.fft.fft(received * np.conj(reference)))
    peak = int(np.argmax(spectrum))
    ratio = float(spectrum[peak] / (np.sum(spectrum) + 1e-12))
    return peak, ratio


def _lora_header_from_symbols(symbols, params):
    sf = params["sf"]
    low_sf = sf < 7
    values = _lora_unmap(symbols, sf, not low_sf)
    codewords = _deinterleave(values, sf if low_sf else sf - 2, 8)
    nibbles = []
    errors = 0
    for codeword in codewords:
        nibble, status = _hamming_decode(codeword, 4)
        nibbles.append(nibble)
        if status < 0:
            errors += 1
    if len(nibbles) < 5 or errors:
        raise _DecodeError("LoRa header FEC/checksum failed")
    n0, n1, n2, n3, n4 = nibbles[:5]
    expected = _lora_header_checksum(n0, n1, n2)
    received = ((n3 & 1) << 4) | (n4 & 0xF)
    if expected != received:
        raise _DecodeError("LoRa explicit-header checksum mismatch")
    length = (n0 << 4) | n1
    cr = n2 >> 1
    if not 1 <= cr <= 4:
        raise _DecodeError("LoRa header contains an invalid coding rate")
    return length, cr, bool(n2 & 1), nibbles[5:], errors


def _decode_lora_at(iq, start, params, integrated=False, cfo_hz=0.0):
    sf = params["sf"]
    preamble = params["preamble"]
    symbol_samples = params["symbol_seconds"] * params["sample_rate"]
    extra_sync = 2 if params["sf"] < 7 else 0
    data_start = start + (preamble + 2 + 2.25 + extra_sync) * symbol_samples
    demod_ratios = []

    def demod(position):
        peak, ratio = _demod_lora_symbol(
            iq, position, params, integrated=integrated, cfo_hz=cfo_hz
        )
        demod_ratios.append(ratio)
        return peak

    if params["implicit"]:
        length = params["payload_length"]
        if length is None or length <= 0:
            raise _DecodeError("implicit LoRa header mode requires a configured payload length")
        cr = params["cr"]
        has_crc = params["crc"]
        low_sf = sf < 7
        total_nibbles = 2 * length + (4 if has_crc else 0)
        first_rows = sf if low_sf else sf - 2
        first_symbols = [demod(data_start + i * symbol_samples) for i in range(8)]
        values = _lora_unmap(first_symbols, sf, not low_sf)
        codewords = _deinterleave(values, first_rows, 8)
        nibbles = []
        fec_errors = 0
        for codeword in codewords:
            nibble, status = _hamming_decode(codeword, 4)
            nibbles.append(nibble)
            if status < 0:
                fec_errors += 1
        extra = nibbles[:min(len(nibbles), total_nibbles)]
        remaining_count = total_nibbles - len(extra)
        rows = sf - 2 if params["ldro"] else sf
        width = 4 + cr
        block_count = (remaining_count + rows - 1) // rows
        nibbles = list(extra)
        for block in range(block_count):
            first = 8 + block * width
            symbols = [demod(data_start + (first + i) * symbol_samples) for i in range(width)]
            values = _lora_unmap(symbols, sf, params["ldro"])
            codewords = _deinterleave(values, rows, width)
            for codeword in codewords:
                nibble, status = _hamming_decode(codeword, cr)
                nibbles.append(nibble)
                if status < 0:
                    fec_errors += 1
        if len(nibbles) < total_nibbles:
            raise _DecodeError("LoRa capture ends before the complete packet")
        decoded = _nibbles_to_bytes(nibbles[:total_nibbles])
        payload = _lora_whiten(decoded[:length])
        crc_ok = None
        if has_crc:
            received_crc = int.from_bytes(decoded[length:length + 2], "little")
            crc_ok = received_crc == _lora_crc(payload)
        return payload, crc_ok, has_crc, {
            "header_length": length,
            "header_coding_rate": cr + 4,
            "header_crc": has_crc,
            "header_mode": "implicit",
            "fec_errors": int(fec_errors),
            "data_start": float(data_start),
            "demod_quality": float(sum(demod_ratios) / len(demod_ratios)) if demod_ratios else 0.0,
        }

    header_symbols = [demod(data_start + i * symbol_samples) for i in range(8)]
    length, cr, has_crc, extra, header_errors = _lora_header_from_symbols(header_symbols, params)
    total_nibbles = 2 * length + (4 if has_crc else 0)
    # The first block is padded to SF-2 codewords.  Only nibbles belonging to
    # the actual payload/CRC are carried into the payload byte stream.
    extra = extra[:min(len(extra), total_nibbles)]
    remaining_count = total_nibbles - len(extra)
    if remaining_count < 0:
        raise _DecodeError("LoRa header payload length is inconsistent")
    rows = sf - 2 if params["ldro"] else sf
    width = 4 + cr
    block_count = (remaining_count + rows - 1) // rows
    nibbles = list(extra)
    fec_errors = header_errors
    for block in range(block_count):
        first = 8 + block * width
        symbols = [demod(data_start + (first + i) * symbol_samples) for i in range(width)]
        values = _lora_unmap(symbols, sf, params["ldro"])
        codewords = _deinterleave(values, rows, width)
        for codeword in codewords:
            nibble, status = _hamming_decode(codeword, cr)
            nibbles.append(nibble)
            if status < 0:
                fec_errors += 1
    if len(nibbles) < total_nibbles:
        raise _DecodeError("LoRa capture ends before the complete packet")
    nibbles = nibbles[:total_nibbles]
    decoded = _nibbles_to_bytes(nibbles)
    payload = _lora_whiten(decoded[:length])
    crc_ok = None
    if has_crc:
        received_crc = int.from_bytes(decoded[length:length + 2], "little")
        crc_ok = received_crc == _lora_crc(payload)
    return payload, crc_ok, has_crc, {
        "header_length": length,
        "header_coding_rate": cr + 4,
        "header_crc": has_crc,
        "header_mode": "explicit",
        "fec_errors": int(fec_errors),
        "data_start": float(data_start),
        "demod_quality": float(sum(demod_ratios) / len(demod_ratios)) if demod_ratios else 0.0,
    }


def _demod_lora_symbol_batch(iq, starts, symbol_index, params, cfo_hz=0.0):
    """Demodulate one symbol offset for many candidate start positions."""
    starts = np.asarray(starts, dtype=np.float64).reshape(-1)
    if starts.size == 0:
        return np.empty(0, dtype=np.int64), np.empty(0, dtype=np.float64)
    count = params["symbols"]
    bandwidth = params["bandwidth"]
    symbol_seconds = params["symbol_seconds"]
    sample_rate = params["sample_rate"]
    symbol_samples = symbol_seconds * sample_rate
    t = np.arange(count, dtype=np.float64) * symbol_seconds / count
    positions = (
        starts[:, None]
        + symbol_index * symbol_samples
        + t[None, :] * sample_rate
    )
    received = _interp_complex(iq, positions)
    phase = np.pi * bandwidth / symbol_seconds * (t * t - symbol_seconds * t)
    if cfo_hz:
        received = received * np.exp(-2j * np.pi * cfo_hz * t)[None, :]
    reference = np.exp(1j * phase)
    spectrum = np.abs(np.fft.fft(received * np.conj(reference)[None, :], axis=1))
    peaks = np.argmax(spectrum, axis=1)
    ratios = spectrum[np.arange(starts.size), peaks] / (np.sum(spectrum, axis=1) + 1e-12)
    return peaks, ratios


def _lora_candidate_starts(iq, region, params, integrated=False, cfo_hz=0.0):
    start = region[0]
    chip_samples = params["sample_rate"] / params["bandwidth"]
    # Include a small envelope-search radius as well as chip-level offsets.
    # The radius covers a block-boundary error without scanning the capture.
    radius = max(4.0 * chip_samples, params["sample_rate"] / 1000.0)
    step = max(1.0, chip_samples)
    offsets = set(_timing_offsets(chip_samples))
    offsets.update(int(round(value)) for value in np.arange(-radius, radius + step, step))
    candidates = np.asarray(
        sorted(set(max(0, start + int(offset)) for offset in offsets)),
        dtype=np.int64,
    )
    preamble_count = min(params["preamble"], 8)
    sync = params["sync"]
    expected_sync = [((sync >> 4) & 0xF) * 8, (sync & 0xF) * 8]
    symbol_samples = params["symbol_seconds"] * params["sample_rate"]
    tolerance = 1 if params["sf"] < 7 or cfo_hz else 0

    def sync_hit(values, target):
        distance = np.minimum(
            (values - target) % params["symbols"],
            (target - values) % params["symbols"],
        )
        return distance <= tolerance

    # Sync symbols reject almost all wrong timing offsets before the more
    # expensive preamble demodulation.  This is equivalent to the scalar search,
    # but lets NumPy process the candidate positions in batches.
    sync_hits = np.zeros(candidates.size, dtype=np.int64)
    sync_hit_rows = []
    sync_ratio_rows = []
    for index, expected in enumerate(expected_sync):
        if integrated:
            peaks = []
            ratios = []
            for candidate in candidates:
                peak, ratio = _demod_lora_symbol(
                    iq, candidate + (params["preamble"] + index) * symbol_samples,
                    params, integrated=True, cfo_hz=cfo_hz,
                )
                peaks.append(peak)
                ratios.append(ratio)
            peaks = np.asarray(peaks)
            ratios = np.asarray(ratios)
        else:
            peaks, ratios = _demod_lora_symbol_batch(
                iq, candidates, params["preamble"] + index, params, cfo_hz=cfo_hz
            )
        hits = sync_hit(peaks, expected) | sync_hit(peaks, (-expected) % params["symbols"])
        sync_hits += hits.astype(np.int64)
        sync_hit_rows.append(hits)
        sync_ratio_rows.append(ratios)

    possible = np.flatnonzero(sync_hits > 0)
    if possible.size == 0:
        return []
    possible_candidates = candidates[possible]
    preamble_peaks = []
    preamble_ratios = []
    for index in range(preamble_count):
        if integrated:
            peaks = []
            ratios = []
            for candidate in possible_candidates:
                peak, ratio = _demod_lora_symbol(
                    iq, candidate + index * symbol_samples, params,
                    integrated=True, cfo_hz=cfo_hz,
                )
                peaks.append(peak)
                ratios.append(ratio)
            preamble_peaks.append(np.asarray(peaks))
            preamble_ratios.append(np.asarray(ratios))
        else:
            peaks, ratios = _demod_lora_symbol_batch(
                iq, possible_candidates, index, params, cfo_hz=cfo_hz
            )
            preamble_peaks.append(peaks)
            preamble_ratios.append(ratios)

    scored = []
    for row, candidate_index in enumerate(possible):
        score = 0.0
        preamble_hits = 0
        for index in range(preamble_count):
            hit = preamble_peaks[index][row] == 0
            preamble_hits += int(hit)
            score += float(hit) + float(preamble_ratios[index][row])
        for index in range(len(expected_sync)):
            hit = sync_hit_rows[index][candidate_index]
            score += float(hit) + float(sync_ratio_rows[index][candidate_index])
        average = score / max(1, preamble_count + 2)
        # Do not let a chance header checksum turn noise into a successful
        # decode.  A real reference preamble has both a zero-bin run and sync
        # symbols; allow one missed preamble symbol for a noisy capture.
        if average < 0.20:
            continue
        if preamble_count and preamble_hits < max(1, preamble_count // 2):
            continue
        scored.append((average, int(candidates[candidate_index])))
    scored.sort(reverse=True)
    return [candidate for _, candidate in scored[:5]]


def _lora_cfo_estimate(iq, region, params):
    """Estimate CFO from the consistent peak of the preamble symbols."""
    count = params["symbols"]
    symbol_samples = params["symbol_seconds"] * params["sample_rate"]
    peaks = [
        _demod_lora_symbol(iq, region[0] + index * symbol_samples, params)[0]
        for index in range(max(1, min(params["preamble"], 8)))
    ]
    peak = int(np.median(peaks))
    signed = (peak + count // 2) % count - count // 2
    if signed == 0:
        return 0.0
    return signed * params["bandwidth"] / count


def _analyze_lora(iq, case, sample_rate, region_override=None):
    result = _base_result("lora", sample_rate, iq, case)
    try:
        params = _lora_params(case, sample_rate)
    except ValueError as error:
        result["errors"].append(str(error))
        return result
    region = _active_region(iq, sample_rate) if region_override is None else region_override
    if region is None:
        result["errors"].append("no non-zero IQ signal found")
        return result
    result["energy_detected"] = True
    result["signal_start"] = region[0]
    result["signal_end"] = region[1]
    errors = []
    best = None
    fallback = None
    expected_payload = case.get("payload_hex")
    modes = (False, True) if params["sf"] < 7 else (False,)

    def run_pass(integrated_values, cfo_hz):
        nonlocal best, fallback
        for integrated in integrated_values:
            candidates = _lora_candidate_starts(
                iq, region, params, integrated=integrated, cfo_hz=cfo_hz
            )
            if candidates:
                result["detected"] = True
                result["sync_detected"] = True
            for start in candidates:
                # A half-chip refinement is useful when the envelope threshold moved
                # by a fraction of a chip.  Keep the search small for SF12 captures.
                chip = params["sample_rate"] / params["bandwidth"]
                for adjustment in (0.0, -chip / 2.0, chip / 2.0):
                    try:
                        payload, crc_ok, has_crc, metadata = _decode_lora_at(
                            iq, start + adjustment, params,
                            integrated=integrated, cfo_hz=cfo_hz
                        )
                        if has_crc and not crc_ok:
                            result["crc_enabled"] = True
                            result["crc_ok"] = False
                            result["payload_candidate"] = payload
                            result["payload_candidate_hex"] = payload.hex()
                            raise _DecodeError("LoRa payload CRC mismatch")
                        if params["crc"] != has_crc:
                            raise _DecodeError("LoRa header CRC setting differs from case")
                        if metadata["fec_errors"]:
                            raise _DecodeError("LoRa payload contains uncorrectable FEC errors")
                        success = dict(result)
                        success.update(metadata)
                        success["payload"] = payload
                        success["payload_hex"] = payload.hex()
                        success["payload_decoded"] = True
                        success["crc_ok"] = crc_ok
                        success["crc_enabled"] = has_crc
                        success["sync_detected"] = True
                        success["ldro"] = params["ldro"]
                        success["cfo_hz"] = cfo_hz
                        success.pop("payload_candidate", None)
                        success.pop("payload_candidate_hex", None)
                        quality = metadata["demod_quality"]
                        if _payload_matches_case(success, case):
                            if best is None or quality > best[0]:
                                best = (quality, success)
                            if expected_payload is not None:
                                # The configured payload, FEC, and CRC checks are
                                # sufficient; do not search lower-quality candidates.
                                return True
                        elif fallback is None or quality > fallback[0]:
                            fallback = (quality, success)
                    except (_DecodeError, ValueError, IndexError) as error:
                        errors.append(str(error))
        return False

    # Low-SF captures get both demodulation paths.  A valid FEC result alone is
    # not enough when two timing offsets decode differently, so retain the
    # successful candidate with the strongest average demodulation peak.
    run_pass(modes, 0.0)
    if best is None:
        cfo_hz = _lora_cfo_estimate(iq, region, params)
        candidates = [-50000.0, -30000.0, -20000.0, -10000.0,
                      10000.0, 20000.0, 30000.0, 50000.0]
        if cfo_hz and abs(cfo_hz) <= 50000.0:
            candidates.insert(0, cfo_hz)
        for candidate in candidates:
            run_pass(modes, candidate)
            if best is not None:
                break
    if best is not None:
        return best[1]
    if fallback is not None:
        return fallback[1]
    result["errors"].extend(errors[:4])
    if not result["errors"]:
        result["errors"].append("LoRa preamble, sync word, or packet header not found")
    return result


# ---------------------------------------------------------------------------
# Capture-region retries


def _expected_packet_window(case, sample_rate):
    """Return the nominal on-air sample window, or None if unavailable."""
    rf = case.get("rf")
    if isinstance(rf, dict) and "start_delay_ms" in rf:
        delay_value = rf["start_delay_ms"]
    elif "start_delay_ms" in case:
        delay_value = case["start_delay_ms"]
    elif "leading_silence_ms" in case:
        delay_value = case["leading_silence_ms"]
    else:
        return None
    try:
        delay_ms = float(delay_value)
        if not math.isfinite(delay_ms) or delay_ms <= 0:
            return None
        payload = _parse_hex_bytes(case.get("payload_hex", ""), "payload_hex")
        airtime_s = packet_airtime(case, payload, sample_rate)
    except (_DecodeError, TypeError, ValueError, IndexError, OverflowError):
        return None
    start = delay_ms * sample_rate / 1000.0
    return start, start + airtime_s * sample_rate


def _alternate_regions(iq, sample_rate, case):
    """Return sustained-energy regions around the expected HIL packet."""
    rf = case.get("rf")
    if isinstance(rf, dict) and "start_delay_ms" in rf:
        delay_value = rf["start_delay_ms"]
    elif "start_delay_ms" in case:
        delay_value = case["start_delay_ms"]
    elif "leading_silence_ms" in case:
        delay_value = case["leading_silence_ms"]
    else:
        return []
    try:
        delay_ms = float(delay_value)
    except (TypeError, ValueError, OverflowError):
        return []
    if not math.isfinite(delay_ms) or delay_ms <= 0:
        return []

    block_size = max(16, int(round(sample_rate * 0.001)))
    delay_samples = int(round(delay_ms * sample_rate / 1000.0))
    search_start = max(0, delay_samples - 50 * block_size)
    quiet_start = max(0, delay_samples // 5)
    quiet_stop = min(iq.size, max(quiet_start + block_size, delay_samples * 3 // 5))

    def block_rms(start, stop):
        count = (stop - start) // block_size
        if count <= 0:
            return np.empty(0, dtype=np.float64)
        blocks = iq[start:start + count * block_size].reshape(count, block_size)
        return np.sqrt(np.mean(np.abs(blocks) ** 2, axis=1))

    quiet_rms = block_rms(quiet_start, quiet_stop)
    search_rms = block_rms(search_start, iq.size)
    if search_rms.size < 2:
        return []
    noise = float(np.median(quiet_rms)) if quiet_rms.size else 0.0
    if not math.isfinite(noise) or noise <= 0:
        noise = float(np.percentile(search_rms, 5))

    regions = []
    seen = set()
    for factor in (1.5, 1.2, 2.0, 1.1, 1.05):
        active = search_rms > max(noise * factor, 1e-6)
        runs = []
        index = 0
        while index < active.size:
            if not active[index]:
                index += 1
                continue
            stop = index + 1
            while stop < active.size and active[stop]:
                stop += 1
            if stop - index >= 2:
                runs.append((index, stop))
            index = stop
        runs.sort(key=lambda run: run[1] - run[0], reverse=True)
        for start, stop in runs[:4]:
            region = (
                search_start + start * block_size,
                min(iq.size, search_start + stop * block_size),
            )
            if region not in seen:
                seen.add(region)
                regions.append(region)
    return regions


def _payload_matches_case(result, case):
    expected = case.get("payload_hex")
    if expected is None:
        return True
    actual = result.get("payload_hex", "")
    if isinstance(expected, bytes):
        expected = expected.hex()
    if isinstance(actual, bytes):
        actual = actual.hex()
    return str(actual).lower() == str(expected).lower()


def _analysis_rank(result, case):
    matches = bool(result.get("payload_decoded") and _payload_matches_case(result, case))
    return (
        int(matches),
        int(bool(result.get("payload_decoded"))),
        int(bool(result.get("sync_detected"))),
        int(bool(result.get("detected"))),
        int(bool(result.get("energy_detected"))),
        -len(result.get("errors", [])),
    )


def _analyze_with_regions(iq, case, sample_rate, analyzer):
    initial = _active_region(iq, sample_rate)
    alternates = _alternate_regions(iq, sample_rate, case) if initial is not None else []
    if not alternates:
        return analyzer(iq, case, sample_rate)

    block_size = max(16, int(round(sample_rate * 0.001)))
    suspicious = initial[0] == 0 and (
        initial[1] == iq.size or initial[1] - initial[0] <= 2 * block_size
    )
    regions = alternates + [initial] if suspicious else [initial] + alternates
    unique_regions = []
    seen = set()
    for region in regions:
        if region not in seen:
            seen.add(region)
            unique_regions.append(region)

    window = _expected_packet_window(case, sample_rate)
    if window is not None:
        expected_start, expected_end = window

        def overlap(region):
            start, stop = region
            return max(
                0.0, min(stop, expected_end) - max(start, expected_start)
            )

        def region_key(region):
            start, stop = region
            return (-overlap(region), abs(start - expected_start), -(stop - start), start)

        first_overlap = overlap(unique_regions[0])
        best_overlap = max(overlap(region) for region in unique_regions)
        if suspicious or best_overlap > first_overlap * 1.5:
            # Avoid spending the watchdog budget on a noise region when another
            # region clearly covers more of the expected packet.
            unique_regions.sort(key=region_key)

    best = None
    for index, region in enumerate(unique_regions, 1):
        try:
            result = analyzer(iq, case, sample_rate, region_override=region)
        except (_DecodeError, ValueError, TypeError, IndexError, OverflowError) as error:
            result = _base_result(str(case.get("modem", "unknown")), sample_rate, iq, case)
            result["errors"].append(str(error))
        result["regions_attempted"] = index
        result["analysis_region"] = [int(region[0]), int(region[1])]
        if result.get("payload_decoded") and _payload_matches_case(result, case):
            return result
        rank = _analysis_rank(result, case)
        if best is None or rank > best[0]:
            best = (rank, result)
    if best is not None:
        best[1]["regions_attempted"] = len(unique_regions)
        return best[1]
    return analyzer(iq, case, sample_rate, region_override=initial)


# ---------------------------------------------------------------------------
# Public API


def packet_airtime(case: dict, payload: bytes, sample_rate: int) -> float:
    """Return the on-air packet duration in seconds for a HIL case."""
    if not isinstance(case, dict):
        raise ValueError("case must be a dictionary")
    case = _normalize_case(case)
    payload = _payload_bytes(payload)
    sample_rate = _sample_rate(sample_rate)
    modem = str(case.get("modem", "")).lower()
    if modem == "lora":
        params = _lora_params(case, sample_rate)
        symbols, _, _ = _lora_data_symbols(payload, params)
        extra_sync = 2 if params["sf"] < 7 else 0
        symbol_count = params["preamble"] + 2 + 2.25 + extra_sync + len(symbols)
        return float(symbol_count * params["symbol_seconds"])
    if modem == "gfsk":
        bits, bit_rate, _, _, _, _ = _gfsk_packet(case, payload)
        return float(bits.size / float(bit_rate))
    raise ValueError("case modem must be 'lora' or 'gfsk'")


def make_waveform(case: dict, payload: bytes, sample_rate: int, output_path: str) -> dict:
    """Generate a HackRF I/Q file and return its metadata.

    ``case`` follows the HIL JSON modem dictionaries.  GFSK preamble length is
    in bits; LoRa preamble length is in symbols.  LoRa supports explicit and
    implicit headers with SF5..SF12, and GFSK supports fixed and variable
    packet lengths.  The optional ``ldro``/``low_data_rate_optimize`` setting
    overrides the normal 16 ms automatic LDRO rule.
    """
    if not isinstance(case, dict):
        raise ValueError("case must be a dictionary")
    original_case = case
    case = _normalize_case(case)
    payload = _payload_bytes(payload)
    sample_rate = _sample_rate(sample_rate)
    modem = str(case.get("modem", "")).lower()
    if modem == "gfsk":
        signal, metadata = _make_gfsk(case, payload, sample_rate)
    elif modem == "lora":
        signal, metadata, _ = _make_lora(case, payload, sample_rate)
    else:
        raise ValueError("case modem must be 'lora' or 'gfsk'")
    _write_hackrf(output_path, signal)
    # Implicit and fixed modes need the length during a later analysis pass.
    original_case.setdefault("payload_hex", payload.hex())
    result = {
        "output_path": os.fspath(output_path),
        "path": os.fspath(output_path),
        "modem": modem,
        "sample_rate": sample_rate,
        "samples": int(signal.size),
        "payload_length": len(payload),
        "format": "hackrf-interleaved-int8-iq",
    }
    result.update(metadata)
    return result


def analyze_capture(path: str, case: dict, sample_rate: int) -> dict:
    """Analyze a HackRF capture without raising on ordinary decode failures.

    ``energy_detected`` means that non-zero IQ energy was found. ``detected``
    and ``sync_detected`` require modem synchronization; ``payload_decoded``
    additionally requires a complete packet check. ``crc_ok`` is ``None`` when
    CRC is disabled.
    """
    if not isinstance(case, dict):
        return {
            "modem": "unknown", "sample_rate": sample_rate, "samples": 0,
            "detected": False, "energy_detected": False, "sync_detected": False, "payload_decoded": False,
            "payload": b"", "payload_hex": "", "crc_enabled": False,
            "crc_ok": None, "errors": ["case must be a dictionary"],
        }
    case = _normalize_case(case)
    try:
        sample_rate = _sample_rate(sample_rate)
        iq = _read_hackrf(path)
    except (OSError, ValueError, _DecodeError) as error:
        return {
            "modem": str(case.get("modem", "unknown")), "sample_rate": sample_rate,
            "samples": 0, "detected": False, "energy_detected": False, "sync_detected": False,
            "payload_decoded": False, "payload": b"", "payload_hex": "",
            "crc_enabled": False, "crc_ok": None, "errors": [str(error)],
        }
    modem = str(case.get("modem", "")).lower()
    try:
        if modem == "gfsk":
            return _analyze_with_regions(iq, case, sample_rate, _analyze_gfsk)
        if modem == "lora":
            return _analyze_with_regions(iq, case, sample_rate, _analyze_lora)
        raise ValueError("case modem must be 'lora' or 'gfsk'")
    except (ValueError, TypeError, IndexError, OverflowError, _DecodeError) as error:
        return {
            "modem": modem, "sample_rate": sample_rate, "samples": int(iq.size),
            "detected": False, "energy_detected": False, "sync_detected": False, "payload_decoded": False,
            "payload": b"", "payload_hex": "", "crc_enabled": False,
            "crc_ok": None, "errors": [str(error)],
        }


__all__ = ["make_waveform", "analyze_capture", "packet_airtime"]
