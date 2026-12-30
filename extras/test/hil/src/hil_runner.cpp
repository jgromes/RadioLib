/*
  Standalone HIL runner (C++20).

  All options take a value; --name value and --name=value are accepted.
  Required common options:
    --module CLASS --spi-speed HZ --cs N|NC --irq N --rst N|NC --gpio N|NC
    --tcxo VOLTAGE|none --rf-switch none|custom|PROFILE --modem lora|gfsk
    --frequency-hz HZ --power-dbm DBM --operation OPERATION
    --payload-hex HEX --timeout-ms MS
    --ready-file PATH --go-file PATH --go-timeout-ms MS
  Optional: --spi-channel N (0 or 1; default 0).
    Named RF-switch profiles are defined in RfSwitchConfig.h. Custom RF switches
    additionally require --rf-switch-pins and repeatable --rf-switch-mode
    MODE=LOW,HIGH,... options. LoRa accepts
    --header-mode explicit|implicit; GFSK accepts
    --packet-length-mode fixed|variable and --packet-length BYTES.

  LoRa additionally requires:
    --bandwidth-hz HZ --sf 5..12 --cr 4..8 --sync-word N
    --preamble SYMBOLS --crc-len N

  GFSK additionally requires:
    --bit-rate BPS --freq-deviation HZ --rx-bandwidth HZ
    --sync-word-hex HEX --preamble BITS --crc-len N --whitening 0|1

  Pins are Raspberry Pi GPIO numbers (0..31) or NC. CRC is configured with
  --crc-len, --crc-init, --crc-poly, and --crc-invert. Operations are
  rx_blocking, rx_interrupt, tx_blocking, and tx_interrupt. --payload-hex is
  required by the orchestrator for both directions and is ignored for reception. An
  empty payload is allowed. --timeout-ms is the receive timeout and the
  software timeout for interrupt-driven operations; blocking TX uses the
  timeout calculated by RadioLib. The ready file is written after setup,
  then the runner waits for the go file before starting the operation.

  stdout contains exactly one JSON object. Status fields contain RadioLib
  status codes, or -10000 (parse), -10001 (not run), -10002 (sync), -10003
  (I/O), and -10004 (internal) for runner-specific failures. received_hex
  is uppercase hexadecimal; rssi is dBm, snr is dB, frequency_error is Hz,
  and duration_ms covers the radio operation. Diagnostics go to stderr.
*/

#include "hal/RPi/PiHal.h"
#include "RfSwitchConfig.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <locale>
#include <memory>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace {

constexpr int kErrParse = -10000;
constexpr int kErrNotRun = -10001;
constexpr int kErrSync = -10002;
constexpr int kErrIo = -10003;
constexpr int kErrInternal = -10004;
constexpr size_t kMaxPacketLength = RADIOLIB_LR11X0_MAX_PACKET_LENGTH;

std::atomic<uint32_t> gIrqCount{0};
std::atomic<bool> gIrqFlag{false};

void hilIrqCallback() {
  gIrqCount.fetch_add(1, std::memory_order_relaxed);
  gIrqFlag.store(true, std::memory_order_release);
}

enum class Modem {
  LoRa,
  GFSK,
};

enum class Operation {
  RxBlocking,
  RxInterrupt,
  TxBlocking,
  TxInterrupt,
};

enum class HeaderMode {
  Explicit,
  Implicit,
};

enum class PacketLengthMode {
  Variable,
  Fixed,
};

struct CrcConfig {
  uint8_t len = 2;
  uint32_t initial = 0x1D0F;
  uint32_t polynomial = 0x1021;
  bool inverted = true;
};

struct Options {
  std::string module;
  uint32_t spiSpeed = 2000000;
  uint32_t spiChannel = 0;
  uint32_t cs = RADIOLIB_NC;
  uint32_t irq = RADIOLIB_NC;
  uint32_t rst = RADIOLIB_NC;
  uint32_t gpio = RADIOLIB_NC;
  RadioLibTCXOVoltage_t tcxoVoltage = Voltage1V6;
  bool rfSwitchEnabled = false;
  const RfSwitchBoardConfig_t* rfSwitchBoard = nullptr;
  uint32_t rfSwitchPins[Module::RFSWITCH_MAX_PINS] = {
    RADIOLIB_NC, RADIOLIB_NC, RADIOLIB_NC, RADIOLIB_NC, RADIOLIB_NC,
  };
  Module::RfSwitchMode_t rfSwitchTable[8] = {};
  size_t rfSwitchModeCount = 0;
  Modem modem = Modem::LoRa;
  ConfigLoRa_t loraConfig;
  ConfigFSK_t gfskConfig;
  CrcConfig crc;
  HeaderMode headerMode = HeaderMode::Explicit;
  PacketLengthMode packetLengthMode = PacketLengthMode::Variable;
  size_t packetLength = 0;
  bool packetLengthSet = false;
  std::vector<uint8_t> syncWordHex = {0x12, 0xAD};
  bool whitening = false;
  Operation operation = Operation::RxBlocking;
  std::vector<uint8_t> payload;
  uint32_t timeoutMs = 10000;
  std::string readyFile;
  std::string goFile;
  uint32_t goTimeoutMs = 15000;
  bool help = false;
};

struct Result {
  int initStatus = kErrNotRun;
  int operationStatus = kErrNotRun;
  int cleanupStatus = RADIOLIB_ERR_NONE;
  std::string receivedHex;
  size_t packetLength = 0;
  bool hasMetrics = false;
  double rssi = 0;
  double snr = 0;
  int32_t frequencyError = 0;
  uint32_t irqCount = 0;
  double durationMs = 0;
  std::string error;
};

bool iequals(std::string_view a, std::string_view b) {
  if(a.size() != b.size()) {
    return false;
  }
  for(size_t i = 0; i < a.size(); ++i) {
    if(std::tolower(static_cast<unsigned char>(a[i])) !=
       std::tolower(static_cast<unsigned char>(b[i]))) {
      return false;
    }
  }
  return true;
}

bool parseUnsigned(const std::string& text, uint64_t max, uint64_t& value) {
  std::string_view s(text);
  if(s.empty() || s.front() == '-') {
    return false;
  }
  if(s.front() == '+') {
    s.remove_prefix(1);
  }
  int base = 10;
  if(s.size() > 2 && s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
    base = 16;
    s.remove_prefix(2);
  }
  if(s.empty()) {
    return false;
  }
  uint64_t parsed = 0;
  const auto result = std::from_chars(s.data(), s.data() + s.size(), parsed, base);
  if(result.ec != std::errc() || result.ptr != s.data() + s.size() || parsed > max) {
    return false;
  }
  value = parsed;
  return true;
}

bool parseSigned(const std::string& text, int64_t min, int64_t max, int64_t& value) {
  std::string_view s(text);
  if(s.empty()) {
    return false;
  }
  if(s.front() == '+') {
    s.remove_prefix(1);
  }
  if(s.empty()) {
    return false;
  }
  int64_t parsed = 0;
  const auto result = std::from_chars(s.data(), s.data() + s.size(), parsed, 10);
  if(result.ec != std::errc() || result.ptr != s.data() + s.size() ||
     parsed < min || parsed > max) {
    return false;
  }
  value = parsed;
  return true;
}

