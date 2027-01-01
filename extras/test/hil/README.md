# RadioLib hardware-in-the-loop test framework

This directory contains a hardware-in-the-loop (HIL) runner for RadioLib. Radio classes, board profiles, modem settings, and blocking or interrupt APIs are selected through configuration JSON or YAML files. Python orchestrates test cases and a HackRF SDR, while `radiolib-hil-runner` calls the actual RadioLib APIs.

Becuase of the large number of possible test cases with different modulation parameters, modems etc., this testing is executed irregularly, usually prior to a larger release of the library. Be aware that when executing a larger configuration, the test run may take up a few hours to execute all test cases!

## Hardware setup

The tests are executed on the following setup:
* Raspberry Pi
* RadioHAT Rev. E with the various radio modules
* HackRF One connected via USB

## Dependencies

The runner requires:

- CMake and a C++20 compiler;
- the `lgpio` headers and library;
- HackRF tools, including `hackrf_transfer`;
- Python 3.9+ and NumPy for IQ generation and analysis;
- `lcov` and `genhtml` for coverage reports;
- PyYAML only when using YAML configuration files (JSON needs no additional package).

### Installing

The following installs the compiler, build tools, Python packages, HackRF tools, and coverage tools.

```bash
sudo apt update
sudo apt install -y build-essential cmake git python3 python3-pip python3-numpy lcov hackrf libhackrf-dev
python3 -m pip install -r extras/test/hil/requirements.txt
```

### lgpio

Install the `lgpio` development package provided by your distribution, or build and install it from the project source:

```bash
git clone https://github.com/joan2937/lgpio.git lgpio-src
cd lgpio-src
make
sudo make install
```

## Dry run and discovery

The configuration's `module` field selects the radio class. These commands do not initialize hardware or transmit:

```bash
extras/test/hil/run.sh --dry-run
extras/test/hil/run.sh --list-tests
```

The dry-run output is JSON and shows the complete expanded test matrix. Filters can be repeated:

```bash
extras/test/hil/run.sh --modem lora --operation rx_interrupt --list-tests
extras/test/hil/run.sh --frequency FREQUENCY_HZ --power POWER_DBM --list-tests
```

## Hardware run

Provide a configuration appropriate for your radio and board:

```bash
extras/test/hil/run.sh \
  --config path/to/your-config.json \
  --output reports/run
```

The script performs a clean, coverage-enabled build by default. Use `--no-build` only when reusing an existing build. `--fail-fast` stops at the first unsuccessful case; without it, all cases are attempted and reported.

To rerun only the non-passed cases from an earlier results file, use:

```bash
extras/test/hil/rerun_failed.py \
  --results path/to/previous-run/results.jsonl \
  --output path/to/rerun-report
```

The script validates the failed case IDs against the selected configuration and uses the same build, hardware, and reporting flow. Add `--dry-run` to inspect the selected cases without accessing hardware.

Every invocation prints `Elapsed test run duration: ... seconds` to stderr, including failed runs, without changing the script's exit status.

For each case, Python starts the C++ runner and waits for its ready file. HackRF is started only after radio initialization; Python waits for `hackrf_transfer` to report that streaming has started, then a go file releases the selected aggregate operation. The configurable `start_delay_ms` provides an additional settle margin. This avoids transmitting a reference packet before the radio is ready to receive. HackRF is half-duplex, so RX and TX phases are sequential.

For DUT TX cases, HackRF RX remains active until the capture contains the configured start delay, the computed on-air packet duration, and `post_capture_ms`, bounded by `capture_seconds`. This preserves the complete packet tail when USB transfer rates drop without changing the sequential RX/TX flow. The `hackrf.capture_target_reached` diagnostic records whether the target was reached. A nonzero HackRF exit skips RF analysis and marks the case failed.

## Configuration

A configuration file contains:

- `module`: RadioLib driver class, such as `LR1120`;
- `board`: SPI speed, SPI channel, GPIO numbers, chip select, TCXO voltage, and RF-switch profile. `spi_channel` selects the Raspberry Pi SPI chip-select channel (`0` or `1`). SPI device and GPIO device remain fixed to `0`; legacy `spi_device` and `gpio_device` fields are rejected rather than silently ignored;
- `rf`: frequencies, powers, HackRF sample rate/gains, capture timing, and runner timeouts;
- `tests`: payload, aggregate operations, and modem configurations.

Shared HackRF settings are defined in `config/hackrf_default.json` under `rf`. They are loaded for every module configuration. A key in the module file's `rf` object overrides the corresponding shared value; unspecified keys inherit the shared value. The module file keeps its frequencies and powers, while common sample-rate, gain, timing, amplitude, and timeout settings can be changed in one place.

`rf.analysis_timeout_ms` bounds each HackRF capture analysis (default `30000`). Analysis runs in a child process; on expiry, the worker is stopped and the case is marked partial with an analysis error so the suite can continue. Set it to `0` only to disable the watchdog for diagnostics.

`rf.store_iq` defaults to `false`. IQ files are used during the case for HackRF and analysis, then removed so long campaigns do not fill the disk. Set it to `true` to retain `capture.iq` and `reference.iq` in the case work directory.

