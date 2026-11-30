#include "LoRaWAN.h"

#if !RADIOLIB_EXCLUDE_LORAWAN

const LoRaWANBand_t EU868 = {
  .bandNum = BandEU868,
  .bandType = RADIOLIB_LORAWAN_BAND_DYNAMIC,
  .freqMin = 863000000,
  .freqMax = 870000000,
  .freqMul = 100,
  .payloadLenMax = {  51,  51,  51, 115, 242, 242, 242, 242,  50, 115,  50, 115,   0,   0,   0 },
  .powerMax = 16,
  .powerNumSteps = 7,
  .dutyCycle = 36000,
  .dwellTimeUp = 0,
  .dwellTimeDn = 0,
  .txParamSupported = false,
  .txFreqs = {
    { .idx = 0, .freq = 868100000, .drMin = 0, .drMax = 5, .dr = 3 },
    { .idx = 1, .freq = 868300000, .drMin = 0, .drMax = 5, .dr = 3 },
    { .idx = 2, .freq = 868500000, .drMin = 0, .drMax = 5, .dr = 3 },
  },
  .numTxSpans = 0,
  .txSpans = {
    RADIOLIB_LORAWAN_CHANNEL_SPAN_NONE,
    RADIOLIB_LORAWAN_CHANNEL_SPAN_NONE
  },
  .rx1Span = RADIOLIB_LORAWAN_CHANNEL_SPAN_NONE,
  .rx1DrTable = {
    {    0,    0,    0,    0,    0,    0, 0x0F, 0x0F },
    {    1,    0,    0,    0,    0,    0, 0x0F, 0x0F },
    {    2,    1,    0,    0,    0,    0, 0x0F, 0x0F },
    {    3,    2,    1,    0,    0,    0, 0x0F, 0x0F },
    {    4,    3,    2,    1,    0,    0, 0x0F, 0x0F },
    {    5,    4,    3,    2,    1,    0, 0x0F, 0x0F },
    {    6,    5,    4,    3,    2,    1, 0x0F, 0x0F },
    {    7,    6,    5,    4,    3,    2, 0x0F, 0x0F },
    {    1,    0,    0,    0,    0,    0, 0x0F, 0x0F },
    {    2,    1,    0,    0,    0,    0, 0x0F, 0x0F },
    {    1,    0,    0,    0,    0,    0, 0x0F, 0x0F },
    {    2,    1,    0,    0,    0,    0, 0x0F, 0x0F },
    { 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F },
    { 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F },
    { 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F }
  },
  .rx2 = { .idx = 0, .freq = 869525000, .drMin = 0, .drMax = 7, .dr = 0 },
  .txWoR = {
    { .idx = 0, .freq = 865100000, .drMin = 3, .drMax = 3, .dr = 3 },
    { .idx = 1, .freq = 865500000, .drMin = 3, .drMax = 3, .dr = 3 }
  },
  .txAck = {
    { .idx = 0, .freq = 865300000, .drMin = 3, .drMax = 3, .dr = 3 },
    { .idx = 1, .freq = 865900000, .drMin = 3, .drMax = 3, .dr = 3 }
  },
  .dataRates = {
    { .modem = RADIOLIB_MODEM_LORA,   .dr = {.lora = {12, 125000, 5, false}}, .pc = {.lora = {8, false, true, true}}},
    { .modem = RADIOLIB_MODEM_LORA,   .dr = {.lora = {11, 125000, 5, false}}, .pc = {.lora = {8, false, true, true}}},
    { .modem = RADIOLIB_MODEM_LORA,   .dr = {.lora = {10, 125000, 5, false}}, .pc = {.lora = {8, false, true, false}}},
    { .modem = RADIOLIB_MODEM_LORA,   .dr = {.lora = { 9, 125000, 5, false}}, .pc = {.lora = {8, false, true, false}}},
    { .modem = RADIOLIB_MODEM_LORA,   .dr = {.lora = { 8, 125000, 5, false}}, .pc = {.lora = {8, false, true, false}}},
    { .modem = RADIOLIB_MODEM_LORA,   .dr = {.lora = { 7, 125000, 5, false}}, .pc = {.lora = {8, false, true, false}}},
    { .modem = RADIOLIB_MODEM_LORA,   .dr = {.lora = { 7, 250000, 5, false}}, .pc = {.lora = {8, false, true, false}}},
    { .modem = RADIOLIB_MODEM_FSK,    .dr = {.fsk  = {50000, 25000}},  .pc = {.fsk  = {40, 24, 2}}},
    { .modem = RADIOLIB_MODEM_LRFHSS, .dr = {.lrFhss = {2, 3, 1}},     .pc = {.lrFhss = {3}}},
    { .modem = RADIOLIB_MODEM_LRFHSS, .dr = {.lrFhss = {2, 1, 1}},     .pc = {.lrFhss = {2}}},
    { .modem = RADIOLIB_MODEM_LRFHSS, .dr = {.lrFhss = {4, 3, 1}},     .pc = {.lrFhss = {3}}},
    { .modem = RADIOLIB_MODEM_LRFHSS, .dr = {.lrFhss = {4, 1, 1}},     .pc = {.lrFhss = {2}}},
    RADIOLIB_DATARATE_NONE,
    RADIOLIB_DATARATE_NONE,
    RADIOLIB_DATARATE_NONE
  }
};

