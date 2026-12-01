#include "AX25Receiver.h"

#include <string.h>

#if defined(ESP_PLATFORM)
#include "esp_attr.h"
#endif

#if !RADIOLIB_EXCLUDE_AX25 && !RADIOLIB_EXCLUDE_DIRECT_RECEIVE

#if (RADIOLIB_AX25_RX_SAMPLE_BUFF_SIZE > 256) || (RADIOLIB_AX25_RX_SAMPLE_BUFF_SIZE & (RADIOLIB_AX25_RX_SAMPLE_BUFF_SIZE - 1))
  #error "RADIOLIB_AX25_RX_SAMPLE_BUFF_SIZE must be a power of 2, at most 256"
#endif
#define RADIOLIB_AX25_RX_SAMPLE_BUFF_MASK   (RADIOLIB_AX25_RX_SAMPLE_BUFF_SIZE - 1)

// PLL phase at which a symbol is sampled is the wrap-around point (0),
// zero crossings of the tone decision should therefore happen at half-way (0x80000000)
#define RADIOLIB_AX25_RX_PLL_MIDPOINT       (0x80000000UL)

/*
  AFSKDemodulator
*/

// one full period of sin(x) in 256 steps, Q7
static const int8_t AFSKSineTable[256] = {
     0,    3,    6,    9,   12,   16,   19,   22,   25,   28,   31,   34,   37,   40,   43,   46,
    49,   51,   54,   57,   60,   63,   65,   68,   71,   73,   76,   78,   81,   83,   85,   88,
    90,   92,   94,   96,   98,  100,  102,  104,  106,  107,  109,  111,  112,  113,  115,  116,
   117,  118,  120,  121,  122,  122,  123,  124,  125,  125,  126,  126,  126,  127,  127,  127,
   127,  127,  127,  127,  126,  126,  126,  125,  125,  124,  123,  122,  122,  121,  120,  118,
   117,  116,  115,  113,  112,  111,  109,  107,  106,  104,  102,  100,   98,   96,   94,   92,
    90,   88,   85,   83,   81,   78,   76,   73,   71,   68,   65,   63,   60,   57,   54,   51,
    49,   46,   43,   40,   37,   34,   31,   28,   25,   22,   19,   16,   12,    9,    6,    3,
     0,   -3,   -6,   -9,  -12,  -16,  -19,  -22,  -25,  -28,  -31,  -34,  -37,  -40,  -43,  -46,
   -49,  -51,  -54,  -57,  -60,  -63,  -65,  -68,  -71,  -73,  -76,  -78,  -81,  -83,  -85,  -88,
   -90,  -92,  -94,  -96,  -98, -100, -102, -104, -106, -107, -109, -111, -112, -113, -115, -116,
  -117, -118, -120, -121, -122, -122, -123, -124, -125, -125, -126, -126, -126, -127, -127, -127,
  -127, -127, -127, -127, -126, -126, -126, -125, -125, -124, -123, -122, -122, -121, -120, -118,
  -117, -116, -115, -113, -112, -111, -109, -107, -106, -104, -102, -100,  -98,  -96,  -94,  -92,
   -90,  -88,  -85,  -83,  -81,  -78,  -76,  -73,  -71,  -68,  -65,  -63,  -60,  -57,  -54,  -51,
   -49,  -46,  -43,  -40,  -37,  -34,  -31,  -28,  -25,  -22,  -19,  -16,  -12,   -9,   -6,   -3,
};

// cos(x) is sin(x + 90 degrees), i.e. 64 steps ahead
#define RADIOLIB_AFSK_SIN(PHASE)          (AFSKSineTable[(PHASE) >> 24])
#define RADIOLIB_AFSK_COS(PHASE)          (AFSKSineTable[(uint8_t)(((PHASE) >> 24) + 64)])

AFSKDemodulator::AFSKDemodulator() {
  memset(this->contrib, 0, sizeof(this->contrib));
  memset(this->corr, 0, sizeof(this->corr));
}