Test parameter entries in `board`, `rf`, the `tests` defaults, and modem profiles can be either scalars or arrays. Arrays are expanded recursively as a Cartesian product, so every combination is tested. Output power is expanded only for TX operations; RX operations are emitted once per other configuration using the first configured power as a schema-compatible placeholder, rather than once per power. For example, `"frequencies_hz": [434000000, 868000000]` together with `"spreading_factor": [7, 8]` tests both frequencies at both spreading factors, along with every configured power and operation combination. Each expanded case contains concrete values for the runner and waveform generator.

`tests.modems` remains a list of modem profiles; each profile is expanded independently. Modem-level frequencies, powers, operations, payload, and timeout override the corresponding test defaults. The `module` field remains a single driver class. Reference-link profiles and CRC/whitening options are defined in the configuration. Additional modem entries can be added without changing the runner.

The operation list is `rx_blocking`, `rx_interrupt`, `tx_blocking`, and `tx_interrupt`; use `tests.operations` (or a modem-level `operations` override) and the repeatable `--operation` filter. Only these aggregate operations are accepted; API/Direction configuration fields are rejected. Boolean `crc` values remain accepted for compatibility, but new configurations should use the full CRC object below.

Base case IDs include the module, modem name, frequency, and operation, in that order; the power level is not included. When expanded cases share a base ID, the runner appends a 12-character SHA-1 suffix computed from the varying `board`, `modem`, `rf`, payload, or timeout fields. This keeps expanded case IDs unique without putting the power level in the test name. Failed-case reruns also accept legacy IDs that included the power level.

Modem profiles also support packet-format selection:

- LoRa `header_mode` is `explicit` or `implicit`. Implicit mode uses the payload length by default; an optional `packet_length` must match the payload.
- GFSK `packet_length_mode` is `variable` or `fixed`. Fixed mode omits the on-air length byte and requires `packet_length` to match the payload. Variable mode retains the length byte. `packet_length` (or `max_packet_length`) sets the fixed length or variable maximum and defaults to the payload length for fixed mode or 255 bytes for variable mode.

CRC is described by `len`, `init`, `poly`, and `invert`. `len` is `0`, `1`, or `2` bytes; the remaining fields default to `0x1D0F`, `0x1021`, and `true`. For example, `{"len": 2, "init": 65535, "poly": 32773, "invert": false}` selects a non-inverted IBM CRC configuration. The runner passes all four values to `setCRC`. LoRa uses only the enabled/disabled aspect of this setting. `board.tcxo` accepts `none`, `1V6`, `1V7`, `1V8`, `2V2`, `2V4`, `2V7`, `3V0`, or `3V3` and is passed as a `RadioLibTCXOVoltage_t` enum.

`board.rf_switch` is `none` or a string identifier for a profile defined in `extras/test/hil/src/RfSwitchConfig.h`. Add board-specific pin and mode tables to `extras/test/hil/src/RfSwitchConfig.h` and reference their identifiers from JSON. Inline custom pin/mode tables remain available for boards that have not been registered yet; arrays inside those tables are table data, not additional test-matrix dimensions. A list of complete RF-switch profiles can be used to expand alternative board configurations.

Large Cartesian products can produce many hardware cases. Use the `--modem`, `--operation`, `--frequency`, and `--power` filters to select a subset before running the matrix.

To add another driver, register its class in `hil.py` and add its construction/configuration path to `hil_runner.cpp`. Add board-specific RF-switch tables to `extras/test/hil/src/RfSwitchConfig.h` and reference them by identifier.

## Reports and coverage

Each run writes:

- `report.html` — human-readable results and coverage summary;
- `report.json` — machine-readable results, metadata, and coverage;
- `results.jsonl` — one result per executed case;
- `work/` — ready/go files and, when `store_iq` is enabled, IQ captures/reference waveforms;
- `hil.info` and `hil.lcov.report/` — HIL lcov data and HTML.

Each result includes `dut.rf` and `dut.modem`, containing the concrete expanded RF settings and the selected entry from `tests.modems`. The HTML report provides an expandable DUT settings column, while `report.json` and `results.jsonl` preserve the same configuration objects.

Coverage collection extracts only files under RadioLib's `src/` directory; the HIL runner and system C++ headers are excluded. The HTML case table provides Status and RadioLib state dropdowns, an Error text filter, and a Clear filters button.

A case is not reported as fully verified merely because a radio API returned success. TX cases also require successful HackRF analysis; RX cases require the expected payload. Captures that cannot be decoded are marked **partial** with the limitation recorded in the report.

## Merging coverage

The runner collects HIL coverage only. To merge one existing unit-test tracefile with any number of HIL tracefiles, use the dedicated merge script. The output directory is the final argument:

```bash
extras/test/hil/merge_coverage.sh \
  path/to/unit-lcov.info \
  path/to/hil-1.info \
  path/to/hil-2.info \
  path/to/merged-report
```

HIL tracefiles may be omitted to combine only the unit-test tracefile. The script writes `combined.info` and `combined.lcov.report/index.html` in the output directory. It requires `lcov` and `genhtml`.

## Host-side tests

```bash
python3 -m unittest discover -s extras/test/hil/tests -v
```

The waveform tests use software loopback only and do not require a radio or HackRF.