const LoRaWANBand_t US915 = {
  .bandNum = BandUS915,
  .bandType = RADIOLIB_LORAWAN_BAND_FIXED,
  .freqMin = 902000000,
  .freqMax = 928000000,
  .freqMul = 100,
  .payloadLenMax = {  11,  53, 125, 242, 242,  50, 125,   0,  53, 129, 242, 242, 242, 242,   0 },
  .powerMax = 30,
  .powerNumSteps = 14,
  .dutyCycle = 0,
  .dwellTimeUp = RADIOLIB_LORAWAN_DWELL_TIME,
  .dwellTimeDn = 0,
  .txParamSupported = false,
  .txFreqs = {
    RADIOLIB_LORAWAN_CHANNEL_NONE,
    RADIOLIB_LORAWAN_CHANNEL_NONE,
    RADIOLIB_LORAWAN_CHANNEL_NONE
  },
  .numTxSpans = 2,
  .txSpans = {
    {
      .numChannels = 64,
      .freqStart = 902300000,
      .freqStep = 200000,
      .drMin = 0,
      .drMax = 3,
      .drJoinRequest = 0
    },
    {
      .numChannels = 8,
      .freqStart = 903000000,
      .freqStep = 1600000,
      .drMin = 4,
      .drMax = 4,
      .drJoinRequest = 4
    }
  },
  .rx1Span = {
    .numChannels = 8,
    .freqStart = 923300000,
    .freqStep = 600000,
    .drMin = 8,
    .drMax = 13,
    .drJoinRequest = RADIOLIB_LORAWAN_DATA_RATE_UNUSED 
  },
  .rx1DrTable = {
    {   10,    9,    8,    8, 0x0F, 0x0F, 0x0F, 0x0F },
    {   11,   10,    9,    8, 0x0F, 0x0F, 0x0F, 0x0F },
    {   12,   11,   10,    9, 0x0F, 0x0F, 0x0F, 0x0F },
    {   13,   12,   11,   10, 0x0F, 0x0F, 0x0F, 0x0F },
    {   13,   13,   12,   11, 0x0F, 0x0F, 0x0F, 0x0F },
    {   10,    9,    8,    8, 0x0F, 0x0F, 0x0F, 0x0F },
    {   11,   10,    9,    8, 0x0F, 0x0F, 0x0F, 0x0F },
    { 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F },
    { 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F },
    { 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F },
    { 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F },
    { 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F },
    { 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F },
    { 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F },
    { 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F }
  },
  .rx2 = { .idx = 0, .freq = 923300000, .drMin = 8, .drMax = 13, .dr = 8 },
  .txWoR = {
    { .idx = 0, .freq = 916700000, .drMin = 10, .drMax = 10, .dr = 10 },
    { .idx = 1, .freq = 919900000, .drMin = 10, .drMax = 10, .dr = 10 }
  },
  .txAck = {
    { .idx = 0, .freq = 918300000, .drMin = 10, .drMax = 10, .dr = 10 },
    { .idx = 1, .freq = 921500000, .drMin = 10, .drMax = 10, .dr = 10 }
  },
  .dataRates = {
    { .modem = RADIOLIB_MODEM_LORA,   .dr = {.lora = {10, 125000, 5, false}}, .pc = {.lora = {8, false, true, false}}},
    { .modem = RADIOLIB_MODEM_LORA,   .dr = {.lora = { 9, 125000, 5, false}}, .pc = {.lora = {8, false, true, false}}},
    { .modem = RADIOLIB_MODEM_LORA,   .dr = {.lora = { 8, 125000, 5, false}}, .pc = {.lora = {8, false, true, false}}},
    { .modem = RADIOLIB_MODEM_LORA,   .dr = {.lora = { 7, 125000, 5, false}}, .pc = {.lora = {8, false, true, false}}},
    { .modem = RADIOLIB_MODEM_LORA,   .dr = {.lora = { 8, 500000, 5, false}}, .pc = {.lora = {8, false, true, false}}},
    { .modem = RADIOLIB_MODEM_LRFHSS, .dr = {.lrFhss = {8, 3, 0}},     .pc = {.lrFhss = {3}}},
    { .modem = RADIOLIB_MODEM_LRFHSS, .dr = {.lrFhss = {8, 1, 0}},     .pc = {.lrFhss = {2}}},
    RADIOLIB_DATARATE_NONE,
    { .modem = RADIOLIB_MODEM_LORA,   .dr = {.lora = {12, 500000, 5, false}}, .pc = {.lora = {8, false, true, false}}},
    { .modem = RADIOLIB_MODEM_LORA,   .dr = {.lora = {11, 500000, 5, false}}, .pc = {.lora = {8, false, true, false}}},
    { .modem = RADIOLIB_MODEM_LORA,   .dr = {.lora = {10, 500000, 5, false}}, .pc = {.lora = {8, false, true, false}}},
    { .modem = RADIOLIB_MODEM_LORA,   .dr = {.lora = { 9, 500000, 5, false}}, .pc = {.lora = {8, false, true, false}}},
    { .modem = RADIOLIB_MODEM_LORA,   .dr = {.lora = { 8, 500000, 5, false}}, .pc = {.lora = {8, false, true, false}}},
    { .modem = RADIOLIB_MODEM_LORA,   .dr = {.lora = { 7, 500000, 5, false}}, .pc = {.lora = {8, false, true, false}}},
    RADIOLIB_DATARATE_NONE
  }
};

const LoRaWANBand_t EU433 = {
  .bandNum = BandEU433,
  .bandType = RADIOLIB_LORAWAN_BAND_DYNAMIC,
  .freqMin = 433000000,
  .freqMax = 434000000,
  .freqMul = 100,
  .payloadLenMax = {  51,  51,  51, 115, 242, 242, 242, 242,   0,   0,   0,   0,   0,   0,   0 },
  .powerMax = 12,
  .powerNumSteps = 5,
  .dutyCycle = 36000,
  .dwellTimeUp = 0,
  .dwellTimeDn = 0,
  .txParamSupported = false,
  .txFreqs = {
    { .idx = 0, .freq = 433175000, .drMin = 0, .drMax = 5, .dr = 3 },
    { .idx = 1, .freq = 433375000, .drMin = 0, .drMax = 5, .dr = 3 },
    { .idx = 2, .freq = 433575000, .drMin = 0, .drMax = 5, .dr = 3 },
  },
  .numTxSpans = 0,
  .txSpans = {
    RADIOLIB_LORAWAN_CHANNEL_SPAN_NONE,
    RADIOLIB_LORAWAN_CHANNEL_SPAN_NONE
  },
  .rx1Span = RADIOLIB_LORAWAN_CHANNEL_SPAN_NONE,
  .rx1DrTable = {
    {    0,    0,    0,    0,    0,    0, 0x0F, 0x0F },
    {    1,    0,    0,    0,    0,    0, 0x0F, 0x0F },
    {    2,    1,    0,    0,    0,    0, 0x0F, 0x0F },
    {    3,    2,    1,    0,    0,    0, 0x0F, 0x0F },
    {    4,    3,    2,    1,    0,    0, 0x0F, 0x0F },
    {    5,    4,    3,    2,    1,    0, 0x0F, 0x0F },
    {    6,    5,    4,    3,    2,    1, 0x0F, 0x0F },
    {    7,    6,    5,    4,    3,    2, 0x0F, 0x0F },
    { 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F },
    { 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F },
    { 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F },
    { 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F },
    { 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F },
    { 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F },
    { 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F }
  },
  .rx2 = { .idx = 0, .freq = 434665000, .drMin = 0, .drMax = 7, .dr = 0 },
  .txWoR = {
    RADIOLIB_LORAWAN_CHANNEL_NONE,
    RADIOLIB_LORAWAN_CHANNEL_NONE
  },
  .txAck = {
    RADIOLIB_LORAWAN_CHANNEL_NONE,
    RADIOLIB_LORAWAN_CHANNEL_NONE
  },
  .dataRates = {
    { .modem = RADIOLIB_MODEM_LORA,   .dr = {.lora = {12, 125000, 5, false}}, .pc = {.lora = {8, false, true, true}}},
    { .modem = RADIOLIB_MODEM_LORA,   .dr = {.lora = {11, 125000, 5, false}}, .pc = {.lora = {8, false, true, true}}},
    { .modem = RADIOLIB_MODEM_LORA,   .dr = {.lora = {10, 125000, 5, false}}, .pc = {.lora = {8, false, true, false}}},
    { .modem = RADIOLIB_MODEM_LORA,   .dr = {.lora = { 9, 125000, 5, false}}, .pc = {.lora = {8, false, true, false}}},
    { .modem = RADIOLIB_MODEM_LORA,   .dr = {.lora = { 8, 125000, 5, false}}, .pc = {.lora = {8, false, true, false}}},
    { .modem = RADIOLIB_MODEM_LORA,   .dr = {.lora = { 7, 125000, 5, false}}, .pc = {.lora = {8, false, true, false}}},
    { .modem = RADIOLIB_MODEM_LORA,   .dr = {.lora = { 7, 250000, 5, false}}, .pc = {.lora = {8, false, true, false}}},
    { .modem = RADIOLIB_MODEM_FSK,    .dr = {.fsk  = {50000, 25000}},  .pc = {.fsk  = {40, 24, 2}}},
    RADIOLIB_DATARATE_NONE,
    RADIOLIB_DATARATE_NONE,
    RADIOLIB_DATARATE_NONE,
    RADIOLIB_DATARATE_NONE,
    RADIOLIB_DATARATE_NONE,
    RADIOLIB_DATARATE_NONE,
    RADIOLIB_DATARATE_NONE
  }
};