int16_t AFSKDemodulator::begin(uint32_t sampleRate, uint16_t mark, uint16_t space, uint16_t baud) {
  if((baud == 0) || (sampleRate % baud != 0)) {
    return(RADIOLIB_ERR_INVALID_BIT_RATE);
  }

  // the correlator window spans exactly one symbol
  uint32_t samplesPerSymbol = sampleRate / baud;
  if((samplesPerSymbol < 4) || (samplesPerSymbol > RADIOLIB_AX25_RX_MAX_SAMPLES_PER_SYMBOL)) {
    return(RADIOLIB_ERR_INVALID_BIT_RATE);
  }

  // both tones must be below Nyquist
  if((2UL*mark >= sampleRate) || (2UL*space >= sampleRate)) {
    return(RADIOLIB_ERR_INVALID_FREQUENCY);
  }

  this->windowLen = (uint8_t)samplesPerSymbol;
  // phase steps are fractions of a full turn, 2^32 = 360 degrees
  this->markStep = (uint32_t)(((uint64_t)mark << 32) / sampleRate);
  this->spaceStep = (uint32_t)(((uint64_t)space << 32) / sampleRate);

  // mean tracker time constant: about 8 symbols
  this->dcShift = 0;
  while((1UL << this->dcShift) < 8UL*samplesPerSymbol) {
    this->dcShift++;
  }

  // PLL advances by one full turn per symbol
  this->pllStep = (uint32_t)((1ULL << 32) / samplesPerSymbol);

  reset();
  return(RADIOLIB_ERR_NONE);
}

void AFSKDemodulator::reset() {
  memset(this->contrib, 0, sizeof(this->contrib));
  memset(this->corr, 0, sizeof(this->corr));
  this->markPhase = 0;
  this->spacePhase = 0;
  this->windowPos = 0;
  this->dcMean = 0;
  this->pllPhase = 0;
  this->lastTone = 0;
  resetDutyCycle();
}

void AFSKDemodulator::resetDutyCycle() {
  this->dutyOnes = 0;
  this->dutyTotal = 0;
}

uint16_t AFSKDemodulator::getDutyCycle() const {
  uint32_t ones = this->dutyOnes;
  uint32_t total = this->dutyTotal;
  if(total == 0) {
    return(500);
  }

  // scale down so that the multiplication below can't overflow
  while(total > 0x3FFFFFUL) {
    ones >>= 1;
    total >>= 1;
  }
  return((uint16_t)((ones*1000UL + total/2) / total));
}