template<typename T>
bool assignUnsigned(const std::string& name, const std::string& value, T& destination,
                    uint64_t max, std::string& error) {
  uint64_t parsed = 0;
  if(!parseUnsigned(value, max, parsed)) {
    error = "invalid value for --" + name + ": " + value;
    return false;
  }
  destination = static_cast<T>(parsed);
  return true;
}

bool parseHex(const std::string& text, std::vector<uint8_t>& destination,
              size_t maxBytes, bool allowEmpty) {
  std::string_view s(text);
  if(s.size() > 2 && s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
    s.remove_prefix(2);
  }
  if(s.empty()) {
    if(!allowEmpty) {
      return false;
    }
    destination.clear();
    return true;
  }
  if((s.size() & 1U) != 0 || s.size() / 2 > maxBytes) {
    return false;
  }
  std::vector<uint8_t> parsed;
  parsed.reserve(s.size() / 2);
  for(size_t i = 0; i < s.size(); i += 2) {
    unsigned int byte = 0;
    const auto result = std::from_chars(s.data() + i, s.data() + i + 2, byte, 16);
    if(result.ec != std::errc() || result.ptr != s.data() + i + 2 || byte > 0xFF) {
      return false;
    }
    parsed.push_back(static_cast<uint8_t>(byte));
  }
  destination = std::move(parsed);
  return true;
}

bool parsePin(const std::string& value, uint32_t& pin) {
  if(iequals(value, "NC")) {
    pin = RADIOLIB_NC;
    return true;
  }
  uint64_t parsed = 0;
  if(!parseUnsigned(value, 31, parsed)) {
    return false;
  }
  pin = static_cast<uint32_t>(parsed);
  return true;
}

std::string trim(const std::string& value) {
  const size_t first = value.find_first_not_of(" \t\r\n");
  if(first == std::string::npos) {
    return "";
  }
  const size_t last = value.find_last_not_of(" \t\r\n");
  return value.substr(first, last - first + 1);
}

std::vector<std::string> splitList(const std::string& value, char delimiter) {
  std::vector<std::string> parts;
  size_t start = 0;
  while(true) {
    const size_t end = value.find(delimiter, start);
    parts.push_back(value.substr(start, end == std::string::npos ? end : end - start));
    if(end == std::string::npos) {
      break;
    }
    start = end + 1;
  }
  return parts;
}

bool parseRfSwitchPin(const std::string& value, uint32_t& pin) {
  const std::string text = trim(value);
  if(iequals(text, "NC")) {
    return parsePin(text, pin);
  }
  std::string upper = text;
  std::transform(upper.begin(), upper.end(), upper.begin(), [](unsigned char c) {
    return static_cast<char>(std::toupper(c));
  });
  if(upper.rfind("GPIO", 0) == 0) {
    return parsePin(upper.substr(4), pin);
  }
  if(upper.rfind("DIO", 0) == 0) {
    uint64_t number = 0;
    if(!parseUnsigned(upper.substr(3), 31, number)) {
      return false;
    }
    switch(number) {
      case 5: pin = RADIOLIB_LR11X0_DIO5; return true;
      case 6: pin = RADIOLIB_LR11X0_DIO6; return true;
      case 7: pin = RADIOLIB_LR11X0_DIO7; return true;
      case 8: pin = RADIOLIB_LR11X0_DIO8; return true;
      case 10: pin = RADIOLIB_LR11X0_DIO10; return true;
      default: return false;
    }
  }
  return parsePin(text, pin);
}

bool parseRfSwitchLevel(const std::string& value, uint32_t& level) {
  std::string text = trim(value);
  std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) {
    return static_cast<char>(std::tolower(c));
  });
  if(text == "low" || text == "0") {
    level = 0;
    return true;
  }
  if(text == "high" || text == "1") {
    level = 1;
    return true;
  }
  return false;
}

bool parseRfSwitchModeId(const std::string& value, uint8_t& mode) {
  if(iequals(value, "standby") || iequals(value, "stby") || iequals(value, "idle")) {
    mode = LR11x0::MODE_STBY;
    return true;
  }
  if(iequals(value, "rx") || iequals(value, "receive")) {
    mode = LR11x0::MODE_RX;
    return true;
  }
  if(iequals(value, "tx") || iequals(value, "tx_lp") || iequals(value, "low_power_tx")) {
    mode = LR11x0::MODE_TX;
    return true;
  }
  if(iequals(value, "tx_hp") || iequals(value, "high_power_tx")) {
    mode = LR11x0::MODE_TX_HP;
    return true;
  }
  if(iequals(value, "tx_hf") || iequals(value, "high_frequency_tx")) {
    mode = LR11x0::MODE_TX_HF;
    return true;
  }
  if(iequals(value, "gnss")) {
    mode = LR11x0::MODE_GNSS;
    return true;
  }
  if(iequals(value, "wifi")) {
    mode = LR11x0::MODE_WIFI;
    return true;
  }
  uint64_t parsed = 0;
  if(!parseUnsigned(value, 7, parsed) || parsed == 0) {
    return false;
  }
  mode = static_cast<uint8_t>(parsed);
  return true;
}

bool parseTcxoVoltage(const std::string& value, RadioLibTCXOVoltage_t& voltage) {
  if(iequals(value, "none") || iequals(value, "VoltageNone")) {
    voltage = VoltageNone;
    return true;
  }
  if(iequals(value, "1V6") || iequals(value, "Voltage1V6")) voltage = Voltage1V6;
  else if(iequals(value, "1V7") || iequals(value, "Voltage1V7")) voltage = Voltage1V7;
  else if(iequals(value, "1V8") || iequals(value, "Voltage1V8")) voltage = Voltage1V8;
  else if(iequals(value, "2V2") || iequals(value, "Voltage2V2")) voltage = Voltage2V2;
  else if(iequals(value, "2V4") || iequals(value, "Voltage2V4")) voltage = Voltage2V4;
  else if(iequals(value, "2V7") || iequals(value, "Voltage2V7")) voltage = Voltage2V7;
  else if(iequals(value, "3V0") || iequals(value, "Voltage3V0")) voltage = Voltage3V0;
  else if(iequals(value, "3V3") || iequals(value, "Voltage3V3")) voltage = Voltage3V3;
  else return false;
  return true;
}

bool assignRfSwitchPins(const std::string& value, Options& options, std::string& error) {
  const std::vector<std::string> parts = splitList(value, ',');
  if(parts.empty() || parts.size() > Module::RFSWITCH_MAX_PINS) {
    error = "--rf-switch-pins expects 1..5 comma-separated pins";
    return false;
  }
  for(size_t i = 0; i < Module::RFSWITCH_MAX_PINS; ++i) {
    options.rfSwitchPins[i] = RADIOLIB_NC;
    if(i < parts.size() && !parseRfSwitchPin(parts[i], options.rfSwitchPins[i])) {
      error = "invalid RF-switch pin: " + parts[i];
      return false;
    }
  }
  return true;
}