const LoRaWANBand_t AU915 = {
  .bandNum = BandAU915,
  .bandType = RADIOLIB_LORAWAN_BAND_FIXED,
  .freqMin = 915000000,
  .freqMax = 928000000,
  .freqMul = 100,
  .payloadLenMax = {  51,  51,  51, 115, 242, 242, 242,  50,  53, 129, 242, 242, 242, 242,   0 },
  .powerMax = 30,
  .powerNumSteps = 10,
  .dutyCycle = 0,
  .dwellTimeUp = RADIOLIB_LORAWAN_DWELL_TIME,
  .dwellTimeDn = 0,
  .txParamSupported = true,
  .txFreqs = {
    RADIOLIB_LORAWAN_CHANNEL_NONE,
    RADIOLIB_LORAWAN_CHANNEL_NONE,
    RADIOLIB_LORAWAN_CHANNEL_NONE
  },
  .numTxSpans = 2,
  .txSpans = {
    {
      .numChannels = 64,
      .freqStart = 915200000,
      .freqStep = 200000,
      .drMin = 0,
      .drMax = 5,
      .drJoinRequest = 2
    },
    {
      .numChannels = 8,
      .freqStart = 915900000,
      .freqStep = 1600000,
      .drMin = 6,
      .drMax = 6,
      .drJoinRequest = 6
    }
  },
  .rx1Span = {
    .numChannels = 8,
    .freqStart = 923300000,
    .freqStep = 600000,
    .drMin = 8,
    .drMax = 13,
    .drJoinRequest = RADIOLIB_LORAWAN_DATA_RATE_UNUSED 
  },
  .rx1DrTable = {
    {    8,    8,    8,    8,    8,    8, 0x0F, 0x0F },
    {    9,    8,    8,    8,    8,    8, 0x0F, 0x0F },
    {   10,    9,    8,    8,    8,    8, 0x0F, 0x0F },
    {   11,   10,    9,    8,    8,    8, 0x0F, 0x0F },
    {   12,   11,   10,    9,    8,    8, 0x0F, 0x0F },
    {   13,   12,   11,   10,    9,    8, 0x0F, 0x0F },
    {   13,   13,   12,   11,   10,    9, 0x0F, 0x0F },
    {    9,    8,    8,    8,    8,    8, 0x0F, 0x0F },
    { 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F },
    { 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F },
    { 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F },
    { 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F },
    { 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F },
    { 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F },
    { 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F }
  },
  .rx2 = { .idx = 0, .freq = 923300000, .drMin = 8, .drMax = 13, .dr = 8 },
  .txWoR = {
    { .idx = 0, .freq = 916700000, .drMin = 10, .drMax = 10, .dr = 10 },
    { .idx = 1, .freq = 919900000, .drMin = 10, .drMax = 10, .dr = 10 }
  },
  .txAck = {
    { .idx = 0, .freq = 918300000, .drMin = 10, .drMax = 10, .dr = 10 },
    { .idx = 1, .freq = 921500000, .drMin = 10, .drMax = 10, .dr = 10 }
  },
  .dataRates = {
    { .modem = RADIOLIB_MODEM_LORA,   .dr = {.lora = {12, 125000, 5, false}}, .pc = {.lora = {8, false, true, true}}},
    { .modem = RADIOLIB_MODEM_LORA,   .dr = {.lora = {11, 125000, 5, false}}, .pc = {.lora = {8, false, true, true}}},
    { .modem = RADIOLIB_MODEM_LORA,   .dr = {.lora = {10, 125000, 5, false}}, .pc = {.lora = {8, false, true, false}}},
    { .modem = RADIOLIB_MODEM_LORA,   .dr = {.lora = { 9, 125000, 5, false}}, .pc = {.lora = {8, false, true, false}}},
    { .modem = RADIOLIB_MODEM_LORA,   .dr = {.lora = { 8, 125000, 5, false}}, .pc = {.lora = {8, false, true, false}}},
    { .modem = RADIOLIB_MODEM_LORA,   .dr = {.lora = { 7, 125000, 5, false}}, .pc = {.lora = {8, false, true, false}}},
    { .modem = RADIOLIB_MODEM_LORA,   .dr = {.lora = { 8, 500000, 5, false}}, .pc = {.lora = {8, false, true, false}}},
    { .modem = RADIOLIB_MODEM_LRFHSS, .dr = {.lrFhss = {8, 3, 0}},     .pc = {.lrFhss = {3}}},
    { .modem = RADIOLIB_MODEM_LORA,   .dr = {.lora = {12, 500000, 5, false}}, .pc = {.lora = {8, false, true, false}}},
    { .modem = RADIOLIB_MODEM_LORA,   .dr = {.lora = {11, 500000, 5, false}}, .pc = {.lora = {8, false, true, false}}},
    { .modem = RADIOLIB_MODEM_LORA,   .dr = {.lora = {10, 500000, 5, false}}, .pc = {.lora = {8, false, true, false}}},
    { .modem = RADIOLIB_MODEM_LORA,   .dr = {.lora = { 9, 500000, 5, false}}, .pc = {.lora = {8, false, true, false}}},
    { .modem = RADIOLIB_MODEM_LORA,   .dr = {.lora = { 8, 500000, 5, false}}, .pc = {.lora = {8, false, true, false}}},
    { .modem = RADIOLIB_MODEM_LORA,   .dr = {.lora = { 7, 500000, 5, false}}, .pc = {.lora = {8, false, true, false}}},
    RADIOLIB_DATARATE_NONE
  }
};