int8_t AFSKDemodulator::process(uint8_t sample) {
  // remove DC: when the radio is not tuned exactly to the signal, the zero crossings of the
  // discriminator output move and the duty cycle of the tones drifts away from 50 %
  this->dutyOnes += sample ? 1 : 0;
  this->dutyTotal++;
  int32_t x = sample ? 4096 : -4096;
  this->dcMean += (x - this->dcMean) >> this->dcShift;
  x -= this->dcMean;

  // correlate the last symbol's worth of samples against both tones (non-coherent detection):
  // add the new sample's contribution, remove the one of the sample that just left the window
  int16_t w = (int16_t)(x >> 5);
  int16_t* slot = this->contrib[this->windowPos];
  int16_t c0 = (int16_t)(w * RADIOLIB_AFSK_COS(this->markPhase));
  int16_t c1 = (int16_t)(w * RADIOLIB_AFSK_SIN(this->markPhase));
  int16_t c2 = (int16_t)(w * RADIOLIB_AFSK_COS(this->spacePhase));
  int16_t c3 = (int16_t)(w * RADIOLIB_AFSK_SIN(this->spacePhase));
  this->corr[0] += c0 - slot[0];
  this->corr[1] += c1 - slot[1];
  this->corr[2] += c2 - slot[2];
  this->corr[3] += c3 - slot[3];
  slot[0] = c0; slot[1] = c1; slot[2] = c2; slot[3] = c3;
  this->markPhase += this->markStep;
  this->spacePhase += this->spaceStep;
  this->windowPos++;
  if(this->windowPos >= this->windowLen) {
    this->windowPos = 0;
  }

  // window values are at most 256 and references 127, so the sums are at most 32*127*256 = 2^20;
  // scaled down by 2^6 the squares fit comfortably into 32 bits
  int32_t mi = this->corr[0] >> 6, mq = this->corr[1] >> 6;
  int32_t si = this->corr[2] >> 6, sq = this->corr[3] >> 6;
  int32_t energyMark = mi*mi + mq*mq;
  int32_t energySpace = si*si + sq*sq;
  uint8_t tone = (energyMark > energySpace) ? 1 : 0;

  // digital PLL: nudge the phase towards the mid-point on every tone change, keeping 3/4 of the error
  // (in simulations, higher inertia did worse: frequency offset makes the mark-to-space and
  // space-to-mark transitions shift in opposite directions, and the PLL has to keep up with that)
  if(tone != this->lastTone) {
    int32_t err = (int32_t)(this->pllPhase - RADIOLIB_AX25_RX_PLL_MIDPOINT);
    err -= err / 4;
    this->pllPhase = RADIOLIB_AX25_RX_PLL_MIDPOINT + (uint32_t)err;
    this->lastTone = tone;
  }

  // advance the PLL, a symbol is complete on wrap-around
  uint32_t prev = this->pllPhase;
  this->pllPhase += this->pllStep;
  if(this->pllPhase < prev) {
    return((int8_t)tone);
  }
  return(-1);
}

/*
  AX25Receiver
*/

// global-scope ISR, same approach as PagerClient - only one receiver can be listening at a time
static AX25Receiver* receiverInstance = NULL;

#if defined(ESP8266) || defined(ESP32)
  IRAM_ATTR
#endif
void AX25ReceiverReadSample(void) {
  AX25Receiver* rx = receiverInstance;
  if(!rx) {
    return;
  }

  uint8_t bit = rx->hal->digitalRead(rx->dataPin) ? 1 : 0;
  uint8_t acc = (uint8_t)(rx->sampleAcc | (bit << rx->sampleAccLen));
  uint8_t len = rx->sampleAccLen + 1;
  if(len < 8) {
    rx->sampleAcc = acc;
    rx->sampleAccLen = len;
    return;
  }

  // a full byte of samples, commit it to the queue
  rx->sampleAcc = 0;
  rx->sampleAccLen = 0;
  uint8_t head = rx->sampleHead;
  uint8_t next = (head + 1) & RADIOLIB_AX25_RX_SAMPLE_BUFF_MASK;
  if(next == rx->sampleTail) {
    // queue full, update() is not being called often enough
    rx->sampleOverflow = 1;
    return;
  }
  rx->sampleBuff[head] = acc;
  rx->sampleHead = next;
}

AX25Receiver::AX25Receiver(PhysicalLayer* phy) {
  this->phyLayer = phy;
  this->demod.begin(this->sampleRate);
}

int16_t AX25Receiver::begin(uint32_t pin, uint32_t sampleRate) {
  // set up the demodulator first, this also validates the sample rate
  int16_t state = this->demod.begin(sampleRate);
  RADIOLIB_ASSERT(state);
  this->sampleRate = sampleRate;
  this->dataPin = pin;

  // reset everything
  this->sampleHead = 0;
  this->sampleTail = 0;
  this->sampleAcc = 0;
  this->sampleAccLen = 0;
  this->sampleOverflow = 0;
  this->hdlcBits = 0;
  this->hdlcByte = 0x80;
  this->hdlcInFrame = false;
  this->frameLen = 0;
  this->readyAvailable = false;

  // the radio's bit synchronizer generates the data clock used for sampling,
  // so the "bit rate" is actually the sample rate
  state = this->phyLayer->setBitRate(sampleRate);
  RADIOLIB_ASSERT(state);

  // no sync word matching, the PhysicalLayer direct mode buffer is not used at all
  this->phyLayer->setDirectSyncWord(0, 0);

  // cache the HAL pointer, so that the interrupt doesn't have to go through virtual calls
  this->hal = this->phyLayer->getMod()->hal;
  this->hal->pinMode(pin, this->hal->GpioModeInput);

  receiverInstance = this;
  this->phyLayer->setDirectAction(AX25ReceiverReadSample);

  return(this->phyLayer->receiveDirect());
}

