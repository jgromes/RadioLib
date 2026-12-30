"""Board RF-switch profiles and their runner command-line representation."""

from __future__ import annotations

import re
from typing import Any


_MODE_ALIASES = {
    "idle": "standby",
    "stby": "standby",
    "standby": "standby",
    "rx": "rx",
    "receive": "rx",
    "tx": "tx",
    "tx_lp": "tx",
    "low_power_tx": "tx",
    "tx_hp": "tx_hp",
    "high_power_tx": "tx_hp",
    "tx_hf": "tx_hf",
    "high_frequency_tx": "tx_hf",
    "gnss": "gnss",
    "wifi": "wifi",
}
_DIO_PINS = {5, 6, 7, 8, 10}
_TCXO_VALUES = {
    "none": "none", "voltage_none": "none",
    "1v6": "1V6", "voltage1v6": "1V6",
    "1v7": "1V7", "voltage1v7": "1V7",
    "1v8": "1V8", "voltage1v8": "1V8",
    "2v2": "2V2", "voltage2v2": "2V2",
    "2v4": "2V4", "voltage2v4": "2V4",
    "2v7": "2V7", "voltage2v7": "2V7",
    "3v0": "3V0", "voltage3v0": "3V0",
    "3v3": "3V3", "voltage3v3": "3V3",
}

def _mode_name(value: Any) -> str:
    text = str(value).strip().lower().replace("-", "_").replace(" ", "_")
    if not text:
        raise ValueError("RF-switch mode name cannot be empty")
    return _MODE_ALIASES.get(text, text)


def _pin(value: Any) -> str:
    if value is None:
        return "NC"
    if isinstance(value, bool):
        raise ValueError("RF-switch pins must be GPIO numbers, DIO names, or NC")
    if isinstance(value, int):
        if not 0 <= value <= 31:
            raise ValueError("RF-switch GPIO pins must be in the range 0..31")
        return str(value)
    text = str(value).strip()
    if not text:
        raise ValueError("RF-switch pin cannot be empty")
    upper = text.upper()
    if upper in ("NC", "NONE"):
        return "NC"
    if upper.startswith("GPIO"):
        upper = upper[4:]
    match = re.fullmatch(r"DIO0*([0-9]+)", upper)
    if match:
        number = int(match.group(1))
        if number not in _DIO_PINS:
            raise ValueError(f"unsupported LR11x0 RF-switch DIO pin: {text}")
        return f"DIO{number}"
    try:
        number = int(upper, 0)
    except ValueError as exc:
        raise ValueError(f"invalid RF-switch pin: {text}") from exc
    if not 0 <= number <= 31:
        raise ValueError("RF-switch GPIO pins must be in the range 0..31")
    return str(number)


def _level(value: Any) -> str:
    if isinstance(value, bool):
        return "high" if value else "low"
    if isinstance(value, int) and value in (0, 1):
        return "high" if value else "low"
    text = str(value).strip().lower()
    if text in ("low", "0"):
        return "low"
    if text in ("high", "1"):
        return "high"
    raise ValueError(f"invalid RF-switch output state: {value!r}; expected low or high")


def _mode_items(modes: Any) -> list[tuple[Any, Any]]:
    if isinstance(modes, dict):
        return list(modes.items())
    if not isinstance(modes, (list, tuple)):
        raise ValueError("board.rf_switch.modes must be an object or a list")
    items = []
    for entry in modes:
        if isinstance(entry, dict):
            name = entry.get("mode", entry.get("name"))
            values = entry.get("values", entry.get("states"))
            items.append((name, values))
        elif isinstance(entry, (list, tuple)) and len(entry) == 2:
            items.append((entry[0], entry[1]))
        else:
            raise ValueError("each RF-switch mode must contain a mode and values")
    return items


def normalize_tcxo(value: Any) -> str:
    if value is None:
        return "1V6"
    text = str(value).strip().lower().replace("-", "_").replace(" ", "_")
    if text not in _TCXO_VALUES:
        raise ValueError("TCXO must be none, 1V6, 1V7, 1V8, 2V2, 2V4, 2V7, 3V0, or 3V3")
    return _TCXO_VALUES[text]


def normalize_rf_switch(profile: Any) -> Any:
    """Return a named profile, a custom table, or None when no switch is used."""
    if profile is None:
        return None
    if isinstance(profile, str):
        if profile.strip().lower() in ("none", "off", "disabled"):
            return None
        if profile == "gnice_lr1120":
            return profile
        raise ValueError(f"unknown RF-switch profile: {profile!r}")
    if not isinstance(profile, dict):
        raise ValueError("board.rf_switch must be none, a named profile, or a pin/mode table")

    raw_pins = profile.get("pins")
    if isinstance(raw_pins, str):
        raw_pins = [item.strip() for item in raw_pins.split(",")]
    if not isinstance(raw_pins, (list, tuple)) or not 1 <= len(raw_pins) <= 5:
        raise ValueError("board.rf_switch.pins must contain 1..5 pins")
    pins = [_pin(item) for item in raw_pins]
    if all(item == "NC" for item in pins):
        raise ValueError("board.rf_switch.pins must contain at least one connected pin")

    raw_modes = profile.get("modes")
    items = _mode_items(raw_modes)
    if not items:
        raise ValueError("board.rf_switch.modes cannot be empty")
    modes = []
    seen = set()
    for raw_name, raw_values in items:
        name = _mode_name(raw_name)
        if name in seen:
            raise ValueError(f"duplicate RF-switch mode: {name}")
        seen.add(name)
        if isinstance(raw_values, str):
            raw_values = [item.strip() for item in raw_values.split(",")]
        elif not isinstance(raw_values, (list, tuple)):
            raw_values = [raw_values]
        if not 1 <= len(raw_values) <= len(pins):
            raise ValueError(f"RF-switch mode {name} must have 1..{len(pins)} output states")
        values = [_level(item) for item in raw_values]
        modes.append((name, values))
    return {"pins": pins, "modes": modes}


def rf_switch_cli(profile: Any) -> list[str]:
    """Encode a named or custom board profile as runner options."""
    normalized = normalize_rf_switch(profile)
    if normalized is None:
        return ["--rf-switch", "none"]
    if isinstance(normalized, str):
        return ["--rf-switch", normalized]
    pins = normalized["pins"] + ["NC"] * (5 - len(normalized["pins"]))
    command = [
        "--rf-switch", "custom",
        "--rf-switch-pins", ",".join(pins),
    ]
    for name, values in normalized["modes"]:
        values = values + ["low"] * (5 - len(values))
        values = ["low" if pin == "NC" else value for pin, value in zip(pins, values)]
        command.extend(["--rf-switch-mode", f"{name}={','.join(values)}"])
    return command
