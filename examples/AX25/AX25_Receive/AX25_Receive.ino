/*
  RadioLib APRS Receive Example

  This example receives "classic" APRS packets
  (AX.25 frames sent as 1200 baud Bell 202 AFSK
  over narrowband FM) using SX1276's FSK modem
  in direct mode, and prints them in the usual
  TNC2 monitor format.

  How it works: in continuous receive mode, the
  FSK demodulator output (DIO2) tells whether the
  incoming signal is above or below the carrier,
  which for an FM signal is a square-wave copy of
  the AFSK audio. The module's data clock (DIO1)
  is used to sample that pin, and the samples are
  demodulated in software.

  Requirements:
  - connection to both DIO1 and DIO2
  - a fast MCU (ESP32, RP2040, STM32 ...), since
    DIO1 interrupts arrive at 26.4 kHz
  - an RF front end that is usable at 144 MHz;
    boards matched for 868/915 MHz will work,
    but only for strong, nearby signals

  Other modules that can be used to receive APRS:
  - SX127x/RFM9x
  - RF69
  - SX1231
  - CC1101
  - Si443x/RFM2x

  For default module settings, see the wiki page
  https://github.com/jgromes/RadioLib/wiki/Default-configuration

  For full API reference, see the GitHub Pages
  https://jgromes.github.io/RadioLib/
*/

// include the library
#include <RadioLib.h>

// SX1276 has the following connections:
// NSS pin:   10
// DIO0 pin:  2
// RESET pin: 9
// DIO1 pin:  3
// (on TTGO T-Beam v1.x this would be 18, 26, 23, 33)
SX1276 radio = new Module(10, 2, 9, 3);

// receiving requires connection to the module's
// direct mode data output pin, here pin 5
// SX127x/RFM9x:  DIO2 (on T-Beam v1.x: 32)
// RF69:          DIO2
// SX1231:        DIO2
// CC1101:        GDO2
// Si443x/RFM2x:  GPIO
const int pin = 5;

// create the AX.25 receiver instance using the FSK module
AX25Receiver receiver(&radio);

// APRS frequency: 144.390 MHz in North America,
// 144.800 MHz in Europe, check your local band plan
const uint32_t frequency = 144390000;

// set to true to let the receiver correct
// the module's crystal error automatically
const bool autoTune = true;
int32_t correction = 0;

void setup() {
  Serial.begin(115200);

  // initialize SX1276 in FSK mode
  // receiver bandwidth: 6.3 kHz (single-sided), a good fit for
  //                     a 3 kHz deviation, 12.5 kHz FM channel
  Serial.print(F("[SX1276] Initializing ... "));
  ConfigFSK_t config;
  config.frequency = frequency;
  config.receiverBandwidth = 6300;
  int state = radio.beginFSK(config);
  if(state == RADIOLIB_ERR_NONE) {
    Serial.println(F("success!"));
  } else {
    Serial.print(F("failed, code "));
    Serial.println(state);
    while(true) { delay(10); }
  }

  // start listening
  Serial.print(F("[AX.25] Starting to listen ... "));
  state = receiver.begin(pin);
  if(state == RADIOLIB_ERR_NONE) {
    Serial.println(F("success!"));
  } else {
    Serial.print(F("failed, code "));
    Serial.println(state);
    while(true) { delay(10); }
  }
}

// frame to receive into, the contents will be replaced
AX25Frame frame("", 0, "", 0, 0);

void printCallsign(const char* callsign, uint8_t ssid) {
  Serial.print(callsign);
  if(ssid) {
    Serial.print('-');
    Serial.print(ssid);
  }
}

void loop() {
  // available() processes the queued samples, so this must be called
  // often - do not block the loop for more than about 50 ms
  if(receiver.available()) {
    int state = receiver.readFrame(&frame);
    if(state != RADIOLIB_ERR_NONE) {
      Serial.print(F("[AX.25] Failed to decode frame, code "));
      Serial.println(state);
      return;
    }

    // TNC2 format: SOURCE>DEST,PATH:info
    printCallsign(frame.srcCallsign, frame.srcSSID);
    Serial.print('>');
    printCallsign(frame.destCallsign, frame.destSSID);
    for(uint8_t i = 0; i < frame.numRepeaters; i++) {
      Serial.print(',');
      printCallsign(frame.repeaterCallsigns[i], frame.repeaterSSIDs[i]);
    }
    Serial.print(':');
    for(uint16_t i = 0; i < frame.infoLen; i++) {
      Serial.write(frame.info[i]);
    }
    Serial.println();

    // how far the transmitter is from where the module is tuned to
    int32_t offset = receiver.getFrequencyOffset();
    Serial.print(F("[AX.25] RSSI: "));
    Serial.print(radio.getRSSI());
    Serial.print(F(" dBm, frequency offset: "));
    Serial.print(offset);
    Serial.println(F(" Hz"));

    // the module's crystal is usually off by a few ppm, which at 144 MHz
    // can be a large part of the 3 kHz deviation; move half-way towards
    // the measured offset each time (each transmitter is a little off too)
    if(autoTune && ((offset > 250) || (offset < -250))) {
      correction += offset / 2;
      radio.setFrequency(frequency + correction);
      receiver.begin(pin);
      Serial.print(F("[AX.25] Retuned by "));
      Serial.print(correction);
      Serial.println(F(" Hz"));
    }
  }
}