const LoRaWANBand_t CN470 = {
  .bandNum = BandCN470,
  .bandType = RADIOLIB_LORAWAN_BAND_FIXED,
  .freqMin = 470000000,
  .freqMax = 510000000,
  .freqMul = 100,
  .payloadLenMax = {  51,  51,  51, 115, 242, 242,   0,   0,   0,   0,   0,   0,   0,   0,   0 },
  .powerMax = 19,
  .powerNumSteps = 7,
  .dutyCycle = 0,
  .dwellTimeUp = 0,
  .dwellTimeDn = 0,
  .txParamSupported = false,
  .txFreqs = {
    RADIOLIB_LORAWAN_CHANNEL_NONE,
    RADIOLIB_LORAWAN_CHANNEL_NONE,
    RADIOLIB_LORAWAN_CHANNEL_NONE
  },
  .numTxSpans = 1,
  .txSpans = {
    {
      .numChannels = 96,
      .freqStart = 470300000,
      .freqStep = 200000,
      .drMin = 0,
      .drMax = 5,
      .drJoinRequest = 3
    },
    RADIOLIB_LORAWAN_CHANNEL_SPAN_NONE
  },
  .rx1Span = {
    .numChannels = 48,
    .freqStart = 500300000,
    .freqStep = 200000,
    .drMin = 0,
    .drMax = 5,
    .drJoinRequest = RADIOLIB_LORAWAN_DATA_RATE_UNUSED 
  },
  .rx1DrTable = {
    {    0,    0,    0,    0,    0,    0, 0x0F, 0x0F },
    {    1,    1,    1,    1,    1,    1, 0x0F, 0x0F },
    {    2,    1,    1,    1,    1,    1, 0x0F, 0x0F },
    {    3,    2,    1,    1,    1,    1, 0x0F, 0x0F },
    {    4,    3,    2,    1,    1,    1, 0x0F, 0x0F },
    {    5,    4,    3,    2,    1,    1, 0x0F, 0x0F },
    {    6,    5,    4,    3,    2,    1, 0x0F, 0x0F },
    {    7,    6,    5,    4,    3,    2, 0x0F, 0x0F },
    { 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F },
    { 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F },
    { 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F },
    { 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F },
    { 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F },
    { 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F },
    { 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F }
  },
  .rx2 = { .idx = 0, .freq = 505300000, .drMin = 0, .drMax = 5, .dr = 0 },
  .txWoR = {
    RADIOLIB_LORAWAN_CHANNEL_NONE,
    RADIOLIB_LORAWAN_CHANNEL_NONE
  },
  .txAck = {
    RADIOLIB_LORAWAN_CHANNEL_NONE,
    RADIOLIB_LORAWAN_CHANNEL_NONE
  },
  .dataRates = {
    { .modem = RADIOLIB_MODEM_LORA,   .dr = {.lora = {12, 125000, 5, false}}, .pc = {.lora = {8, false, true, true}}},
    { .modem = RADIOLIB_MODEM_LORA,   .dr = {.lora = {11, 125000, 5, false}}, .pc = {.lora = {8, false, true, true}}},
    { .modem = RADIOLIB_MODEM_LORA,   .dr = {.lora = {10, 125000, 5, false}}, .pc = {.lora = {8, false, true, false}}},
    { .modem = RADIOLIB_MODEM_LORA,   .dr = {.lora = { 9, 125000, 5, false}}, .pc = {.lora = {8, false, true, false}}},
    { .modem = RADIOLIB_MODEM_LORA,   .dr = {.lora = { 8, 125000, 5, false}}, .pc = {.lora = {8, false, true, false}}},
    { .modem = RADIOLIB_MODEM_LORA,   .dr = {.lora = { 7, 125000, 5, false}}, .pc = {.lora = {8, false, true, false}}},
    RADIOLIB_DATARATE_NONE,
    RADIOLIB_DATARATE_NONE,
    RADIOLIB_DATARATE_NONE,
    RADIOLIB_DATARATE_NONE,
    RADIOLIB_DATARATE_NONE,
    RADIOLIB_DATARATE_NONE,
    RADIOLIB_DATARATE_NONE,
    RADIOLIB_DATARATE_NONE,
    RADIOLIB_DATARATE_NONE
  }
};

const LoRaWANBand_t AS923 = {
  .bandNum = BandAS923,
  .bandType = RADIOLIB_LORAWAN_BAND_DYNAMIC,
  .freqMin = 915000000,
  .freqMax = 928000000,
  .freqMul = 100,
  .payloadLenMax = {  51,  51, 115, 115, 242, 242, 242, 242,   0,   0,   0,   0,   0,   0,   0 },
  .powerMax = 16,
  .powerNumSteps = 7,
  .dutyCycle = 36000,
  .dwellTimeUp = RADIOLIB_LORAWAN_DWELL_TIME,
  .dwellTimeDn = RADIOLIB_LORAWAN_DWELL_TIME,
  .txParamSupported = true,
  .txFreqs = {
    { .idx = 0, .freq = 923200000, .drMin = 0, .drMax = 5, .dr = 3 },
    { .idx = 1, .freq = 923400000, .drMin = 0, .drMax = 5, .dr = 3 },
    RADIOLIB_LORAWAN_CHANNEL_NONE
  },
  .numTxSpans = 0,
  .txSpans = {
    RADIOLIB_LORAWAN_CHANNEL_SPAN_NONE,
    RADIOLIB_LORAWAN_CHANNEL_SPAN_NONE
  },
  .rx1Span = RADIOLIB_LORAWAN_CHANNEL_SPAN_NONE,
  .rx1DrTable = {
    {    0,    0,    0,    0,    0,    0,    1,    2 }, // note:
    {    1,    0,    0,    0,    0,    0,    2,    3 }, // when downlinkDwellTime is one
    {    2,    1,    0,    0,    0,    0,    3,    4 }, // we should clip any value <2 to 2
    {    3,    2,    1,    0,    0,    0,    4,    5 },
    {    4,    3,    2,    1,    0,    0,    5,    6 },
    {    5,    4,    3,    2,    1,    0,    6,    7 },
    {    6,    5,    4,    3,    2,    1,    7,    7 },
    {    7,    6,    5,    4,    3,    2,    7,    7 },
    { 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F },
    { 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F },
    { 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F },
    { 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F },
    { 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F },
    { 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F },
    { 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F }
  },
  .rx2 = { .idx = 0, .freq = 923200000, .drMin = 0, .drMax = 7, .dr = 2 },
  .txWoR = {
    { .idx = 0, .freq = 923600000, .drMin = 3, .drMax = 3, .dr = 3 },
    RADIOLIB_LORAWAN_CHANNEL_NONE
  },
  .txAck = {
    { .idx = 0, .freq = 923800000, .drMin = 3, .drMax = 3, .dr = 3 },
    RADIOLIB_LORAWAN_CHANNEL_NONE
  },
  .dataRates = {
    { .modem = RADIOLIB_MODEM_LORA,   .dr = {.lora = {12, 125000, 5, false}}, .pc = {.lora = {8, false, true, true}}},
    { .modem = RADIOLIB_MODEM_LORA,   .dr = {.lora = {11, 125000, 5, false}}, .pc = {.lora = {8, false, true, true}}},
    { .modem = RADIOLIB_MODEM_LORA,   .dr = {.lora = {10, 125000, 5, false}}, .pc = {.lora = {8, false, true, false}}},
    { .modem = RADIOLIB_MODEM_LORA,   .dr = {.lora = { 9, 125000, 5, false}}, .pc = {.lora = {8, false, true, false}}},
    { .modem = RADIOLIB_MODEM_LORA,   .dr = {.lora = { 8, 125000, 5, false}}, .pc = {.lora = {8, false, true, false}}},
    { .modem = RADIOLIB_MODEM_LORA,   .dr = {.lora = { 7, 125000, 5, false}}, .pc = {.lora = {8, false, true, false}}},
    { .modem = RADIOLIB_MODEM_LORA,   .dr = {.lora = { 7, 250000, 5, false}}, .pc = {.lora = {8, false, true, false}}},
    { .modem = RADIOLIB_MODEM_FSK,    .dr = {.fsk  = {50000, 25000}},  .pc = {.fsk  = {40, 24, 2}}},
    RADIOLIB_DATARATE_NONE,
    RADIOLIB_DATARATE_NONE,
    RADIOLIB_DATARATE_NONE,
    RADIOLIB_DATARATE_NONE,
    RADIOLIB_DATARATE_NONE,
    RADIOLIB_DATARATE_NONE,
    RADIOLIB_DATARATE_NONE
  }
};

