#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
TIMEFORMAT='Elapsed test run duration: %3R seconds'
time python3 "${SCRIPT_DIR}/python/hil.py" "$@"