bool assignRfSwitchMode(const std::string& value, Options& options, std::string& error) {
  size_t separator = value.find('=');
  if(separator == std::string::npos) {
    separator = value.find(':');
  }
  if(separator == std::string::npos || options.rfSwitchModeCount >= 7) {
    error = "invalid or too many --rf-switch-mode entries";
    return false;
  }
  const std::string name = trim(value.substr(0, separator));
  uint8_t mode = 0;
  if(!parseRfSwitchModeId(name, mode)) {
    error = "invalid RF-switch mode: " + name;
    return false;
  }
  const std::vector<std::string> levels = splitList(value.substr(separator + 1), ',');
  if(levels.empty() || levels.size() > Module::RFSWITCH_MAX_PINS) {
    error = "RF-switch mode expects 1..5 output states";
    return false;
  }
  Module::RfSwitchMode_t row = {};
  row.mode = mode;
  for(size_t i = 0; i < Module::RFSWITCH_MAX_PINS; ++i) {
    row.values[i] = 0;
    if(i < levels.size() && !parseRfSwitchLevel(levels[i], row.values[i])) {
      error = "invalid RF-switch output state: " + levels[i];
      return false;
    }
  }
  options.rfSwitchTable[options.rfSwitchModeCount++] = row;
  return true;
}

const std::set<std::string>& knownOptions() {
  static const std::set<std::string> options = {
    "module", "spi-speed", "spi-channel", "cs", "irq", "rst", "gpio", "tcxo",
    "rf-switch", "rf-switch-pins", "rf-switch-mode", "modem", "frequency-hz",
    "power-dbm", "bandwidth-hz", "sf", "cr", "sync-word", "preamble", "crc",
    "crc-len", "crc-init", "crc-poly", "crc-invert", "bit-rate", "freq-deviation",
    "rx-bandwidth", "sync-word-hex", "whitening", "header-mode",
    "packet-length-mode", "packet-length", "operation", "payload-hex",
    "timeout-ms", "ready-file", "go-file", "go-timeout-ms",
  };
  return options;
}

bool assignOption(const std::string& name, const std::string& value, Options& options,
                  std::string& error) {
  if(name == "module") {
    if(value != "LR1120") {
      error = "only --module LR1120 is supported";
      return false;
    }
    options.module = value;
    return true;
  }
  if(name == "spi-speed") {
    return assignUnsigned(name, value, options.spiSpeed,
                          std::numeric_limits<uint32_t>::max(), error);
  }
  if(name == "spi-channel") {
    return assignUnsigned(name, value, options.spiChannel, 1, error);
  }
  if(name == "cs" || name == "irq" || name == "rst" || name == "gpio") {
    uint32_t pin = RADIOLIB_NC;
    if(!parsePin(value, pin)) {
      error = "invalid value for --" + name + ": expected 0..31 or NC";
      return false;
    }
    if(name == "cs") options.cs = pin;
    if(name == "irq") options.irq = pin;
    if(name == "rst") options.rst = pin;
    if(name == "gpio") options.gpio = pin;
    return true;
  }
  if(name == "tcxo") {
    if(parseTcxoVoltage(value, options.tcxoVoltage)) {
      return true;
    }
    error = "invalid --tcxo voltage";
    return false;
  }
  if(name == "rf-switch") {
    if(iequals(value, "custom")) {
      options.rfSwitchEnabled = true;
      options.rfSwitchBoard = nullptr;
      return true;
    }
    if(iequals(value, "none") || iequals(value, "off") || iequals(value, "disabled")) {
      options.rfSwitchEnabled = false;
      options.rfSwitchBoard = nullptr;
      return true;
    }
    const RfSwitchBoardConfig_t* board = RfSwitchConfig::find(value.c_str());
    if(board == nullptr) {
      error = "unknown RF-switch profile: " + value;
      return false;
    }
    options.rfSwitchEnabled = true;
    options.rfSwitchBoard = board;
    return true;
  }
  if(name == "rf-switch-pins") {
    return assignRfSwitchPins(value, options, error);
  }
  if(name == "rf-switch-mode") {
    return assignRfSwitchMode(value, options, error);
  }
  if(name == "modem") {
    if(iequals(value, "lora")) {
      options.modem = Modem::LoRa;
      return true;
    }
    if(iequals(value, "gfsk")) {
      options.modem = Modem::GFSK;
      return true;
    }
    error = "invalid --modem: expected lora or gfsk";
    return false;
  }
  if(name == "frequency-hz") {
    uint32_t parsed = 0;
    if(!assignUnsigned(name, value, parsed, std::numeric_limits<uint32_t>::max(), error)) return false;
    options.loraConfig.frequency = parsed;
    options.gfskConfig.frequency = parsed;
    return true;
  }
  if(name == "power-dbm") {
    int64_t parsed = 0;
    if(!parseSigned(value, -128, 127, parsed)) {
      error = "invalid value for --power-dbm: " + value;
      return false;
    }
    options.loraConfig.power = static_cast<int8_t>(parsed);
    options.gfskConfig.power = static_cast<int8_t>(parsed);
    return true;
  }
  if(name == "bandwidth-hz") {
    return assignUnsigned(name, value, options.loraConfig.bandwidth,
                          std::numeric_limits<uint32_t>::max(), error);
  }
  if(name == "sf") {
    return assignUnsigned(name, value, options.loraConfig.spreadingFactor, 255, error);
  }
  if(name == "cr") {
    return assignUnsigned(name, value, options.loraConfig.codingRate, 255, error);
  }
  if(name == "sync-word") {
    return assignUnsigned(name, value, options.loraConfig.syncWord, 255, error);
  }
  if(name == "preamble") {
    uint16_t parsed = 0;
    if(!assignUnsigned(name, value, parsed, 65535, error)) return false;
    options.loraConfig.preambleLength = parsed;
    options.gfskConfig.preambleLength = parsed;
    return true;
  }
  if(name == "crc") {
    if(value != "0" && value != "1") {
      error = "invalid --crc: expected 0 or 1";
      return false;
    }
    options.crc.len = value == "1" ? 2 : 0;
    return true;
  }
  if(name == "crc-len") {
    return assignUnsigned(name, value, options.crc.len, 2, error);
  }
  if(name == "crc-init") {
    return assignUnsigned(name, value, options.crc.initial,
                          std::numeric_limits<uint32_t>::max(), error);
  }
  if(name == "crc-poly") {
    return assignUnsigned(name, value, options.crc.polynomial,
                          std::numeric_limits<uint32_t>::max(), error);
  }
  if(name == "crc-invert" || name == "whitening") {
    if(value != "0" && value != "1") {
      error = "invalid --" + name + ": expected 0 or 1";
      return false;
    }
    if(name == "crc-invert") options.crc.inverted = (value == "1");
    else options.whitening = (value == "1");
    return true;
  }
  if(name == "bit-rate") {
    return assignUnsigned(name, value, options.gfskConfig.bitRate,
                          std::numeric_limits<uint32_t>::max(), error);
  }
  if(name == "freq-deviation") {
    return assignUnsigned(name, value, options.gfskConfig.frequencyDeviation,
                          std::numeric_limits<uint32_t>::max(), error);
  }
  if(name == "rx-bandwidth") {
    return assignUnsigned(name, value, options.gfskConfig.receiverBandwidth,
                          std::numeric_limits<uint32_t>::max(), error);
  }
  if(name == "sync-word-hex") {
    if(!parseHex(value, options.syncWordHex, 8, false)) {
      error = "invalid --sync-word-hex: expected 1..8 bytes of hexadecimal";
      return false;
    }
    return true;
  }
  if(name == "header-mode") {
    if(iequals(value, "explicit")) {
      options.headerMode = HeaderMode::Explicit;
      return true;
    }
    if(iequals(value, "implicit")) {
      options.headerMode = HeaderMode::Implicit;
      return true;
    }
    error = "invalid --header-mode: expected explicit or implicit";
    return false;
  }
  if(name == "packet-length-mode") {
    if(iequals(value, "variable")) {
      options.packetLengthMode = PacketLengthMode::Variable;
      return true;
    }
    if(iequals(value, "fixed")) {
      options.packetLengthMode = PacketLengthMode::Fixed;
      return true;
    }
    error = "invalid --packet-length-mode: expected fixed or variable";
    return false;
  }
  if(name == "packet-length") {
    if(!assignUnsigned(name, value, options.packetLength, 255, error)) {
      return false;
    }
    options.packetLengthSet = true;
    return true;
  }
  if(name == "operation") {
    std::string operation = value;
    std::transform(operation.begin(), operation.end(), operation.begin(), [](unsigned char c) {
      return static_cast<char>(std::tolower(c));
    });
    std::replace(operation.begin(), operation.end(), '-', '_');
    if(operation == "rx_blocking") options.operation = Operation::RxBlocking;
    else if(operation == "rx_interrupt") options.operation = Operation::RxInterrupt;
    else if(operation == "tx_blocking") options.operation = Operation::TxBlocking;
    else if(operation == "tx_interrupt") options.operation = Operation::TxInterrupt;
    else {
      error = "invalid --operation: expected rx_blocking, rx_interrupt, tx_blocking, or tx_interrupt";
      return false;
    }
    return true;
  }
  if(name == "payload-hex") {
    if(!parseHex(value, options.payload, kMaxPacketLength, true)) {
      error = "invalid --payload-hex: expected at most 255 bytes of hexadecimal";
      return false;
    }
    return true;
  }
  if(name == "timeout-ms") {
    return assignUnsigned(name, value, options.timeoutMs,
                          std::numeric_limits<uint32_t>::max(), error);
  }
  if(name == "ready-file") {
    if(value.empty()) {
      error = "--ready-file cannot be empty";
      return false;
    }
    options.readyFile = value;
    return true;
  }
  if(name == "go-file") {
    if(value.empty()) {
      error = "--go-file cannot be empty";
      return false;
    }
    options.goFile = value;
    return true;
  }
  if(name == "go-timeout-ms") {
    return assignUnsigned(name, value, options.goTimeoutMs,
                          std::numeric_limits<uint32_t>::max(), error);
  }
  error = "unknown option --" + name;
  return false;
}