const LoRaWANBand_t AS923_2 = {
  .bandNum = BandAS923_2,
  .bandType = RADIOLIB_LORAWAN_BAND_DYNAMIC,
  .freqMin = 915000000,
  .freqMax = 928000000,
  .freqMul = 100,
  .payloadLenMax = {  51,  51, 115, 115, 242, 242, 242, 242,   0,   0,   0,   0,   0,   0,   0 },
  .powerMax = 16,
  .powerNumSteps = 7,
  .dutyCycle = 36000,
  .dwellTimeUp = RADIOLIB_LORAWAN_DWELL_TIME,
  .dwellTimeDn = RADIOLIB_LORAWAN_DWELL_TIME,
  .txParamSupported = true,
  .txFreqs = {
    { .idx = 0, .freq = 921400000, .drMin = 0, .drMax = 5, .dr = 3 },
    { .idx = 1, .freq = 921600000, .drMin = 0, .drMax = 5, .dr = 3 },
    RADIOLIB_LORAWAN_CHANNEL_NONE
  },
  .numTxSpans = 0,
  .txSpans = {
    RADIOLIB_LORAWAN_CHANNEL_SPAN_NONE,
    RADIOLIB_LORAWAN_CHANNEL_SPAN_NONE
  },
  .rx1Span = RADIOLIB_LORAWAN_CHANNEL_SPAN_NONE,
  .rx1DrTable = {
    {    0,    0,    0,    0,    0,    0,    1,    2 }, // note:
    {    1,    0,    0,    0,    0,    0,    2,    3 }, // when downlinkDwellTime is one
    {    2,    1,    0,    0,    0,    0,    3,    4 }, // we should clip any value <2 to 2
    {    3,    2,    1,    0,    0,    0,    4,    5 },
    {    4,    3,    2,    1,    0,    0,    5,    6 },
    {    5,    4,    3,    2,    1,    0,    6,    7 },
    {    6,    5,    4,    3,    2,    1,    7,    7 },
    {    7,    6,    5,    4,    3,    2,    7,    7 },
    { 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F },
    { 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F },
    { 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F },
    { 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F },
    { 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F },
    { 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F },
    { 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F }
  },
  .rx2 = { .idx = 0, .freq = 921400000, .drMin = 0, .drMax = 7, .dr = 2 },
  .txWoR = {
    { .idx = 0, .freq = 921800000, .drMin = 3, .drMax = 3, .dr = 3 },
    RADIOLIB_LORAWAN_CHANNEL_NONE
  },
  .txAck = {
    { .idx = 0, .freq = 922000000, .drMin = 3, .drMax = 3, .dr = 3 },
    RADIOLIB_LORAWAN_CHANNEL_NONE
  },
  .dataRates = {
    { .modem = RADIOLIB_MODEM_LORA,   .dr = {.lora = {12, 125000, 5, false}}, .pc = {.lora = {8, false, true, true}}},
    { .modem = RADIOLIB_MODEM_LORA,   .dr = {.lora = {11, 125000, 5, false}}, .pc = {.lora = {8, false, true, true}}},
    { .modem = RADIOLIB_MODEM_LORA,   .dr = {.lora = {10, 125000, 5, false}}, .pc = {.lora = {8, false, true, false}}},
    { .modem = RADIOLIB_MODEM_LORA,   .dr = {.lora = { 9, 125000, 5, false}}, .pc = {.lora = {8, false, true, false}}},
    { .modem = RADIOLIB_MODEM_LORA,   .dr = {.lora = { 8, 125000, 5, false}}, .pc = {.lora = {8, false, true, false}}},
    { .modem = RADIOLIB_MODEM_LORA,   .dr = {.lora = { 7, 125000, 5, false}}, .pc = {.lora = {8, false, true, false}}},
    { .modem = RADIOLIB_MODEM_LORA,   .dr = {.lora = { 7, 250000, 5, false}}, .pc = {.lora = {8, false, true, false}}},
    { .modem = RADIOLIB_MODEM_FSK,    .dr = {.fsk  = {50000, 25000}},  .pc = {.fsk  = {40, 24, 2}}},
    RADIOLIB_DATARATE_NONE,
    RADIOLIB_DATARATE_NONE,
    RADIOLIB_DATARATE_NONE,
    RADIOLIB_DATARATE_NONE,
    RADIOLIB_DATARATE_NONE,
    RADIOLIB_DATARATE_NONE,
    RADIOLIB_DATARATE_NONE
  }
};