int16_t AX25Receiver::standby() {
  receiverInstance = NULL;
  return(this->phyLayer->standby());
}

size_t AX25Receiver::update() {
  if(this->sampleOverflow) {
    this->sampleOverflow = 0;
    this->samplesOverflowed++;
  }

  while(this->sampleTail != this->sampleHead) {
    uint8_t tail = this->sampleTail;
    uint8_t b = this->sampleBuff[tail];
    this->sampleTail = (tail + 1) & RADIOLIB_AX25_RX_SAMPLE_BUFF_MASK;
    for(uint8_t i = 0; i < 8; i++) {
      processSample((b >> i) & 0x01);
    }
  }

  return(this->readyAvailable ? 1 : 0);
}

size_t AX25Receiver::available() {
  return(update());
}

void AX25Receiver::processSample(uint8_t sample) {
  int8_t tone = this->demod.process(sample);
  if(tone < 0) {
    return;
  }

  // NRZI: no tone change is 1, tone change is 0
  uint8_t bit = (tone == this->lastTone) ? 1 : 0;
  this->lastTone = (uint8_t)tone;
  processBit(bit);
}

void AX25Receiver::processBit(uint8_t bit) {
  // newest bit in the LSB
  this->hdlcBits = (this->hdlcBits << 1) | bit;

  // flag 0x7E: end of the previous frame and/or start of the next one
  if((this->hdlcBits & 0xFF) == RADIOLIB_AX25_FLAG) {
    if(this->hdlcInFrame && (this->frameLen >= RADIOLIB_AX25_RX_MIN_FRAME_LEN)) {
      // this flag closes a frame, so the duty cycle so far belongs to it
      this->lastDutyCycle = this->demod.getDutyCycle();
      finishFrame();
    }
    this->hdlcInFrame = true;
    this->frameLen = 0;
    this->hdlcByte = 0x80;
    // duty cycle is measured from the opening flag to the closing one
    this->demod.resetDutyCycle();
    return;
  }

  // seven or more ones: abort or idle line
  if((this->hdlcBits & 0x7F) == 0x7F) {
    this->hdlcInFrame = false;
    return;
  }

  if(!this->hdlcInFrame) {
    return;
  }

  // zero after five ones: stuffed bit, drop it
  if((this->hdlcBits & 0x3F) == 0x3E) {
    return;
  }

  // shift into the byte, LSB first; the sentinel bit reaching bit 0 marks a complete byte
  if(bit) {
    this->hdlcByte |= 0x100;
  }
  if(this->hdlcByte & 0x01) {
    if(this->frameLen >= RADIOLIB_AX25_RX_MAX_FRAME_LEN) {
      // too long to be valid, wait for the next flag
      this->hdlcInFrame = false;
      return;
    }
    this->frameBuff[this->frameLen++] = (uint8_t)(this->hdlcByte >> 1);
    this->hdlcByte = 0x80;
  } else {
    this->hdlcByte >>= 1;
  }
}

void AX25Receiver::finishFrame() {
  size_t len = this->frameLen - 2;
  uint16_t rxFcs = (uint16_t)this->frameBuff[len] | ((uint16_t)this->frameBuff[len + 1] << 8);
  if(fcs(this->frameBuff, len) != rxFcs) {
    this->crcErrors++;
    return;
  }

  if(this->readyAvailable) {
    this->framesDropped++;
    return;
  }

  memcpy(this->readyBuff, this->frameBuff, len);
  this->readyLen = len;
  this->readyDutyCycle = this->lastDutyCycle;
  this->readyAvailable = true;
}

