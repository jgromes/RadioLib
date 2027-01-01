#!/usr/bin/env python3
"""Coverage collection and self-contained HTML/JSON HIL reports."""

from __future__ import annotations

import html
import json
from pathlib import Path
import re
import subprocess
from typing import Any


HIL_DIR = Path(__file__).resolve().parent.parent
REPO_ROOT = HIL_DIR.parents[2]
RADROLIB_SOURCE_PATTERN = str(REPO_ROOT / "src" / "*")


def _run(cmd: list[str]) -> subprocess.CompletedProcess[str]:
    try:
        return subprocess.run(cmd, text=True, stdout=subprocess.PIPE,
                              stderr=subprocess.PIPE, check=False)
    except OSError as exc:
        return subprocess.CompletedProcess(cmd, 127, "", str(exc))


def _summary(info: Path) -> dict[str, Any]:
    if not info.exists():
        return {"available": False, "error": "tracefile was not generated"}
    proc = _run(["lcov", "--summary", str(info)])
    text = (proc.stdout + proc.stderr).strip()
    match = re.search(r"lines\.+:\s*([0-9.]+)%\s*\((\d+) of (\d+) lines\)", text)
    result: dict[str, Any] = {
        "available": proc.returncode == 0,
        "tracefile": str(info),
        "summary": text,
    }
    if match:
        result.update({
            "line_percent": float(match.group(1)),
            "lines_hit": int(match.group(2)),
            "lines_total": int(match.group(3)),
        })
    elif proc.returncode != 0:
        result["error"] = text
    return result


def collect_coverage(build_dir: Path, output_dir: Path) -> dict[str, Any]:
    """Capture and filter HIL coverage to RadioLib sources."""
    output_dir.mkdir(parents=True, exist_ok=True)
    raw_info = output_dir / "hil.all.info"
    hil_info = output_dir / "hil.info"
    try:
        proc = _run([
            "lcov", "--capture", "--directory", str(build_dir),
            "--output-file", str(raw_info),
        ])
        if proc.returncode != 0:
            return {
                "available": False,
                "error": (proc.stdout + proc.stderr).strip(),
                "hil": _summary(hil_info),
            }
        proc = _run([
            "lcov", "--extract", str(raw_info), RADROLIB_SOURCE_PATTERN,
            "--output-file", str(hil_info),
        ])
        if proc.returncode != 0:
            return {
                "available": False,
                "error": (proc.stdout + proc.stderr).strip(),
                "hil": _summary(hil_info),
            }
    finally:
        try:
            raw_info.unlink()
        except FileNotFoundError:
            pass

    result: dict[str, Any] = {"hil": _summary(hil_info)}
    hil_report = output_dir / "hil.lcov.report"
    gen = _run(["genhtml", str(hil_info), "--output-directory", str(hil_report)])
    if gen.returncode != 0:
        result["html_error"] = (gen.stdout + gen.stderr).strip()
    return result


def json_default(value: Any) -> Any:
    if isinstance(value, bytes):
        return value.hex()
    if isinstance(value, Path):
        return str(value)
    if hasattr(value, "item"):
        return value.item()
    raise TypeError(f"value of type {type(value).__name__} is not JSON serializable")


def _status_counts(cases: list[dict[str, Any]]) -> dict[str, int]:
    counts = {key: 0 for key in ("passed", "failed", "partial", "error", "skipped")}
    for case in cases:
        status = case.get("status", "error")
        counts[status] = counts.get(status, 0) + 1
    counts["total"] = len(cases)
    return counts


def _group_counts(cases: list[dict[str, Any]], key: str) -> dict[str, dict[str, int]]:
    groups: dict[str, dict[str, int]] = {}
    for case in cases:
        group = str(case.get(key, "unknown"))
        counts = groups.setdefault(group, {status: 0 for status in
                                           ("passed", "failed", "partial", "error", "skipped")})
        status = str(case.get("status", "error"))
        counts[status] = counts.get(status, 0) + 1
        counts["total"] = counts.get("total", 0) + 1
    return groups


def _filter_options(values: set[str]) -> str:
    options = ['<option value="*">All</option>']
    for value in sorted(values):
        escaped = html.escape(value, quote=True)
        options.append(f'<option value="{escaped}">{escaped}</option>')
    return "".join(options)


CASE_FILTER_SCRIPT = """
<script>
function filterCases() {
  const status = document.getElementById("filter-status").value;
  const state = document.getElementById("filter-state").value;
  const error = document.getElementById("filter-error").value.trim().toLowerCase();
  const rows = document.querySelectorAll("#case-rows tr");
  let visible = 0;
  rows.forEach((row) => {
    const matches = (status === "*" || row.dataset.status === status) &&
      (state === "*" || row.dataset.state === state) &&
      (!error || (row.dataset.error || "").toLowerCase().includes(error));
    row.hidden = !matches;
    if (matches) visible += 1;
  });
  document.getElementById("filter-count").textContent =
    visible + " of " + rows.length + " cases shown";
}
document.getElementById("filter-status").addEventListener("change", filterCases);
document.getElementById("filter-state").addEventListener("change", filterCases);
document.getElementById("filter-error").addEventListener("input", filterCases);
document.getElementById("clear-filters").addEventListener("click", () => {
  document.getElementById("filter-status").value = "*";
  document.getElementById("filter-state").value = "*";
  document.getElementById("filter-error").value = "";
  filterCases();
});
filterCases();
</script>
"""


