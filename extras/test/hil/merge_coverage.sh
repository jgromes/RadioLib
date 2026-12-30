#!/usr/bin/env bash
set -euo pipefail

usage() {
  echo "Usage: $0 UNIT_LCOV [HIL_LCOV ...] OUTPUT_DIR"
}

if [[ ${1:-} == "-h" || ${1:-} == "--help" ]]; then
  usage
  exit 0
fi
if [[ $# -lt 2 ]]; then
  usage >&2
  exit 2
fi

unit_lcov=$1
output_dir="${@: -1}"

if [[ ! -f $unit_lcov ]]; then
  echo "Coverage tracefile does not exist: $unit_lcov" >&2
  exit 1
fi

lcov_args=(--add-tracefile "$unit_lcov")
for ((i = 2; i < $#; i++)); do
  hil_lcov="${!i}"
  if [[ ! -f $hil_lcov ]]; then
    echo "Coverage tracefile does not exist: $hil_lcov" >&2
    exit 1
  fi
  lcov_args+=(--add-tracefile "$hil_lcov")
done

for tool in lcov genhtml; do
  if ! command -v "$tool" >/dev/null 2>&1; then
    echo "Required coverage tool was not found: $tool" >&2
    exit 1
  fi
done

mkdir -p "$output_dir"
lcov "${lcov_args[@]}" --output-file "$output_dir/combined.info"
genhtml \
  "$output_dir/combined.info" \
  --output-directory "$output_dir/combined.lcov.report"

printf 'Combined lcov: %s\n' "$output_dir/combined.info"
printf 'Combined HTML: %s\n' "$output_dir/combined.lcov.report/index.html"