uint16_t AX25Receiver::fcs(const uint8_t* data, size_t len) {
  // CRC-16/X.25: reflected CCITT polynomial, init 0xFFFF, final XOR 0xFFFF
  uint16_t crc = 0xFFFF;
  for(size_t i = 0; i < len; i++) {
    crc ^= data[i];
    for(uint8_t j = 0; j < 8; j++) {
      crc = (crc & 0x0001) ? ((crc >> 1) ^ 0x8408) : (crc >> 1);
    }
  }
  return(crc ^ 0xFFFF);
}

int32_t AX25Receiver::getFrequencyOffset() const {
  // for a sinusoidal tone of deviation D and carrier offset f, the discriminator output is above zero
  // for a fraction of time d = 1 - acos(f/D)/pi, therefore f = -D*cos(pi*d)
  // pi*d in sine table steps (128 per pi), with 8 fractional bits: d [0.1 %] * 128 * 256 / 1000
  uint32_t duty = this->readyDutyCycle;
  if(duty > 1000) {
    duty = 1000;
  }
  uint32_t pos = (duty*32768UL + 500) / 1000;
  uint8_t idx = (uint8_t)(pos >> 8);
  int32_t frac = (int32_t)(pos & 0xFF);

  // linear interpolation between neighboring table entries; Q7 * Q8 = Q15
  int32_t cos0 = RADIOLIB_AFSK_COS((uint32_t)idx << 24);
  int32_t cos1 = RADIOLIB_AFSK_COS((uint32_t)(uint8_t)(idx + 1) << 24);
  int32_t cosQ15 = cos0*(256 - frac) + cos1*frac;

  // the table peaks at 127, not 128
  int32_t num = -(int32_t)RADIOLIB_AX25_RX_NOMINAL_DEVIATION * cosQ15;
  int32_t den = 127L*256L;
  return((num >= 0) ? ((num + den/2) / den) : ((num - den/2) / den));
}

int16_t AX25Receiver::readRaw(uint8_t* data, size_t* len) {
  RADIOLIB_ASSERT_PTR(data);
  RADIOLIB_ASSERT_PTR(len);
  if(!this->readyAvailable) {
    return(RADIOLIB_ERR_RX_TIMEOUT);
  }
  if(*len < this->readyLen) {
    return(RADIOLIB_ERR_PACKET_TOO_LONG);
  }
  memcpy(data, this->readyBuff, this->readyLen);
  *len = this->readyLen;
  this->readyAvailable = false;
  return(RADIOLIB_ERR_NONE);
}

int16_t AX25Receiver::readFrame(AX25Frame* frame) {
  RADIOLIB_ASSERT_PTR(frame);
  if(!this->readyAvailable) {
    return(RADIOLIB_ERR_RX_TIMEOUT);
  }
  int16_t state = decodeFrame(this->readyBuff, this->readyLen, frame);
  this->readyAvailable = false;
  return(state);
}

void AX25Receiver::decodeAddress(const uint8_t* addr, char* callsign, uint8_t* ssid) {
  // address bytes are shifted left by one bit, callsigns are padded with spaces
  uint8_t len = 0;
  for(uint8_t i = 0; i < RADIOLIB_AX25_MAX_CALLSIGN_LEN; i++) {
    char c = (char)(addr[i] >> 1);
    callsign[i] = c;
    if(c != ' ') {
      len = i + 1;
    }
  }
  callsign[len] = '\0';
  *ssid = (addr[RADIOLIB_AX25_MAX_CALLSIGN_LEN] >> 1) & 0x0F;
}