bool validateOptions(Options& options, const std::set<std::string>& seen,
                     std::string& error) {
  const char* common[] = {
    "module", "spi-speed", "cs", "irq", "rst", "gpio", "tcxo", "rf-switch", "modem",
    "frequency-hz", "power-dbm", "operation", "payload-hex",
    "timeout-ms", "ready-file", "go-file", "go-timeout-ms",
  };
  for(const char* name : common) {
    if(seen.count(name) == 0) {
      error = std::string("missing required option --") + name;
      return false;
    }
  }
  if(seen.count("crc-len") == 0 && seen.count("crc") == 0) {
    error = "missing required CRC option --crc-len";
    return false;
  }
  if(options.rfSwitchEnabled) {
    if(options.rfSwitchBoard != nullptr) {
      if(seen.count("rf-switch-pins") || seen.count("rf-switch-mode")) {
        error = "named RF-switch profiles cannot be combined with custom pin/mode options";
        return false;
      }
    } else {
      if(seen.count("rf-switch-pins") == 0 || options.rfSwitchModeCount == 0) {
        error = "custom RF switch requires --rf-switch-pins and at least one --rf-switch-mode";
        return false;
      }
      options.rfSwitchTable[options.rfSwitchModeCount] = {Module::MODE_END_OF_TABLE, {}};
    }
  } else if(seen.count("rf-switch-pins") || seen.count("rf-switch-mode")) {
    error = "RF-switch pin/mode options require --rf-switch custom";
    return false;
  }
  if(options.modem == Modem::LoRa) {
    const char* lora[] = {"bandwidth-hz", "sf", "cr", "sync-word", "preamble"};
    for(const char* name : lora) {
      if(seen.count(name) == 0) {
        error = std::string("missing required LoRa option --") + name;
        return false;
      }
    }
    if(seen.count("packet-length-mode")) {
      error = "--packet-length-mode is only valid for GFSK";
      return false;
    }
    if(options.headerMode == HeaderMode::Implicit) {
      if(!options.packetLengthSet) {
        options.packetLength = options.payload.size();
      }
      if(options.packetLength == 0 || options.packetLength != options.payload.size()) {
        error = "implicit LoRa --packet-length must match a non-empty payload";
        return false;
      }
    } else if(seen.count("packet-length")) {
      error = "--packet-length is only valid for implicit LoRa or GFSK";
      return false;
    }
    if(options.loraConfig.spreadingFactor < 5 || options.loraConfig.spreadingFactor > 12) {
      error = "--sf must be in the range 5..12";
      return false;
    }
    if(options.loraConfig.codingRate < 4 || options.loraConfig.codingRate > 8) {
      error = "--cr must be in the range 4..8";
      return false;
    }
    if(options.loraConfig.bandwidth == 0 || options.loraConfig.preambleLength == 0) {
      error = "LoRa bandwidth and preamble must be nonzero";
      return false;
    }
  } else {
    const char* gfsk[] = {
      "bit-rate", "freq-deviation", "rx-bandwidth", "sync-word-hex",
      "preamble", "whitening",
    };
    for(const char* name : gfsk) {
      if(seen.count(name) == 0) {
        error = std::string("missing required GFSK option --") + name;
        return false;
      }
    }
    if(seen.count("header-mode")) {
      error = "--header-mode is only valid for LoRa";
      return false;
    }
    if(!options.packetLengthSet) {
      options.packetLength = options.packetLengthMode == PacketLengthMode::Fixed ?
                             options.payload.size() : RADIOLIB_LR11X0_MAX_PACKET_LENGTH;
    }
    if(options.packetLength == 0 ||
       (options.packetLengthMode == PacketLengthMode::Fixed &&
        options.packetLength != options.payload.size()) ||
       (options.packetLengthMode == PacketLengthMode::Variable &&
        options.packetLength < options.payload.size())) {
      error = "GFSK packet length is inconsistent with the payload or selected mode";
      return false;
    }
    if(options.gfskConfig.bitRate == 0 || options.gfskConfig.receiverBandwidth == 0 ||
       options.gfskConfig.preambleLength == 0) {
      error = "GFSK bit rate, receiver bandwidth, and preamble must be nonzero";
      return false;
    }
  }
  const uint32_t frequency = options.modem == Modem::LoRa ?
                             options.loraConfig.frequency : options.gfskConfig.frequency;
  if(frequency == 0 || options.spiSpeed == 0) {
    error = "frequency and SPI speed must be nonzero";
    return false;
  }
  if(options.timeoutMs == 0 || options.goTimeoutMs == 0) {
    error = "timeout values must be nonzero";
    return false;
  }
  if(options.irq == RADIOLIB_NC) {
    error = "--irq must be a GPIO number for LR1120 operation";
    return false;
  }
  if(options.readyFile == options.goFile) {
    error = "--ready-file and --go-file must be different";
    return false;
  }
  return true;
}

