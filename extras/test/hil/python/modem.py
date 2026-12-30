"""Normalization helpers for modem configuration values."""

from __future__ import annotations

from typing import Any


DEFAULT_CRC = {
    "len": 2,
    "init": 0x1D0F,
    "poly": 0x1021,
    "invert": True,
}
OPERATIONS = ("rx_blocking", "rx_interrupt", "tx_blocking", "tx_interrupt")


def _integer(value: Any, name: str, maximum: int) -> int:
    if isinstance(value, bool):
        raise ValueError(f"{name} must be an integer")
    try:
        if isinstance(value, str):
            result = int(value, 0)
        else:
            result = int(value)
    except (TypeError, ValueError, OverflowError) as exc:
        raise ValueError(f"{name} must be an integer") from exc
    try:
        numeric = float(value) if not isinstance(value, str) or not value.strip().lower().startswith("0x") else result
    except (TypeError, ValueError, OverflowError) as exc:
        raise ValueError(f"{name} must be an integer") from exc
    if result < 0 or result > maximum or numeric != result:
        raise ValueError(f"{name} must be in the range 0..{maximum}")
    return result


def _boolean(value: Any, name: str) -> bool:
    if isinstance(value, bool):
        return value
    if isinstance(value, int) and value in (0, 1):
        return bool(value)
    text = str(value).strip().lower()
    if text in ("1", "true", "yes", "on", "enabled"):
        return True
    if text in ("0", "false", "no", "off", "disabled"):
        return False
    raise ValueError(f"{name} must be a Boolean")


def normalize_crc(value: Any) -> dict[str, Any]:
    """Return len/init/poly/invert, accepting the legacy Boolean form."""
    if value is None:
        value = False
    if isinstance(value, dict):
        length = value.get("len", value.get("length", DEFAULT_CRC["len"]))
        initial = value.get("init", value.get("initial", DEFAULT_CRC["init"]))
        polynomial = value.get("poly", value.get("polynomial", DEFAULT_CRC["poly"]))
        inverted = value.get("invert", value.get("inverted", DEFAULT_CRC["invert"]))
    elif isinstance(value, str) and value.strip().lower() in ("none", "off", "disabled"):
        length, initial, polynomial, inverted = 0, DEFAULT_CRC["init"], DEFAULT_CRC["poly"], DEFAULT_CRC["invert"]
    elif isinstance(value, (bool, int, float)):
        length = DEFAULT_CRC["len"] if bool(value) else 0
        initial, polynomial, inverted = DEFAULT_CRC["init"], DEFAULT_CRC["poly"], DEFAULT_CRC["invert"]
    else:
        raise ValueError("CRC must be a Boolean or a len/init/poly/invert object")
    return {
        "len": _integer(length, "CRC len", 2),
        "init": _integer(initial, "CRC init", 0xFFFFFFFF),
        "poly": _integer(polynomial, "CRC poly", 0xFFFFFFFF),
        "invert": _boolean(inverted, "CRC invert"),
    }


def crc_enabled(value: Any) -> bool:
    return normalize_crc(value)["len"] > 0


def crc_cli(value: Any) -> list[str]:
    crc = normalize_crc(value)
    return [
        "--crc-len", str(crc["len"]),
        "--crc-init", str(crc["init"]),
        "--crc-poly", str(crc["poly"]),
        "--crc-invert", "1" if crc["invert"] else "0",
    ]


REMOVED_OPERATION_FIELDS = frozenset({"apis", "api", "directions", "direction"})


def normalize_operation(value: Any) -> str:
    text = str(value).strip().lower().replace("-", "_")
    if text not in OPERATIONS:
        raise ValueError(f"operation must be one of: {', '.join(OPERATIONS)}")
    return text


def reject_removed_operation_fields(mapping: dict[str, Any], path: str) -> None:
    present = REMOVED_OPERATION_FIELDS.intersection(mapping)
    if present:
        fields = ", ".join(sorted(present))
        raise ValueError(f"{path} uses removed API/Direction fields: {fields}; use 'operations'")


def operation_from_case(case: dict[str, Any]) -> str:
    reject_removed_operation_fields(case, "case")
    if "operation" not in case:
        raise ValueError("case must define 'operation'")
    return normalize_operation(case["operation"])