int16_t AX25Receiver::decodeFrame(const uint8_t* data, size_t len, AX25Frame* frame) {
  RADIOLIB_ASSERT_PTR(data);
  RADIOLIB_ASSERT_PTR(frame);

  // count the address fields, the last one has the HDLC extension bit set
  size_t numAddr = 0;
  while(true) {
    size_t end = (numAddr + 1)*(RADIOLIB_AX25_MAX_CALLSIGN_LEN + 1);
    if(end + 1 > len) {
      // no room for the control field
      return(RADIOLIB_ERR_PACKET_TOO_SHORT);
    }
    numAddr++;
    if(data[end - 1] & RADIOLIB_AX25_SSID_HDLC_EXTENSION_END) {
      break;
    }
    if(numAddr >= 10) {
      return(RADIOLIB_ERR_INVALID_NUM_REPEATERS);
    }
  }
  if(numAddr < 2) {
    return(RADIOLIB_ERR_PACKET_TOO_SHORT);
  }

  char dest[RADIOLIB_AX25_MAX_CALLSIGN_LEN + 1];
  char src[RADIOLIB_AX25_MAX_CALLSIGN_LEN + 1];
  uint8_t destSSID = 0, srcSSID = 0;
  decodeAddress(&data[0], dest, &destSSID);
  decodeAddress(&data[RADIOLIB_AX25_MAX_CALLSIGN_LEN + 1], src, &srcSSID);

  size_t pos = numAddr*(RADIOLIB_AX25_MAX_CALLSIGN_LEN + 1);
  uint8_t control = data[pos++];
  uint8_t rcvSeq = 0, sendSeq = 0;
  bool hasPid = false;
  if((control & 0x01) == RADIOLIB_AX25_CONTROL_INFORMATION_FRAME) {
    // I frame: N(R), P, N(S), 0
    rcvSeq = (control >> 5) & 0x07;
    sendSeq = (control >> 1) & 0x07;
    control &= 0x11;
    hasPid = true;
  } else if((control & 0x03) == RADIOLIB_AX25_CONTROL_SUPERVISORY_FRAME) {
    // S frame: N(R), P/F, S, S, 0, 1
    rcvSeq = (control >> 5) & 0x07;
    control &= 0x1F;
  } else if((control & ~RADIOLIB_AX25_CONTROL_POLL_FINAL_ENABLED) == (RADIOLIB_AX25_CONTROL_U_UNNUMBERED_INFORMATION | RADIOLIB_AX25_CONTROL_UNNUMBERED_FRAME)) {
    // UI frame (e.g. APRS) is the only U frame with PID and info
    hasPid = true;
  }

  uint8_t pid = 0;
  if(hasPid) {
    if(pos >= len) {
      return(RADIOLIB_ERR_PACKET_TOO_SHORT);
    }
    pid = data[pos++];
  }

  size_t infoLen = len - pos;
  #if RADIOLIB_STATIC_ONLY
  if(infoLen > RADIOLIB_STATIC_ARRAY_SIZE) {
    return(RADIOLIB_ERR_PACKET_TOO_LONG);
  }
  #endif

  AX25Frame decoded(dest, destSSID, src, srcSSID, control, pid, &data[pos], (uint16_t)infoLen);
  decoded.setRecvSequence(rcvSeq);
  decoded.setSendSequence(sendSeq);

  // repeaters
  uint8_t numRepeaters = (uint8_t)(numAddr - 2);
  if(numRepeaters > 0) {
    char repBuff[8][RADIOLIB_AX25_MAX_CALLSIGN_LEN + 1];
    char* repPtrs[8];
    uint8_t repSSIDs[8];
    for(uint8_t i = 0; i < numRepeaters; i++) {
      decodeAddress(&data[(2 + i)*(RADIOLIB_AX25_MAX_CALLSIGN_LEN + 1)], repBuff[i], &repSSIDs[i]);
      repPtrs[i] = repBuff[i];
    }
    int16_t state = decoded.setRepeaters(repPtrs, repSSIDs, numRepeaters);
    RADIOLIB_ASSERT(state);
  }

  *frame = decoded;
  return(RADIOLIB_ERR_NONE);
}

#endif