bool parseArgs(int argc, char** argv, Options& options, std::string& error) {
  std::set<std::string> seen;
  for(int i = 1; i < argc; ++i) {
    std::string argument(argv[i]);
    if(argument == "--help" || argument == "-h") {
      options.help = true;
      continue;
    }
    if(argument.rfind("--", 0) != 0) {
      error = "unexpected positional argument: " + argument;
      return false;
    }
    const size_t equals = argument.find('=');
    std::string name;
    std::string value;
    if(equals == std::string::npos) {
      name = argument.substr(2);
      if(i + 1 >= argc) {
        error = "missing value for --" + name;
        return false;
      }
      value = argv[++i];
    } else {
      name = argument.substr(2, equals - 2);
      value = argument.substr(equals + 1);
    }
    if(knownOptions().count(name) == 0) {
      error = "unknown option --" + name;
      return false;
    }
    if(name != "rf-switch-mode" && !seen.insert(name).second) {
      error = "duplicate option --" + name;
      return false;
    }
    seen.insert(name);
    if(!assignOption(name, value, options, error)) {
      return false;
    }
  }
  if(options.help) {
    return true;
  }
  return validateOptions(options, seen, error);
}

std::string hexEncode(const uint8_t* data, size_t length) {
  static constexpr char digits[] = "0123456789ABCDEF";
  std::string result;
  result.reserve(length * 2);
  for(size_t i = 0; i < length; ++i) {
    result.push_back(digits[(data[i] >> 4) & 0x0F]);
    result.push_back(digits[data[i] & 0x0F]);
  }
  return result;
}

std::string jsonEscape(const std::string& text) {
  std::ostringstream out;
  out << std::hex << std::uppercase;
  for(unsigned char c : text) {
    switch(c) {
      case '"': out << "\\\""; break;
      case '\\': out << "\\\\"; break;
      case '\b': out << "\\b"; break;
      case '\f': out << "\\f"; break;
      case '\n': out << "\\n"; break;
      case '\r': out << "\\r"; break;
      case '\t': out << "\\t"; break;
      default:
        if(c < 0x20) {
          out << "\\u00" << std::setw(2) << std::setfill('0')
              << static_cast<unsigned int>(c) << std::setfill(' ');
        } else {
          out << static_cast<char>(c);
        }
    }
  }
  return out.str();
}

std::string jsonDouble(double value, int precision = 17) {
  if(!std::isfinite(value)) {
    return "null";
  }
  std::ostringstream out;
  out.imbue(std::locale::classic());
  out << std::setprecision(precision) << value;
  return out.str();
}

std::string jsonDuration(double value) {
  if(!std::isfinite(value)) {
    return "null";
  }
  std::ostringstream out;
  out.imbue(std::locale::classic());
  out << std::fixed << std::setprecision(3) << value;
  return out.str();
}

std::string statusText(int status) {
  switch(status) {
    case RADIOLIB_ERR_NONE: return "success";
    case RADIOLIB_ERR_UNKNOWN: return "RADIOLIB_ERR_UNKNOWN";
    case RADIOLIB_ERR_CHIP_NOT_FOUND: return "RADIOLIB_ERR_CHIP_NOT_FOUND";
    case RADIOLIB_ERR_PACKET_TOO_LONG: return "RADIOLIB_ERR_PACKET_TOO_LONG";
    case RADIOLIB_ERR_TX_TIMEOUT: return "RADIOLIB_ERR_TX_TIMEOUT";
    case RADIOLIB_ERR_RX_TIMEOUT: return "RADIOLIB_ERR_RX_TIMEOUT";
    case RADIOLIB_ERR_CRC_MISMATCH: return "RADIOLIB_ERR_CRC_MISMATCH";
    case RADIOLIB_ERR_INVALID_BANDWIDTH: return "RADIOLIB_ERR_INVALID_BANDWIDTH";
    case RADIOLIB_ERR_INVALID_SPREADING_FACTOR: return "RADIOLIB_ERR_INVALID_SPREADING_FACTOR";
    case RADIOLIB_ERR_INVALID_CODING_RATE: return "RADIOLIB_ERR_INVALID_CODING_RATE";
    case RADIOLIB_ERR_INVALID_FREQUENCY: return "RADIOLIB_ERR_INVALID_FREQUENCY";
    case RADIOLIB_ERR_INVALID_OUTPUT_POWER: return "RADIOLIB_ERR_INVALID_OUTPUT_POWER";
    case RADIOLIB_ERR_INVALID_PREAMBLE_LENGTH: return "RADIOLIB_ERR_INVALID_PREAMBLE_LENGTH";
    case RADIOLIB_ERR_WRONG_MODEM: return "RADIOLIB_ERR_WRONG_MODEM";
    case RADIOLIB_ERR_INVALID_BIT_RATE: return "RADIOLIB_ERR_INVALID_BIT_RATE";
    case RADIOLIB_ERR_INVALID_FREQUENCY_DEVIATION: return "RADIOLIB_ERR_INVALID_FREQUENCY_DEVIATION";
    case RADIOLIB_ERR_INVALID_RX_BANDWIDTH: return "RADIOLIB_ERR_INVALID_RX_BANDWIDTH";
    case RADIOLIB_ERR_INVALID_SYNC_WORD: return "RADIOLIB_ERR_INVALID_SYNC_WORD";
    case RADIOLIB_ERR_INVALID_CRC_CONFIGURATION: return "RADIOLIB_ERR_INVALID_CRC_CONFIGURATION";
    case RADIOLIB_ERR_INVALID_TCXO_VOLTAGE: return "RADIOLIB_ERR_INVALID_TCXO_VOLTAGE";
    case RADIOLIB_ERR_INVALID_RX_PERIOD: return "RADIOLIB_ERR_INVALID_RX_PERIOD";
    case kErrParse: return "argument parsing failed";
    case kErrNotRun: return "operation not run";
    case kErrSync: return "ready/go synchronization failed";
    case kErrIo: return "file I/O failed";
    case kErrInternal: return "internal runner error";
    default: return "RadioLib status " + std::to_string(status);
  }
}