const LoRaWANBand_t AS923_3 = {
  .bandNum = BandAS923_3,
  .bandType = RADIOLIB_LORAWAN_BAND_DYNAMIC,
  .freqMin = 915000000,
  .freqMax = 928000000,
  .freqMul = 100,
  .payloadLenMax = {  51,  51, 115, 115, 242, 242, 242, 242,   0,   0,   0,   0,   0,   0,   0 },
  .powerMax = 16,
  .powerNumSteps = 7,
  .dutyCycle = 36000,
  .dwellTimeUp = RADIOLIB_LORAWAN_DWELL_TIME,
  .dwellTimeDn = RADIOLIB_LORAWAN_DWELL_TIME,
  .txParamSupported = true,
  .txFreqs = {
    { .idx = 0, .freq = 916600000, .drMin = 0, .drMax = 5, .dr = 3 },
    { .idx = 1, .freq = 916800000, .drMin = 0, .drMax = 5, .dr = 3 },
    RADIOLIB_LORAWAN_CHANNEL_NONE
  },
  .numTxSpans = 0,
  .txSpans = {
    RADIOLIB_LORAWAN_CHANNEL_SPAN_NONE,
    RADIOLIB_LORAWAN_CHANNEL_SPAN_NONE
  },
  .rx1Span = RADIOLIB_LORAWAN_CHANNEL_SPAN_NONE,
  .rx1DrTable = {
    {    0,    0,    0,    0,    0,    0,    1,    2 }, // note:
    {    1,    0,    0,    0,    0,    0,    2,    3 }, // when downlinkDwellTime is one
    {    2,    1,    0,    0,    0,    0,    3,    4 }, // we should clip any value <2 to 2
    {    3,    2,    1,    0,    0,    0,    4,    5 },
    {    4,    3,    2,    1,    0,    0,    5,    6 },
    {    5,    4,    3,    2,    1,    0,    6,    7 },
    {    6,    5,    4,    3,    2,    1,    7,    7 },
    {    7,    6,    5,    4,    3,    2,    7,    7 },
    { 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F },
    { 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F },
    { 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F },
    { 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F },
    { 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F },
    { 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F },
    { 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F }
  },
  .rx2 = { .idx = 0, .freq = 916600000, .drMin = 0, .drMax = 7, .dr = 2 },
  .txWoR = {
    { .idx = 0, .freq = 917000000, .drMin = 3, .drMax = 3, .dr = 3 },
    RADIOLIB_LORAWAN_CHANNEL_NONE
  },
  .txAck = {
    { .idx = 0, .freq = 917200000, .drMin = 3, .drMax = 3, .dr = 3 },
    RADIOLIB_LORAWAN_CHANNEL_NONE
  },
  .dataRates = {
    { .modem = RADIOLIB_MODEM_LORA,   .dr = {.lora = {12, 125000, 5, false}}, .pc = {.lora = {8, false, true, true}}},
    { .modem = RADIOLIB_MODEM_LORA,   .dr = {.lora = {11, 125000, 5, false}}, .pc = {.lora = {8, false, true, true}}},
    { .modem = RADIOLIB_MODEM_LORA,   .dr = {.lora = {10, 125000, 5, false}}, .pc = {.lora = {8, false, true, false}}},
    { .modem = RADIOLIB_MODEM_LORA,   .dr = {.lora = { 9, 125000, 5, false}}, .pc = {.lora = {8, false, true, false}}},
    { .modem = RADIOLIB_MODEM_LORA,   .dr = {.lora = { 8, 125000, 5, false}}, .pc = {.lora = {8, false, true, false}}},
    { .modem = RADIOLIB_MODEM_LORA,   .dr = {.lora = { 7, 125000, 5, false}}, .pc = {.lora = {8, false, true, false}}},
    { .modem = RADIOLIB_MODEM_LORA,   .dr = {.lora = { 7, 250000, 5, false}}, .pc = {.lora = {8, false, true, false}}},
    { .modem = RADIOLIB_MODEM_FSK,    .dr = {.fsk  = {50000, 25000}},  .pc = {.fsk  = {40, 24, 2}}},
    RADIOLIB_DATARATE_NONE,
    RADIOLIB_DATARATE_NONE,
    RADIOLIB_DATARATE_NONE,
    RADIOLIB_DATARATE_NONE,
    RADIOLIB_DATARATE_NONE,
    RADIOLIB_DATARATE_NONE,
    RADIOLIB_DATARATE_NONE
  }
};

const LoRaWANBand_t AS923_4 = {
  .bandNum = BandAS923_4,
  .bandType = RADIOLIB_LORAWAN_BAND_DYNAMIC,
  .freqMin = 917000000,
  .freqMax = 920000000,
  .freqMul = 100,
  .payloadLenMax = {  51,  51, 115, 115, 242, 242, 242, 242,   0,   0,   0,   0,   0,   0,   0 },
  .powerMax = 16,
  .powerNumSteps = 7,
  .dutyCycle = 36000,
  .dwellTimeUp = RADIOLIB_LORAWAN_DWELL_TIME,
  .dwellTimeDn = RADIOLIB_LORAWAN_DWELL_TIME,
  .txParamSupported = true,
  .txFreqs = {
    { .idx = 0, .freq = 917300000, .drMin = 0, .drMax = 5, .dr = 3 },
    { .idx = 1, .freq = 917500000, .drMin = 0, .drMax = 5, .dr = 3 },
    RADIOLIB_LORAWAN_CHANNEL_NONE
  },
  .numTxSpans = 0,
  .txSpans = {
    RADIOLIB_LORAWAN_CHANNEL_SPAN_NONE,
    RADIOLIB_LORAWAN_CHANNEL_SPAN_NONE
  },
  .rx1Span = RADIOLIB_LORAWAN_CHANNEL_SPAN_NONE,
  .rx1DrTable = {
    {    0,    0,    0,    0,    0,    0,    1,    2 }, // note:
    {    1,    0,    0,    0,    0,    0,    2,    3 }, // when downlinkDwellTime is one
    {    2,    1,    0,    0,    0,    0,    3,    4 }, // we should clip any value <2 to 2
    {    3,    2,    1,    0,    0,    0,    4,    5 },
    {    4,    3,    2,    1,    0,    0,    5,    6 },
    {    5,    4,    3,    2,    1,    0,    6,    7 },
    {    6,    5,    4,    3,    2,    1,    7,    7 },
    {    7,    6,    5,    4,    3,    2,    7,    7 },
    { 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F },
    { 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F },
    { 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F },
    { 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F },
    { 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F },
    { 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F },
    { 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F }
  },
  .rx2 = { .idx = 0, .freq = 917300000, .drMin = 0, .drMax = 7, .dr = 2 },
  .txWoR = {
    { .idx = 0, .freq = 917700000, .drMin = 3, .drMax = 3, .dr = 3 },
    RADIOLIB_LORAWAN_CHANNEL_NONE
  },
  .txAck = {
    { .idx = 0, .freq = 917900000, .drMin = 3, .drMax = 3, .dr = 3 },
    RADIOLIB_LORAWAN_CHANNEL_NONE
  },
  .dataRates = {
    { .modem = RADIOLIB_MODEM_LORA,   .dr = {.lora = {12, 125000, 5, false}}, .pc = {.lora = {8, false, true, true}}},
    { .modem = RADIOLIB_MODEM_LORA,   .dr = {.lora = {11, 125000, 5, false}}, .pc = {.lora = {8, false, true, true}}},
    { .modem = RADIOLIB_MODEM_LORA,   .dr = {.lora = {10, 125000, 5, false}}, .pc = {.lora = {8, false, true, false}}},
    { .modem = RADIOLIB_MODEM_LORA,   .dr = {.lora = { 9, 125000, 5, false}}, .pc = {.lora = {8, false, true, false}}},
    { .modem = RADIOLIB_MODEM_LORA,   .dr = {.lora = { 8, 125000, 5, false}}, .pc = {.lora = {8, false, true, false}}},
    { .modem = RADIOLIB_MODEM_LORA,   .dr = {.lora = { 7, 125000, 5, false}}, .pc = {.lora = {8, false, true, false}}},
    { .modem = RADIOLIB_MODEM_LORA,   .dr = {.lora = { 7, 250000, 5, false}}, .pc = {.lora = {8, false, true, false}}},
    { .modem = RADIOLIB_MODEM_FSK,    .dr = {.fsk  = {50000, 25000}},  .pc = {.fsk  = {40, 24, 2}}},
    RADIOLIB_DATARATE_NONE,
    RADIOLIB_DATARATE_NONE,
    RADIOLIB_DATARATE_NONE,
    RADIOLIB_DATARATE_NONE,
    RADIOLIB_DATARATE_NONE,
    RADIOLIB_DATARATE_NONE,
    RADIOLIB_DATARATE_NONE
  }
};

