#!/usr/bin/env bash
set -euo pipefail

usage() {
  echo "Usage: $0 UNIT_LCOV HIL_LCOV OUTPUT_DIR"
}

if [[ ${1:-} == "-h" || ${1:-} == "--help" ]]; then
  usage
  exit 0
fi
if [[ $# -ne 3 ]]; then
  usage >&2
  exit 2
fi

unit_lcov=$1
hil_lcov=$2
output_dir=$3

for input in "$unit_lcov" "$hil_lcov"; do
  if [[ ! -f $input ]]; then
    echo "Coverage tracefile does not exist: $input" >&2
    exit 1
  fi
done

for tool in lcov genhtml; do
  if ! command -v "$tool" >/dev/null 2>&1; then
    echo "Required coverage tool was not found: $tool" >&2
    exit 1
  fi
done

mkdir -p "$output_dir"
lcov \
  --add-tracefile "$unit_lcov" \
  --add-tracefile "$hil_lcov" \
  --output-file "$output_dir/combined.info"
genhtml \
  "$output_dir/combined.info" \
  --output-directory "$output_dir/combined.lcov.report"

printf 'Combined lcov: %s\n' "$output_dir/combined.info"
printf 'Combined HTML: %s\n' "$output_dir/combined.lcov.report/index.html"