std::string callError(const char* call, int status) {
  return std::string(call) + " failed: " + statusText(status) +
         " (code " + std::to_string(status) + ")";
}

void emitResult(const Result& result) {
  std::cout << "{\"init_status\":" << result.initStatus
            << ",\"operation_status\":" << result.operationStatus
            << ",\"cleanup_status\":" << result.cleanupStatus
            << ",\"received_hex\":\"" << result.receivedHex << "\""
            << ",\"packet_length\":" << result.packetLength
            << ",\"rssi\":" << (result.hasMetrics ? jsonDouble(result.rssi, 9) : "null")
            << ",\"snr\":" << (result.hasMetrics ? jsonDouble(result.snr, 9) : "null")
            << ",\"frequency_error\":"
            << (result.hasMetrics ? std::to_string(result.frequencyError) : "null")
            << ",\"irq_count\":" << result.irqCount
            << ",\"duration_ms\":" << jsonDuration(result.durationMs)
            << ",\"error\":\"" << jsonEscape(result.error) << "\"}\n";
}

void printUsage() {
  std::cerr << "Usage: hil_runner [required options from the file header]\n"
            << "  --help prints this message; no hardware is accessed.\n";
}

enum class Phase {
  Init,
  Sync,
  Operation,
  Cleanup,
};

class Runner {
  public:
    Runner(const Options& options, Result& result) : options_(options), result_(result) {}

    void run() {
      try {
        phase_ = Phase::Init;
        if(initialize()) {
          phase_ = Phase::Sync;
          if(synchronize()) {
            phase_ = Phase::Operation;
            operate();
          }
        }
      } catch(const std::exception& e) {
        handleException(e.what());
      } catch(...) {
        handleException("unknown exception");
      }
      cleanup();
    }

  private:
    const Options& options_;
    Result& result_;
    Phase phase_ = Phase::Init;
    std::unique_ptr<PiHal> hal_;
    std::unique_ptr<Module> module_;
    std::unique_ptr<LR1120> radio_;
    uint32_t boardRfSwitchPins[Module::RFSWITCH_MAX_PINS] = {
      RADIOLIB_NC, RADIOLIB_NC, RADIOLIB_NC, RADIOLIB_NC, RADIOLIB_NC,
    };
    Module::RfSwitchMode_t boardRfSwitchTable[8] = {};
    bool halInitAttempted_ = false;
    bool moduleInitAttempted_ = false;
    bool moduleTerminated_ = false;
    bool halTerminated_ = false;
    bool radioReady_ = false;
    bool irqAttached_ = false;
    bool txActive_ = false;
    bool rxActive_ = false;

    void addError(const char* stage, const std::string& message) {
      const std::string full = std::string(stage) + ": " + message;
      if(!result_.error.empty()) {
        result_.error += "; ";
      }
      result_.error += full;
      std::cerr << "hil_runner: " << full << '\n';
    }

    void initError(int status, const std::string& message) {
      if(result_.initStatus == kErrNotRun || result_.initStatus == RADIOLIB_ERR_NONE) {
        result_.initStatus = status;
      }
      addError("init", message);
    }

    void operationError(int status, const std::string& message) {
      if(result_.operationStatus == kErrNotRun || result_.operationStatus == RADIOLIB_ERR_NONE) {
        result_.operationStatus = status;
      }
      addError("operation", message);
    }

    void cleanupError(int status, const std::string& message) {
      if(result_.cleanupStatus == RADIOLIB_ERR_NONE) {
        result_.cleanupStatus = status;
      }
      addError("cleanup", message);
    }

    void handleException(const std::string& message) {
      if(phase_ == Phase::Init) {
        initError(kErrInternal, message);
      } else if(phase_ == Phase::Sync) {
        operationError(kErrSync, message);
      } else if(phase_ == Phase::Operation) {
        operationError(kErrInternal, message);
      } else {
        cleanupError(kErrInternal, message);
      }
    }

    bool initialize() {
      hal_ = std::make_unique<PiHal>(static_cast<uint8_t>(options_.spiChannel), options_.spiSpeed, 0, 0);
      module_ = std::make_unique<Module>(hal_.get(), options_.cs, options_.irq,
                                         options_.rst, options_.gpio);
      radio_ = std::make_unique<LR1120>(module_.get());
      radio_->tcxoVoltage = options_.tcxoVoltage;
      if(options_.rfSwitchBoard != nullptr) {
        for(size_t i = 0; i < Module::RFSWITCH_MAX_PINS; ++i) {
          boardRfSwitchPins[i] = options_.rfSwitchBoard->pins[i];
        }
        for(size_t i = 0; i < 8; ++i) {
          boardRfSwitchTable[i].mode = options_.rfSwitchBoard->modes[i].mode;
          for(size_t j = 0; j < Module::RFSWITCH_MAX_PINS; ++j) {
            boardRfSwitchTable[i].values[j] =
              options_.rfSwitchBoard->modes[i].values[j] == RfSwitchConfig::kLow ?
              hal_->GpioLevelLow : hal_->GpioLevelHigh;
          }
        }
        radio_->setRfSwitchTable(boardRfSwitchPins, boardRfSwitchTable);
      } else if(options_.rfSwitchEnabled) {
        radio_->setRfSwitchTable(options_.rfSwitchPins, options_.rfSwitchTable);
      }

      if(options_.gpio != RADIOLIB_NC) {
        hal_->pullUpDown(options_.gpio, true, true);
      }
      if(options_.irq != RADIOLIB_NC) {
        hal_->pullUpDown(options_.irq, true, true);
      }

      halInitAttempted_ = true;
      int16_t state = hal_->init();
      if(state != RADIOLIB_ERR_NONE) {
        initError(state, callError("PiHal::init", state));
        return false;
      }

      moduleInitAttempted_ = true;
      state = module_->init();
      if(state != RADIOLIB_ERR_NONE) {
        initError(state, callError("Module::init", state));
        return false;
      }

      if(options_.modem == Modem::LoRa) {
        state = radio_->begin(options_.loraConfig);
        if(state != RADIOLIB_ERR_NONE) {
          if(state == RADIOLIB_ERR_CHIP_NOT_FOUND) {
            moduleTerminated_ = true;
            halTerminated_ = true;
          }
          initError(state, callError("LR1120::begin(LoRa)", state));
          return false;
        }
        radioReady_ = true;
        state = radio_->setCRC(options_.crc.len, options_.crc.initial,
                               options_.crc.polynomial, options_.crc.inverted);
        if(state != RADIOLIB_ERR_NONE) {
          initError(state, callError("LR1120::setCRC(LoRa)", state));
          return false;
        }
        if(options_.headerMode == HeaderMode::Implicit) {
          state = radio_->implicitHeader(options_.packetLength);
        } else {
          state = radio_->explicitHeader();
        }
        if(state != RADIOLIB_ERR_NONE) {
          initError(state, callError("LR1120::setHeaderType(LoRa)", state));
          return false;
        }
      } else {
        state = radio_->beginGFSK(options_.gfskConfig);
        if(state != RADIOLIB_ERR_NONE) {
          if(state == RADIOLIB_ERR_CHIP_NOT_FOUND) {
            moduleTerminated_ = true;
            halTerminated_ = true;
          }
          initError(state, callError("LR1120::beginGFSK", state));
          return false;
        }
        radioReady_ = true;
        std::vector<uint8_t> syncWord = options_.syncWordHex;
        state = radio_->setSyncWord(syncWord.data(), syncWord.size());
        if(state != RADIOLIB_ERR_NONE) {
          initError(state, callError("LR1120::setSyncWord(GFSK)", state));
          return false;
        }
        state = radio_->setCRC(options_.crc.len, options_.crc.initial,
                               options_.crc.polynomial, options_.crc.inverted);
        if(state != RADIOLIB_ERR_NONE) {
          initError(state, callError("LR1120::setCRC(GFSK)", state));
          return false;
        }
        state = radio_->setWhitening(options_.whitening);
        if(state != RADIOLIB_ERR_NONE) {
          initError(state, callError("LR1120::setWhitening", state));
          return false;
        }
        if(options_.packetLengthMode == PacketLengthMode::Fixed) {
          state = radio_->fixedPacketLengthMode(options_.packetLength);
        } else if(options_.packetLength != RADIOLIB_LR11X0_MAX_PACKET_LENGTH) {
          // beginGFSK already selects the default variable mode.
          state = radio_->variablePacketLengthMode(options_.packetLength);
        }
        if(state != RADIOLIB_ERR_NONE) {
          initError(state, callError("LR1120::setPacketMode(GFSK)", state));
          return false;
        }
      }
      radioReady_ = true;
      result_.initStatus = RADIOLIB_ERR_NONE;
      return true;
    }

