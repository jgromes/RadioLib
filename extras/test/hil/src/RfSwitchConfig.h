#if !defined(_RADIOLIB_RF_SWITCH_CONFIG_H)
#define _RADIOLIB_RF_SWITCH_CONFIG_H

#include "modules/LR11x0/LR11x0.h"

#include <cstring>

// Board RF-switch profiles. JSON configurations reference these identifiers.
#if !RADIOLIB_EXCLUDE_LR11X0

struct RfSwitchBoardConfig_t {
  const char* identifier;
  const uint32_t* pins;
  const Module::RfSwitchMode_t* modes;
};

namespace RfSwitchConfig {

// Logical levels; the HIL runner maps them to the active HAL levels.
constexpr uint32_t kLow = 0;
constexpr uint32_t kHigh = 1;

static const uint32_t gniceLr1120Pins[Module::RFSWITCH_MAX_PINS] = {
  RADIOLIB_LR11X0_DIO5, RADIOLIB_LR11X0_DIO6, RADIOLIB_LR11X0_DIO7,
  RADIOLIB_NC, RADIOLIB_NC,
};

static const Module::RfSwitchMode_t gniceLr1120Modes[8] = {
  {LR11x0::MODE_STBY,  {kLow,  kLow,  kLow,  kLow,  kLow}},
  {LR11x0::MODE_RX,    {kHigh, kLow,  kLow,  kLow,  kLow}},
  {LR11x0::MODE_TX,    {kLow,  kHigh, kLow,  kLow,  kLow}},
  {LR11x0::MODE_TX_HP, {kLow,  kHigh, kLow,  kLow,  kLow}},
  {LR11x0::MODE_TX_HF, {kLow,  kLow,  kLow,  kLow,  kLow}},
  {LR11x0::MODE_GNSS,  {kLow,  kLow,  kHigh, kLow,  kLow}},
  {LR11x0::MODE_WIFI,  {kLow,  kLow,  kLow,  kLow,  kLow}},
  {Module::MODE_END_OF_TABLE, {}},
};

static const RfSwitchBoardConfig_t supported[] = {
  {"gnice_lr1120", gniceLr1120Pins, gniceLr1120Modes},
};

inline const RfSwitchBoardConfig_t* find(const char* identifier) {
  if(identifier == nullptr) {
    return nullptr;
  }
  for(const auto& config : supported) {
    if(std::strcmp(identifier, config.identifier) == 0) {
      return &config;
    }
  }
  return nullptr;
}

} // namespace RfSwitchConfig

#endif

#endif