const LoRaWANBand_t KR920 = {
  .bandNum = BandKR920,
  .bandType = RADIOLIB_LORAWAN_BAND_DYNAMIC,
  .freqMin = 920900000,
  .freqMax = 923300000,
  .freqMul = 100,
  .payloadLenMax = {  51,  51,  51, 115, 242, 242,   0,   0,   0,   0,   0,   0,   0,   0,   0 },
  .powerMax = 14,
  .powerNumSteps = 7,
  .dutyCycle = 0,
  .dwellTimeUp = 0,
  .dwellTimeDn = 0,
  .txParamSupported = false,
  .txFreqs = {
    { .idx = 0, .freq = 922100000, .drMin = 0, .drMax = 5, .dr = 3 },
    { .idx = 1, .freq = 922300000, .drMin = 0, .drMax = 5, .dr = 3 },
    { .idx = 2, .freq = 922500000, .drMin = 0, .drMax = 5, .dr = 3 }
  },
  .numTxSpans = 0,
  .txSpans = {
    RADIOLIB_LORAWAN_CHANNEL_SPAN_NONE,
    RADIOLIB_LORAWAN_CHANNEL_SPAN_NONE
  },
  .rx1Span = RADIOLIB_LORAWAN_CHANNEL_SPAN_NONE,
  .rx1DrTable = {
    {    0,    0,    0,    0,    0,    0, 0x0F, 0x0F },
    {    1,    0,    0,    0,    0,    0, 0x0F, 0x0F },
    {    2,    1,    0,    0,    0,    0, 0x0F, 0x0F },
    {    3,    2,    1,    0,    0,    0, 0x0F, 0x0F },
    {    4,    3,    2,    1,    0,    0, 0x0F, 0x0F },
    {    5,    4,    3,    2,    1,    0, 0x0F, 0x0F },
    { 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F },
    { 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F },
    { 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F },
    { 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F },
    { 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F },
    { 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F },
    { 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F },
    { 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F },
    { 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F }
  },
  .rx2 = { .idx = 0, .freq = 921900000, .drMin = 0, .drMax = 5, .dr = 0 },
  .txWoR = {
    { .idx = 0, .freq = 922700000, .drMin = 3, .drMax = 3, .dr = 3 },
    { .idx = 1, .freq = 923100000, .drMin = 3, .drMax = 3, .dr = 3 }
  },
  .txAck = {
    { .idx = 0, .freq = 922900000, .drMin = 3, .drMax = 3, .dr = 3 },
    { .idx = 1, .freq = 923100000, .drMin = 3, .drMax = 3, .dr = 3 }
  },
  .dataRates = {
    { .modem = RADIOLIB_MODEM_LORA,   .dr = {.lora = {12, 125000, 5, false}}, .pc = {.lora = {8, false, true, true}}},
    { .modem = RADIOLIB_MODEM_LORA,   .dr = {.lora = {11, 125000, 5, false}}, .pc = {.lora = {8, false, true, true}}},
    { .modem = RADIOLIB_MODEM_LORA,   .dr = {.lora = {10, 125000, 5, false}}, .pc = {.lora = {8, false, true, false}}},
    { .modem = RADIOLIB_MODEM_LORA,   .dr = {.lora = { 9, 125000, 5, false}}, .pc = {.lora = {8, false, true, false}}},
    { .modem = RADIOLIB_MODEM_LORA,   .dr = {.lora = { 8, 125000, 5, false}}, .pc = {.lora = {8, false, true, false}}},
    { .modem = RADIOLIB_MODEM_LORA,   .dr = {.lora = { 7, 125000, 5, false}}, .pc = {.lora = {8, false, true, false}}},
    RADIOLIB_DATARATE_NONE,
    RADIOLIB_DATARATE_NONE,
    RADIOLIB_DATARATE_NONE,
    RADIOLIB_DATARATE_NONE,
    RADIOLIB_DATARATE_NONE,
    RADIOLIB_DATARATE_NONE,
    RADIOLIB_DATARATE_NONE,
    RADIOLIB_DATARATE_NONE,
    RADIOLIB_DATARATE_NONE
  }
};