def write_reports(output_dir: Path, cases: list[dict[str, Any]], metadata: dict[str, Any],
                  coverage: dict[str, Any]) -> None:
    output_dir.mkdir(parents=True, exist_ok=True)
    counts = _status_counts(cases)
    document = {
        "metadata": metadata,
        "coverage": {
            "test_cases": counts,
            "by_modem": _group_counts(cases, "modem"),
            "by_operation": _group_counts(cases, "operation"),
            "line_coverage": coverage,
        },
        "cases": cases,
    }
    (output_dir / "report.json").write_text(json.dumps(document, indent=2, default=json_default) + "\n")

    statuses = {"passed", "failed", "partial", "error", "skipped"}
    statuses.update(str(case.get("status", "error")) for case in cases)
    states = {str(case.get("operation_state", "")) for case in cases}
    status_options = _filter_options(statuses)
    state_options = _filter_options(states)

    rows = []
    for case in cases:
        rf = case.get("rf_analysis", {})
        rf_text = rf.get("error") or (
            f"detected={rf.get('detected', 'unknown')}, "
            f"payload_decoded={rf.get('payload_decoded', 'unknown')}"
        )
        dut = case.get("dut", {})
        dut_text = html.escape(json.dumps(dut, sort_keys=True, default=json_default))
        status = html.escape(str(case.get("status", "error")))
        state = html.escape(str(case.get("operation_state", "")))
        error = html.escape(str(case.get("error", "")))
        rows.append(
            "<tr class='{status}' data-status='{status}' data-state='{state}' data-error='{error}'>"
            "<td>{id}</td><td>{status}</td><td>{state}</td>"
            "<td><details><summary>DUT settings</summary><pre>{dut}</pre></details></td>"
            "<td>{rf}</td><td>{error}</td></tr>".format(
                status=status,
                id=html.escape(str(case.get("id", ""))),
                state=state,
                dut=dut_text,
                rf=html.escape(str(rf_text)),
                error=error,
            )
        )
    coverage_html = html.escape(json.dumps(coverage, indent=2, default=json_default))
    page = """<!doctype html>
<html><head><meta charset="utf-8"><title>RadioLib HIL report</title>
<style>
body{{font-family:sans-serif;margin:2em}}table{{border-collapse:collapse;width:100%}}
th,td{{border:1px solid #ccc;padding:.4em;text-align:left;vertical-align:top}}
.passed{{background:#e6ffe6}}.failed,.error{{background:#ffe6e6}}.partial{{background:#fff4cc}}
pre{{white-space:pre-wrap;background:#f5f5f5;padding:1em}}
.filters{{margin:1em 0}}.filters label{{margin-right:1em}}tr[hidden]{{display:none}}
</style></head><body>
<h1>RadioLib hardware-in-the-loop report</h1>
<p>Module: {module}; generated: {generated}; commit: {commit}</p>
<p>Tests: {total}; passed: {passed}; failed: {failed}; partial: {partial}; errors: {error}; skipped: {skipped}</p>
<h2>Line coverage data</h2><pre>{coverage}</pre>
<h2>Test cases</h2>
<div class="filters">
<label>Status <select id="filter-status">{status_options}</select></label>
<label>RadioLib state <select id="filter-state">{state_options}</select></label>
<label>Error <input id="filter-error" type="text" placeholder="Contains text"></label>
<button id="clear-filters" type="button">Clear filters</button>
<span id="filter-count"></span>
</div>
<table><thead><tr><th>Case</th><th>Status</th><th>RadioLib state</th><th>DUT settings</th><th>RF analysis</th><th>Error</th></tr></thead>
<tbody id="case-rows">{rows}</tbody></table>
{case_filter_script}
</body></html>""".format(
        module=html.escape(str(metadata.get("module", ""))),
        generated=html.escape(str(metadata.get("generated_utc", ""))),
        total=counts["total"], passed=counts["passed"], failed=counts["failed"],
        partial=counts["partial"], error=counts["error"], skipped=counts["skipped"],
        commit=html.escape(str(metadata.get("radiolib_commit", "unknown"))),
        coverage=coverage_html, rows="\n".join(rows),
        status_options=status_options, state_options=state_options,
        case_filter_script=CASE_FILTER_SCRIPT,
    )
    (output_dir / "report.html").write_text(page)
