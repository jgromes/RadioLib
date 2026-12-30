#!/usr/bin/env python3
"""Rerun only the non-passed cases from a previous HIL results file."""

from __future__ import annotations

import argparse
from pathlib import Path
import sys
import time
from typing import Optional

HIL_DIR = Path(__file__).resolve().parent
sys.path.insert(0, str(HIL_DIR / "python"))

import hil  # noqa: E402


def main(argv: Optional[list[str]] = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--results", type=Path, required=True, help="source results.jsonl file")
    parser.add_argument("--config", type=Path, default=hil.DEFAULT_CONFIG)
    parser.add_argument("--output", type=Path, help="rerun report output directory")
    parser.add_argument("--no-build", action="store_true", help="use the existing runner build")
    parser.add_argument("--dry-run", action="store_true", help="list selected cases without touching hardware")
    parser.add_argument("--list-tests", action="store_true", help="list selected case IDs and exit")
    args = parser.parse_args(argv)

    forwarded = [
        "--config", str(args.config),
        "--failed-results", str(args.results),
    ]
    if args.output is not None:
        forwarded.extend(["--output", str(args.output)])
    if args.no_build:
        forwarded.append("--no-build")
    if args.dry_run:
        forwarded.append("--dry-run")
    if args.list_tests:
        forwarded.append("--list-tests")

    started = time.monotonic()
    try:
        return hil.main(forwarded)
    finally:
        print(f"Elapsed rerun duration: {time.monotonic() - started:.3f} seconds", file=sys.stderr)


if __name__ == "__main__":
    sys.exit(main())