const LoRaWANBand_t IN865 = {
  .bandNum = BandIN865,
  .bandType = RADIOLIB_LORAWAN_BAND_DYNAMIC,
  .freqMin = 865000000,
  .freqMax = 867000000,
  .freqMul = 100,
  .payloadLenMax = {  51,  51,  51, 115, 242, 242,   0, 242,   0,   0,   0,   0,   0,   0,   0 },
  .powerMax = 30,
  .powerNumSteps = 10,
  .dutyCycle = 0,
  .dwellTimeUp = 0,
  .dwellTimeDn = 0,
  .txParamSupported = false,
  .txFreqs = {
    { .idx = 0, .freq = 865062500, .drMin = 0, .drMax = 5, .dr = 3 },
    { .idx = 1, .freq = 865402500, .drMin = 0, .drMax = 5, .dr = 3 },
    { .idx = 2, .freq = 865985000, .drMin = 0, .drMax = 5, .dr = 3 }
  },
  .numTxSpans = 0,
  .txSpans = {
    RADIOLIB_LORAWAN_CHANNEL_SPAN_NONE,
    RADIOLIB_LORAWAN_CHANNEL_SPAN_NONE
  },
  .rx1Span = RADIOLIB_LORAWAN_CHANNEL_SPAN_NONE,
  .rx1DrTable = {
    {    0,    0,    0,    0,    0,    0,    1,    2 },
    {    1,    0,    0,    0,    0,    0,    2,    3 },
    {    2,    1,    0,    0,    0,    0,    3,    4 },
    {    3,    2,    1,    0,    0,    0,    4,    5 },
    {    4,    3,    2,    1,    0,    0,    5,    5 },
    {    5,    4,    3,    2,    1,    0,    5,    7 },
    { 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F },
    {    7,    6,    5,    4,    3,    2,    7,    7 },
    { 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F },
    { 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F },
    { 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F },
    { 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F },
    { 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F },
    { 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F },
    { 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F }
  },
  .rx2 = { .idx = 0, .freq = 866550000, .drMin = 0, .drMax = 7, .dr = 2 },
  .txWoR = {
    { .idx = 0, .freq = 866000000, .drMin = 3, .drMax = 3, .dr = 3 },
    { .idx = 1, .freq = 866700000, .drMin = 3, .drMax = 3, .dr = 3 }
  },
  .txAck = {
    { .idx = 0, .freq = 866200000, .drMin = 3, .drMax = 3, .dr = 3 },
    { .idx = 1, .freq = 866900000, .drMin = 3, .drMax = 3, .dr = 3 }
  },
  .dataRates = {
    { .modem = RADIOLIB_MODEM_LORA,   .dr = {.lora = {12, 125000, 5, false}}, .pc = {.lora = {8, false, true, true}}},
    { .modem = RADIOLIB_MODEM_LORA,   .dr = {.lora = {11, 125000, 5, false}}, .pc = {.lora = {8, false, true, true}}},
    { .modem = RADIOLIB_MODEM_LORA,   .dr = {.lora = {10, 125000, 5, false}}, .pc = {.lora = {8, false, true, false}}},
    { .modem = RADIOLIB_MODEM_LORA,   .dr = {.lora = { 9, 125000, 5, false}}, .pc = {.lora = {8, false, true, false}}},
    { .modem = RADIOLIB_MODEM_LORA,   .dr = {.lora = { 8, 125000, 5, false}}, .pc = {.lora = {8, false, true, false}}},
    { .modem = RADIOLIB_MODEM_LORA,   .dr = {.lora = { 7, 125000, 5, false}}, .pc = {.lora = {8, false, true, false}}},
    RADIOLIB_DATARATE_NONE,
    { .modem = RADIOLIB_MODEM_FSK,    .dr = {.fsk  = {50000, 25000}},  .pc = {.fsk  = {40, 24, 2}}},
    RADIOLIB_DATARATE_NONE,
    RADIOLIB_DATARATE_NONE,
    RADIOLIB_DATARATE_NONE,
    RADIOLIB_DATARATE_NONE,
    RADIOLIB_DATARATE_NONE,
    RADIOLIB_DATARATE_NONE,
    RADIOLIB_DATARATE_NONE
  }
};

// unofficial band, from https://www.semtech.com/uploads/technology/LoRa/phy-layer-2g4.pdf
const LoRaWANBand_t ISM2400 = {
  .bandNum = BandISM2400,
  .bandType = RADIOLIB_LORAWAN_BAND_DYNAMIC,
  .freqMin = RADIOLIB_UNIT_MEGA(2400),
  .freqMax = RADIOLIB_UNIT_MEGA(2480),
  .freqMul = 200,
  .payloadLenMax = {  51, 115, 220, 220, 220, 220, 220, 220,   0,   0,   0,   0,   0,   0,   0 },
  .powerMax = 10,
  .powerNumSteps = 7,
  .dutyCycle = 0,
  .dwellTimeUp = 0,
  .dwellTimeDn = 0,
  .txParamSupported = true,
  .txFreqs = {
    { .idx = 0, .freq = RADIOLIB_UNIT_MEGA(2403), .drMin = 0, .drMax = 7, .dr = 3 },
    { .idx = 1, .freq = RADIOLIB_UNIT_MEGA(2425), .drMin = 0, .drMax = 7, .dr = 3 },
    { .idx = 2, .freq = RADIOLIB_UNIT_MEGA(2479), .drMin = 0, .drMax = 7, .dr = 3 },
  },
  .numTxSpans = 0,
  .txSpans = {
    RADIOLIB_LORAWAN_CHANNEL_SPAN_NONE,
    RADIOLIB_LORAWAN_CHANNEL_SPAN_NONE
  },
  .rx1Span = RADIOLIB_LORAWAN_CHANNEL_SPAN_NONE,
  .rx1DrTable = {
    {    0,    0,    0,    0,    0,    0, 0x0F, 0x0F },
    {    1,    0,    0,    0,    0,    0, 0x0F, 0x0F },
    {    2,    1,    0,    0,    0,    0, 0x0F, 0x0F },
    {    3,    2,    1,    0,    0,    0, 0x0F, 0x0F },
    {    4,    3,    2,    1,    0,    0, 0x0F, 0x0F },
    {    5,    4,    3,    2,    1,    0, 0x0F, 0x0F },
    {    6,    5,    4,    3,    2,    1, 0x0F, 0x0F },
    {    7,    6,    5,    4,    3,    2, 0x0F, 0x0F },
    { 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F },
    { 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F },
    { 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F },
    { 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F },
    { 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F },
    { 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F },
    { 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F, 0x0F }
  },
  .rx2 = { .idx = 0, .freq = RADIOLIB_UNIT_MEGA(2423), .drMin = 0, .drMax = 7, .dr = 0 },
  .txWoR = {
    RADIOLIB_LORAWAN_CHANNEL_NONE,
    RADIOLIB_LORAWAN_CHANNEL_NONE
  },
  .txAck = {
    RADIOLIB_LORAWAN_CHANNEL_NONE,
    RADIOLIB_LORAWAN_CHANNEL_NONE
  },
  .dataRates = {
    { .modem = RADIOLIB_MODEM_LORA,   .dr = {.lora = {12, 812500, 8, true}}, .pc = {.lora = { 8, false, true, false}}},
    { .modem = RADIOLIB_MODEM_LORA,   .dr = {.lora = {11, 812500, 8, true}}, .pc = {.lora = { 8, false, true, false}}},
    { .modem = RADIOLIB_MODEM_LORA,   .dr = {.lora = {10, 812500, 8, true}}, .pc = {.lora = { 8, false, true, false}}},
    { .modem = RADIOLIB_MODEM_LORA,   .dr = {.lora = { 9, 812500, 8, true}}, .pc = {.lora = { 8, false, true, false}}},
    { .modem = RADIOLIB_MODEM_LORA,   .dr = {.lora = { 8, 812500, 8, true}}, .pc = {.lora = { 8, false, true, false}}},
    { .modem = RADIOLIB_MODEM_LORA,   .dr = {.lora = { 7, 812500, 8, true}}, .pc = {.lora = { 8, false, true, false}}},
    { .modem = RADIOLIB_MODEM_LORA,   .dr = {.lora = { 6, 812500, 8, true}}, .pc = {.lora = {12, false, true, false}}},
    { .modem = RADIOLIB_MODEM_LORA,   .dr = {.lora = { 5, 812500, 8, true}}, .pc = {.lora = {12, false, true, false}}},
    RADIOLIB_DATARATE_NONE,
    RADIOLIB_DATARATE_NONE,
    RADIOLIB_DATARATE_NONE,
    RADIOLIB_DATARATE_NONE,
    RADIOLIB_DATARATE_NONE,
    RADIOLIB_DATARATE_NONE,
    RADIOLIB_DATARATE_NONE
  }
};

#endif