    bool synchronize() {
      std::ofstream ready(options_.readyFile, std::ios::trunc);
      if(!ready) {
        operationError(kErrIo, "cannot write ready file: " + options_.readyFile);
        return false;
      }
      ready << "ready\n";
      ready.close();
      if(!ready) {
        operationError(kErrIo, "cannot finish ready file: " + options_.readyFile);
        return false;
      }

      const auto deadline = std::chrono::steady_clock::now() +
                            std::chrono::milliseconds(options_.goTimeoutMs);
      while(true) {
        std::ifstream go(options_.goFile);
        if(go.good()) {
          return true;
        }
        if(std::chrono::steady_clock::now() >= deadline) {
          operationError(kErrSync, "timed out waiting for go file: " + options_.goFile);
          return false;
        }
        if(hal_) {
          hal_->yield();
        } else {
          std::this_thread::yield();
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
      }
    }

    void detachIrq() {
      if(irqAttached_ && radio_) {
        radio_->clearIrqAction();
        irqAttached_ = false;
      }
    }

    void resetIrq() {
      gIrqCount.store(0, std::memory_order_relaxed);
      gIrqFlag.store(false, std::memory_order_release);
      result_.irqCount = 0;
    }

    bool waitForIrq() {
      const auto deadline = std::chrono::steady_clock::now() +
                            std::chrono::milliseconds(options_.timeoutMs);
      while(!gIrqFlag.load(std::memory_order_acquire)) {
        if(std::chrono::steady_clock::now() >= deadline) {
          break;
        }
        if(hal_) {
          hal_->yield();
        } else {
          std::this_thread::yield();
        }
      }
      result_.irqCount = gIrqCount.load(std::memory_order_relaxed);
      return gIrqFlag.load(std::memory_order_acquire);
    }

    bool rawRxTimeout(uint32_t& raw) const {
      if(options_.timeoutMs > std::numeric_limits<uint32_t>::max() / 1000ULL) {
        return false;
      }
      const double calculated = static_cast<double>(options_.timeoutMs) * 1000.0 / 30.52;
      if(calculated <= 0 || calculated >= RADIOLIB_LR11X0_RX_TIMEOUT_INF) {
        return false;
      }
      raw = static_cast<uint32_t>(calculated);
      return true;
    }

    void captureMetrics() {
      result_.rssi = radio_->getRSSI();
      result_.snr = radio_->getSNR();
      result_.frequencyError = radio_->getFrequencyError();
      result_.hasMetrics = true;
    }

    int16_t executeOperation() {
      const uint8_t* payload = options_.payload.empty() ? nullptr : options_.payload.data();
      result_.irqCount = 0;

      const bool transmit = options_.operation == Operation::TxBlocking ||
                            options_.operation == Operation::TxInterrupt;
      const bool blocking = options_.operation == Operation::TxBlocking ||
                            options_.operation == Operation::RxBlocking;
      if(transmit) {
        if(blocking) {
          return radio_->transmit(payload, options_.payload.size());
        }

        resetIrq();
        radio_->setIrqAction(hilIrqCallback);
        irqAttached_ = true;
        int16_t state = radio_->startTransmit(payload, options_.payload.size());
        if(state != RADIOLIB_ERR_NONE) {
          detachIrq();
          return state;
        }
        txActive_ = true;
        const bool completed = waitForIrq();
        detachIrq();
        int16_t operationState = RADIOLIB_ERR_NONE;
        if(!completed) {
          operationState = RADIOLIB_ERR_TX_TIMEOUT;
        } else {
          const uint32_t irqFlags = radio_->getIrqFlags();
          if((irqFlags & RADIOLIB_LR11X0_IRQ_TIMEOUT) != 0) {
            operationState = RADIOLIB_ERR_TX_TIMEOUT;
          } else if((irqFlags & RADIOLIB_LR11X0_IRQ_TX_DONE) == 0) {
            operationState = RADIOLIB_ERR_UNKNOWN;
          }
        }
        const int16_t finishState = radio_->finishTransmit();
        txActive_ = false;
        if(finishState != RADIOLIB_ERR_NONE) {
          cleanupError(finishState, callError("LR1120::finishTransmit", finishState));
        }
        return operationState == RADIOLIB_ERR_NONE ? finishState : operationState;
      }

      if(blocking) {
        std::array<uint8_t, kMaxPacketLength> buffer{};
        size_t receiveLength = buffer.size();
        if(options_.modem == Modem::LoRa && options_.headerMode == HeaderMode::Implicit) {
          receiveLength = options_.packetLength;
        }
        const int16_t state = radio_->receive(
          buffer.data(), receiveLength, static_cast<RadioLibTime_t>(options_.timeoutMs));
        if(state == RADIOLIB_ERR_NONE || state == RADIOLIB_ERR_CRC_MISMATCH) {
          const size_t length = radio_->getPacketLength();
          if(length > kMaxPacketLength) {
            return RADIOLIB_ERR_PACKET_TOO_LONG;
          }
          result_.packetLength = length;
          result_.receivedHex = hexEncode(buffer.data(), length);
          captureMetrics();
        }
        return state;
      }

      uint32_t rawTimeout = 0;
      if(!rawRxTimeout(rawTimeout)) {
        return RADIOLIB_ERR_INVALID_RX_PERIOD;
      }
      resetIrq();
      radio_->setIrqAction(hilIrqCallback);
      irqAttached_ = true;
      int16_t state = radio_->startReceive(rawTimeout);
      if(state != RADIOLIB_ERR_NONE) {
        detachIrq();
        return state;
      }
      rxActive_ = true;
      const bool completed = waitForIrq();
      detachIrq();
      int16_t operationState = completed ? RADIOLIB_ERR_NONE : RADIOLIB_ERR_RX_TIMEOUT;

      if(completed) {
        const uint32_t irqFlags = radio_->getIrqFlags();
        if((irqFlags & RADIOLIB_LR11X0_IRQ_TIMEOUT) != 0) {
          operationState = RADIOLIB_ERR_RX_TIMEOUT;
        } else {
          const size_t length = radio_->getPacketLength();
          if(length > kMaxPacketLength) {
            operationState = RADIOLIB_ERR_PACKET_TOO_LONG;
          } else {
            std::array<uint8_t, kMaxPacketLength> buffer{};
            const int16_t readState = radio_->readData(buffer.data(), buffer.size());
            size_t receivedLength = length;
            if(receivedLength == 0) {
              receivedLength = radio_->getPacketLength();
            }
            if(receivedLength > kMaxPacketLength) {
              operationState = RADIOLIB_ERR_PACKET_TOO_LONG;
            } else {
              result_.packetLength = receivedLength;
              result_.receivedHex = hexEncode(buffer.data(), receivedLength);
              captureMetrics();
              if(readState != RADIOLIB_ERR_NONE) {
                operationState = readState;
              }
            }
          }
        }
      }

      const int16_t finishState = radio_->finishReceive();
      rxActive_ = false;
      if(finishState != RADIOLIB_ERR_NONE) {
        cleanupError(finishState, callError("LR1120::finishReceive", finishState));
      }
      if(operationState == RADIOLIB_ERR_NONE && finishState != RADIOLIB_ERR_NONE) {
        operationState = finishState;
      }
      return operationState;
    }

    void operate() {
      const auto start = std::chrono::steady_clock::now();
      int16_t state = RADIOLIB_ERR_NONE;
      bool errorReported = false;
      try {
        state = executeOperation();
      } catch(const std::exception& e) {
        state = kErrInternal;
        operationError(state, e.what());
        errorReported = true;
      } catch(...) {
        state = kErrInternal;
        operationError(state, "unknown exception during radio operation");
        errorReported = true;
      }
      const auto finish = std::chrono::steady_clock::now();
      result_.durationMs = std::chrono::duration<double, std::milli>(finish - start).count();
      result_.operationStatus = state;
      if(state != RADIOLIB_ERR_NONE && !errorReported) {
        operationError(state, statusText(state));
      }
    }

    void cleanup() {
      phase_ = Phase::Cleanup;
      try {
        detachIrq();
      } catch(const std::exception& e) {
        cleanupError(kErrInternal, e.what());
      } catch(...) {
        cleanupError(kErrInternal, "unknown exception while detaching IRQ");
      }

      if(txActive_ && radio_) {
        try {
          const int16_t state = radio_->finishTransmit();
          txActive_ = false;
          if(state != RADIOLIB_ERR_NONE) {
            cleanupError(state, callError("LR1120::finishTransmit", state));
          }
        } catch(const std::exception& e) {
          txActive_ = false;
          cleanupError(kErrInternal, e.what());
        } catch(...) {
          txActive_ = false;
          cleanupError(kErrInternal, "unknown exception during finishTransmit");
        }
      }
      if(rxActive_ && radio_) {
        try {
          const int16_t state = radio_->finishReceive();
          rxActive_ = false;
          if(state != RADIOLIB_ERR_NONE) {
            cleanupError(state, callError("LR1120::finishReceive", state));
          }
        } catch(const std::exception& e) {
          rxActive_ = false;
          cleanupError(kErrInternal, e.what());
        } catch(...) {
          rxActive_ = false;
          cleanupError(kErrInternal, "unknown exception during finishReceive");
        }
      }

      if(radioReady_ && radio_ && !moduleTerminated_) {
        try {
          const int16_t state = radio_->standby();
          if(state != RADIOLIB_ERR_NONE) {
            cleanupError(state, callError("LR1120::standby", state));
          }
        } catch(const std::exception& e) {
          cleanupError(kErrInternal, e.what());
        } catch(...) {
          cleanupError(kErrInternal, "unknown exception during standby");
        }
      }

      if(module_ && moduleInitAttempted_ && !moduleTerminated_) {
        try {
          const int16_t state = module_->term();
          moduleTerminated_ = true;
          halTerminated_ = true;
          if(state != RADIOLIB_ERR_NONE) {
            cleanupError(state, callError("Module::term", state));
          }
        } catch(const std::exception& e) {
          cleanupError(kErrInternal, e.what());
        } catch(...) {
          cleanupError(kErrInternal, "unknown exception during Module::term");
        }
      } else if(hal_ && halInitAttempted_ && !halTerminated_) {
        try {
          const int16_t state = hal_->term();
          halTerminated_ = true;
          if(state != RADIOLIB_ERR_NONE) {
            cleanupError(state, callError("PiHal::term", state));
          }
        } catch(const std::exception& e) {
          cleanupError(kErrInternal, e.what());
        } catch(...) {
          cleanupError(kErrInternal, "unknown exception during PiHal::term");
        }
      }
    }
};

} // namespace

int main(int argc, char** argv) {
  Options options;
  Result result;
  std::string parseError;
  if(!parseArgs(argc, argv, options, parseError)) {
    result.initStatus = kErrParse;
    result.operationStatus = kErrNotRun;
    result.error = "parse: " + parseError;
    std::cerr << "hil_runner: " << result.error << '\n';
    emitResult(result);
    return 2;
  }
  if(options.help) {
    printUsage();
    emitResult(result);
    return 0;
  }

  try {
    Runner runner(options, result);
    runner.run();
  } catch(const std::exception& e) {
    result.initStatus = kErrInternal;
    result.error = "init: " + std::string(e.what());
    std::cerr << "hil_runner: " << result.error << '\n';
  } catch(...) {
    result.initStatus = kErrInternal;
    result.error = "init: unknown exception";
    std::cerr << "hil_runner: " << result.error << '\n';
  }

  emitResult(result);
  return (result.initStatus == RADIOLIB_ERR_NONE &&
          result.operationStatus == RADIOLIB_ERR_NONE &&
          result.cleanupStatus == RADIOLIB_ERR_NONE) ? 0 : 1;
}
