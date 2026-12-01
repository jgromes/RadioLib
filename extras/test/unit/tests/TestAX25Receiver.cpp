// boost test header
#include <boost/test/unit_test.hpp>

#include <vector>
#include <random>
#include <cmath>
#include <cstring>

#include <RadioLib.h>

// HAL that runs on virtual time: records tone() calls made by the AFSK transmitter,
// and serves samples to digitalRead() for the receiver interrupt
class AX25TestHal : public RadioLibHal {
  public:
    AX25TestHal() : RadioLibHal(0, 1, 0, 1, 0, 1) {}

    struct ToneEvent { uint64_t t; unsigned freq; };
    std::vector<ToneEvent> tones;
    void (*isr)(void) = nullptr;
    uint32_t sample = 0;
    uint64_t now = 0;

    void pinMode(uint32_t, uint32_t) override {}
    void digitalWrite(uint32_t, uint32_t) override {}
    uint32_t digitalRead(uint32_t) override { return(sample); }
    void attachInterrupt(uint32_t, void (*cb)(void), uint32_t) override { isr = cb; }
    void detachInterrupt(uint32_t) override { isr = nullptr; }
    void delay(RadioLibTime_t ms) override { now += ms*1000; }
    void delayMicroseconds(RadioLibTime_t us) override { now += us; }
    RadioLibTime_t millis() override { return(now/1000); }
    RadioLibTime_t micros() override { return(now++); }
    long pulseIn(uint32_t, uint32_t, RadioLibTime_t) override { return(0); }
    int16_t spiBegin() override { return(RADIOLIB_ERR_NONE); }
    void spiBeginTransaction() override {}
    int16_t spiTransfer(uint8_t*, size_t len, uint8_t* in) override { if(in) { memset(in, 0, len); } return(RADIOLIB_ERR_NONE); }
    void spiEndTransaction() override {}
    int16_t spiEnd() override { return(RADIOLIB_ERR_NONE); }
    void tone(uint32_t, unsigned int freq, RadioLibTime_t) override { tones.push_back({now, freq}); }
    void noTone(uint32_t) override { tones.push_back({now, 0}); }
    uint32_t pinToInterrupt(uint32_t pin) override { return(pin); }
};

// FSK radio in direct mode, just enough for AFSK transmit and direct receive
class AX25TestPhy : public PhysicalLayer {
  public:
    Module* mod;
    AX25TestHal* hal;
    uint32_t bitRate = 0;
    explicit AX25TestPhy(Module* m, AX25TestHal* h) : mod(m), hal(h) {}
    Module* getMod() override { return(mod); }
    int16_t transmitDirect(uint32_t) override { return(RADIOLIB_ERR_NONE); }
    int16_t receiveDirect() override { return(RADIOLIB_ERR_NONE); }
    int16_t standby() override { return(RADIOLIB_ERR_NONE); }
    int16_t standby(uint8_t) override { return(RADIOLIB_ERR_NONE); }
    int16_t setBitRate(uint32_t br) override { bitRate = br; return(RADIOLIB_ERR_NONE); }
    int16_t setFrequencyDeviation(uint32_t) override { return(RADIOLIB_ERR_NONE); }
    int16_t setDataShaping(uint8_t) override { return(RADIOLIB_ERR_NONE); }
    int16_t setEncoding(uint8_t) override { return(RADIOLIB_ERR_NONE); }
    void setDirectAction(void (*func)(void)) override { hal->attachInterrupt(0, func, 0); }
};

// what an FSK demodulator outputs for an AFSK-over-FM signal: the sign of the instantaneous frequency,
// sampled by the data clock; noise is added to the instantaneous frequency
struct Channel {
  double sampleRate = 26400;
  double deviation = 3000;
  double offset = 0;
  double noise = 0;       // standard deviation of frequency noise, Hz
  uint32_t seed = 1;
};

static std::vector<uint8_t> synthesize(const std::vector<AX25TestHal::ToneEvent>& tones, const Channel& ch, double padding = 0.1) {
  std::vector<uint8_t> out;
  std::mt19937 rng(ch.seed);
  std::normal_distribution<double> gauss(0.0, 1.0);
  auto push = [&](double instFreq) {
    double f = instFreq + ch.offset + ch.noise*gauss(rng);
    out.push_back(f > 0 ? 1 : 0);
  };

  // silence (noise only) before and after
  size_t pad = (size_t)(padding*ch.sampleRate);
  for(size_t i = 0; i < pad; i++) { out.push_back(gauss(rng) > 0 ? 1 : 0); }

  // tones, phase-continuous
  double phase = 0;
  double t0 = (double)tones.front().t*1e-6;
  double tEnd = (double)tones.back().t*1e-6;
  size_t ev = 0;
  for(double t = t0; t < tEnd; t += 1.0/ch.sampleRate) {
    while((ev + 1 < tones.size()) && ((double)tones[ev + 1].t*1e-6 <= t)) { ev++; }
    phase += 2.0*M_PI*tones[ev].freq/ch.sampleRate;
    push(ch.deviation*sin(phase));
  }

  for(size_t i = 0; i < pad; i++) { out.push_back(gauss(rng) > 0 ? 1 : 0); }
  return(out);
}

// test fixture: transmitter and receiver sharing one virtual HAL
struct AX25Fixture {
  AX25TestHal hal;
  Module mod;
  AX25TestPhy phy;
  AFSKClient audio;
  AX25Client ax25;
  APRSClient aprs;
  AX25Receiver rx;

  AX25Fixture() : mod(&hal, 1, 2, 3, 4), phy(&mod, &hal), audio(&phy, 5), ax25(&audio), aprs(&ax25), rx(&phy) {
    ax25.begin("N0CALL", 7, 16);
    aprs.begin('>');
  }

  // run samples through the interrupt path, read out everything that gets decoded
  std::vector<std::vector<uint8_t>> receive(const std::vector<uint8_t>& samples) {
    std::vector<std::vector<uint8_t>> frames;
    BOOST_REQUIRE(rx.begin(7) == RADIOLIB_ERR_NONE);
    BOOST_REQUIRE(hal.isr != nullptr);
    for(size_t i = 0; i < samples.size(); i++) {
      hal.sample = samples[i];
      hal.isr();
      if(((i % 512) == 0) || (i == samples.size() - 1)) {
        if(rx.update()) {
          uint8_t buff[RADIOLIB_AX25_RX_MAX_FRAME_LEN];
          size_t len = sizeof(buff);
          BOOST_REQUIRE(rx.readRaw(buff, &len) == RADIOLIB_ERR_NONE);
          frames.push_back(std::vector<uint8_t>(buff, buff + len));
        }
      }
    }
    return(frames);
  }

  std::vector<AX25TestHal::ToneEvent> takeTones() {
    std::vector<AX25TestHal::ToneEvent> t = hal.tones;
    hal.tones.clear();
    return(t);
  }
};

static AX25Frame decode(const std::vector<uint8_t>& raw) {
  AX25Frame frame("", 0, "", 0, 0);
  BOOST_REQUIRE(AX25Receiver::decodeFrame(raw.data(), raw.size(), &frame) == RADIOLIB_ERR_NONE);
  return(frame);
}

static std::string info(const AX25Frame& frame) {
  return(std::string((const char*)frame.info, frame.infoLen));
}

BOOST_AUTO_TEST_SUITE(suite_AX25Receiver)

BOOST_AUTO_TEST_CASE(AX25Receiver_FCS) {
  BOOST_TEST_MESSAGE("--- Test AX25Receiver FCS (CRC-16/X.25) ---");
  const char* check = "123456789";
  BOOST_TEST(AX25Receiver::fcs((const uint8_t*)check, 9) == 0x906E);
}

BOOST_AUTO_TEST_CASE(AX25Receiver_SampleRate) {
  BOOST_TEST_MESSAGE("--- Test AX25Receiver sample rate validation ---");
  AFSKDemodulator demod;
  BOOST_TEST(demod.begin(26400) == RADIOLIB_ERR_NONE);
  BOOST_TEST(demod.begin(13200) == RADIOLIB_ERR_NONE);
  BOOST_TEST(demod.begin(9600) == RADIOLIB_ERR_NONE);
  BOOST_TEST(demod.begin(10000) == RADIOLIB_ERR_INVALID_BIT_RATE);   // not a multiple of 1200
  BOOST_TEST(demod.begin(3600) == RADIOLIB_ERR_INVALID_BIT_RATE);    // too few samples per symbol
  BOOST_TEST(demod.begin(48000) == RADIOLIB_ERR_INVALID_BIT_RATE);   // too many samples per symbol
  BOOST_TEST(demod.begin(4800) == RADIOLIB_ERR_NONE);                // 4 samples per symbol, 2200 Hz still below Nyquist
  BOOST_TEST(demod.begin(4800, 1200, 2600) == RADIOLIB_ERR_INVALID_FREQUENCY);   // space tone above Nyquist
}

BOOST_AUTO_TEST_CASE(AX25Receiver_Loopback_APRS) {
  BOOST_TEST_MESSAGE("--- Test AX25Receiver loopback with APRSClient ---");
  AX25Fixture f;
  char dest[] = "APRS", lat[] = "4911.67N", lon[] = "01635.96E", msg[] = "RadioLib APRS receive test";
  BOOST_REQUIRE(f.aprs.sendPosition(dest, 0, lat, lon, msg) == RADIOLIB_ERR_NONE);

  Channel ch;
  auto frames = f.receive(synthesize(f.takeTones(), ch));
  BOOST_REQUIRE(frames.size() == 1);
  AX25Frame frame = decode(frames[0]);
  BOOST_TEST(std::string(frame.srcCallsign) == "N0CALL");
  BOOST_TEST(frame.srcSSID == 7);
  BOOST_TEST(std::string(frame.destCallsign) == "APRS");
  BOOST_TEST(frame.destSSID == 0);
  BOOST_TEST(frame.numRepeaters == 0);
  BOOST_TEST(frame.control == (RADIOLIB_AX25_CONTROL_U_UNNUMBERED_INFORMATION | RADIOLIB_AX25_CONTROL_UNNUMBERED_FRAME));
  BOOST_TEST(frame.protocolID == RADIOLIB_AX25_PID_NO_LAYER_3);
  BOOST_TEST(info(frame) == "=4911.67N/01635.96E>RadioLib APRS receive test");
  BOOST_TEST(f.rx.crcErrors == 0);
}

BOOST_AUTO_TEST_CASE(AX25Receiver_Loopback_RepeatersAndStuffing) {
  BOOST_TEST_MESSAGE("--- Test AX25Receiver loopback with digipeater path and bit stuffing ---");
  AX25Fixture f;

  // runs of 0xFF force a stuffed bit after every five ones
  uint8_t payload[64];
  for(int i = 0; i < 64; i++) { payload[i] = (i % 3) ? 0xFF : (uint8_t)i; }
  AX25Frame tx("APZRLB", 0, "OK1RLB", 9, RADIOLIB_AX25_CONTROL_U_UNNUMBERED_INFORMATION | RADIOLIB_AX25_CONTROL_UNNUMBERED_FRAME,
               RADIOLIB_AX25_PID_NO_LAYER_3, payload, sizeof(payload));
  char r1[] = "WIDE1", r2[] = "WIDE2";
  char* reps[] = { r1, r2 };
  uint8_t repSSIDs[] = { 1, 2 };
  BOOST_REQUIRE(tx.setRepeaters(reps, repSSIDs, 2) == RADIOLIB_ERR_NONE);
  BOOST_REQUIRE(f.ax25.sendFrame(&tx) == RADIOLIB_ERR_NONE);

  Channel ch;
  auto frames = f.receive(synthesize(f.takeTones(), ch));
  BOOST_REQUIRE(frames.size() == 1);
  AX25Frame frame = decode(frames[0]);
  BOOST_TEST(std::string(frame.srcCallsign) == "OK1RLB");
  BOOST_TEST(frame.srcSSID == 9);
  BOOST_TEST(std::string(frame.destCallsign) == "APZRLB");
  BOOST_REQUIRE(frame.numRepeaters == 2);
  BOOST_TEST(std::string(frame.repeaterCallsigns[0]) == "WIDE1");
  BOOST_TEST(frame.repeaterSSIDs[0] == 1);
  BOOST_TEST(std::string(frame.repeaterCallsigns[1]) == "WIDE2");
  BOOST_TEST(frame.repeaterSSIDs[1] == 2);
  BOOST_REQUIRE(frame.infoLen == sizeof(payload));
  BOOST_TEST(memcmp(frame.info, payload, sizeof(payload)) == 0);
}

BOOST_AUTO_TEST_CASE(AX25Receiver_Loopback_Impairments) {
  BOOST_TEST_MESSAGE("--- Test AX25Receiver with noise and frequency offset ---");

  // in this channel, decoding of the 75-byte frame below starts failing at about 1200 Hz of noise
  // (11 % of samples flipped) and stops entirely at 1800 Hz (17 %), noise levels here leave a margin
  struct Case { const char* name; double offset; double noise; double deviation; };
  const Case cases[] = {
    { "noise",                  0,     700, 3000 },
    { "offset +1.5 kHz",     1500,     500, 3000 },
    { "offset -1.5 kHz",    -1500,     500, 3000 },
    { "low deviation",          0,     500, 2000 },
  };

  for(const Case& c : cases) {
    AX25Fixture f;
    char m[] = ">Status message long enough to accumulate some timing error over ~1000 bits";
    char dest[] = "APRS";
    for(uint32_t seed = 1; seed <= 5; seed++) {
      BOOST_REQUIRE(f.ax25.transmit(m, dest) == RADIOLIB_ERR_NONE);
      Channel ch;
      ch.offset = c.offset;
      ch.noise = c.noise;
      ch.deviation = c.deviation;
      ch.seed = seed;
      auto frames = f.receive(synthesize(f.takeTones(), ch));
      BOOST_TEST_INFO(c.name << ", seed " << seed);
      BOOST_REQUIRE(frames.size() == 1);
      BOOST_TEST(info(decode(frames[0])) == std::string(m));
    }
  }
}

BOOST_AUTO_TEST_CASE(AX25Receiver_FrequencyOffsetEstimate) {
  BOOST_TEST_MESSAGE("--- Test AX25Receiver frequency offset estimate ---");
  for(int32_t offset : { -1500, -500, 0, 800, 1500 }) {
    AX25Fixture f;
    char m[] = ">offset estimate";
    char dest[] = "APRS";
    BOOST_REQUIRE(f.ax25.transmit(m, dest) == RADIOLIB_ERR_NONE);
    Channel ch;
    ch.offset = offset;
    auto frames = f.receive(synthesize(f.takeTones(), ch));
    BOOST_REQUIRE(frames.size() == 1);
    BOOST_TEST_INFO("offset " << offset);
    BOOST_TEST(std::abs(f.rx.getFrequencyOffset() - offset) < 150);
  }
}

BOOST_AUTO_TEST_CASE(AX25Receiver_DutyCycle) {
  BOOST_TEST_MESSAGE("--- Test AFSKDemodulator duty cycle in units of 0.1 % ---");
  AFSKDemodulator demod;
  BOOST_REQUIRE(demod.begin(26400) == RADIOLIB_ERR_NONE);

  // no samples yet: centered
  BOOST_TEST(demod.getDutyCycle() == 500);

  // 1 of 4 samples high
  for(int i = 0; i < 4000; i++) { demod.process((i % 4) == 0); }
  BOOST_TEST(demod.getDutyCycle() == 250);

  demod.resetDutyCycle();
  for(int i = 0; i < 1000; i++) { demod.process(1); }
  BOOST_TEST(demod.getDutyCycle() == 1000);

  demod.resetDutyCycle();
  for(int i = 0; i < 1000; i++) { demod.process(0); }
  BOOST_TEST(demod.getDutyCycle() == 0);

  // counts large enough to need scaling down before the multiplication
  demod.dutyOnes = 3000000000UL;
  demod.dutyTotal = 4000000000UL;
  BOOST_TEST(demod.getDutyCycle() == 750);
}

BOOST_AUTO_TEST_CASE(AX25Receiver_FrequencyOffsetMapping) {
  BOOST_TEST_MESSAGE("--- Test AX25Receiver duty cycle to frequency offset mapping ---");
  AX25TestHal hal;
  Module mod(&hal, 1, 2, 3, 4);
  AX25TestPhy phy(&mod, &hal);
  AX25Receiver rx(&phy);

  // f = -D*cos(pi*d), the integer implementation must stay close to the floating point reference
  for(uint16_t duty = 0; duty <= 1000; duty++) {
    rx.readyDutyCycle = duty;
    double ref = -(double)RADIOLIB_AX25_RX_NOMINAL_DEVIATION * cos(M_PI * (double)duty / 1000.0);
    BOOST_TEST_INFO("duty " << duty);
    BOOST_TEST(fabs((double)rx.getFrequencyOffset() - ref) < 15.0);
  }

  // exact at the ends and in the middle
  rx.readyDutyCycle = 0;
  BOOST_TEST(rx.getFrequencyOffset() == -RADIOLIB_AX25_RX_NOMINAL_DEVIATION);
  rx.readyDutyCycle = 500;
  BOOST_TEST(rx.getFrequencyOffset() == 0);
  rx.readyDutyCycle = 1000;
  BOOST_TEST(rx.getFrequencyOffset() == RADIOLIB_AX25_RX_NOMINAL_DEVIATION);

  // out of range values are clamped
  rx.readyDutyCycle = 1500;
  BOOST_TEST(rx.getFrequencyOffset() == RADIOLIB_AX25_RX_NOMINAL_DEVIATION);
}

BOOST_AUTO_TEST_CASE(AX25Receiver_NoiseOnly) {
  BOOST_TEST_MESSAGE("--- Test AX25Receiver does not produce frames from noise ---");
  AX25Fixture f;
  std::mt19937 rng(1234);
  std::vector<uint8_t> samples(26400*30);
  for(auto& s : samples) { s = rng() & 1; }
  auto frames = f.receive(samples);
  BOOST_TEST(frames.size() == 0);
}

BOOST_AUTO_TEST_CASE(AX25Receiver_Overflow) {
  BOOST_TEST_MESSAGE("--- Test AX25Receiver sample queue overflow ---");
  AX25Fixture f;
  BOOST_REQUIRE(f.rx.begin(7) == RADIOLIB_ERR_NONE);
  // the data clock that drives sampling runs at the sample rate, in bps
  BOOST_TEST(f.phy.bitRate == (uint32_t)RADIOLIB_AX25_RX_SAMPLE_RATE);

  // fill the queue without ever calling update()
  for(size_t i = 0; i < 8*RADIOLIB_AX25_RX_SAMPLE_BUFF_SIZE + 64; i++) {
    f.hal.sample = i & 1;
    f.hal.isr();
  }
  f.rx.update();
  BOOST_TEST(f.rx.samplesOverflowed == 1);

  // reading with nothing available
  uint8_t buff[8];
  size_t len = sizeof(buff);
  BOOST_TEST(f.rx.readRaw(buff, &len) == RADIOLIB_ERR_RX_TIMEOUT);

  // standby detaches the receiver from the interrupt
  BOOST_TEST(f.rx.standby() == RADIOLIB_ERR_NONE);
  f.hal.isr();
}

BOOST_AUTO_TEST_CASE(AX25Receiver_SecondFrameDropped) {
  BOOST_TEST_MESSAGE("--- Test AX25Receiver drops frames when the previous one was not read ---");
  AX25Fixture f;
  char m[] = ">first";
  char dest[] = "APRS";
  BOOST_REQUIRE(f.ax25.transmit(m, dest) == RADIOLIB_ERR_NONE);
  std::vector<uint8_t> samples = synthesize(f.takeTones(), Channel());
  std::vector<uint8_t> twice(samples);
  twice.insert(twice.end(), samples.begin(), samples.end());

  BOOST_REQUIRE(f.rx.begin(7) == RADIOLIB_ERR_NONE);
  for(uint8_t s : twice) {
    f.hal.sample = s;
    f.hal.isr();
    f.rx.update();
  }
  BOOST_TEST(f.rx.available() == 1);
  BOOST_TEST(f.rx.framesDropped == 1);

  // buffer too small: error, and the frame stays available
  uint8_t small[4];
  size_t len = sizeof(small);
  BOOST_TEST(f.rx.readRaw(small, &len) == RADIOLIB_ERR_PACKET_TOO_LONG);
  BOOST_TEST(f.rx.available() == 1);

  // readFrame (the path used by the example sketch) consumes it
  AX25Frame frame("", 0, "", 0, 0);
  BOOST_TEST(f.rx.readFrame(&frame) == RADIOLIB_ERR_NONE);
  BOOST_TEST(info(frame) == std::string(m));
  BOOST_TEST(f.rx.available() == 0);
  BOOST_TEST(f.rx.readFrame(&frame) == RADIOLIB_ERR_RX_TIMEOUT);
  BOOST_TEST(f.rx.readFrame(nullptr) != RADIOLIB_ERR_NONE);
}

BOOST_AUTO_TEST_CASE(AX25Receiver_FrameTooLong) {
  BOOST_TEST_MESSAGE("--- Test AX25Receiver discards over-long frames ---");
  AX25Fixture f;
  BOOST_REQUIRE(f.rx.begin(7) == RADIOLIB_ERR_NONE);

  // feed bits directly into the deframer: flag, then more data than any valid frame, then flag
  auto flag = [&]() { for(int i = 0; i < 8; i++) { f.rx.processBit((RADIOLIB_AX25_FLAG >> i) & 1); } };
  flag();
  for(int i = 0; i < 8*(RADIOLIB_AX25_RX_MAX_FRAME_LEN + 10); i++) { f.rx.processBit(i & 1); }
  BOOST_TEST(f.rx.hdlcInFrame == false);
  flag();
  BOOST_TEST(f.rx.available() == 0);
  BOOST_TEST(f.rx.crcErrors == 0);
}

BOOST_AUTO_TEST_CASE(AX25Receiver_DecodeFrameTypes) {
  BOOST_TEST_MESSAGE("--- Test AX25Receiver::decodeFrame on I, S and U frames ---");
  auto addr = [](std::vector<uint8_t>& v, const char* call, uint8_t ssid, bool last) {
    for(size_t i = 0; i < 6; i++) { v.push_back((uint8_t)((i < strlen(call) ? call[i] : ' ') << 1)); }
    v.push_back((uint8_t)(0x60 | (ssid << 1) | (last ? 1 : 0)));
  };

  // I frame: N(R) = 5, P = 1, N(S) = 3
  std::vector<uint8_t> iFrame;
  addr(iFrame, "DEST", 1, false);
  addr(iFrame, "SRC", 2, true);
  iFrame.push_back((5 << 5) | 0x10 | (3 << 1));
  iFrame.push_back(0xF0);
  iFrame.push_back('x');
  AX25Frame frame = decode(iFrame);
  BOOST_TEST(frame.rcvSeqNumber == 5);
  BOOST_TEST(frame.sendSeqNumber == 3);
  BOOST_TEST(frame.control == 0x10);
  BOOST_TEST(frame.protocolID == 0xF0);
  BOOST_TEST(info(frame) == "x");

  // S frame (receive ready), N(R) = 6: no PID, no info
  std::vector<uint8_t> sFrame;
  addr(sFrame, "DEST", 0, false);
  addr(sFrame, "SRC", 0, true);
  sFrame.push_back((6 << 5) | RADIOLIB_AX25_CONTROL_S_RECEIVE_READY | RADIOLIB_AX25_CONTROL_SUPERVISORY_FRAME);
  frame = decode(sFrame);
  BOOST_TEST(frame.rcvSeqNumber == 6);
  BOOST_TEST(frame.control == (RADIOLIB_AX25_CONTROL_S_RECEIVE_READY | RADIOLIB_AX25_CONTROL_SUPERVISORY_FRAME));
  BOOST_TEST(frame.protocolID == 0);
  BOOST_TEST(frame.infoLen == 0);

  // U frame other than UI (disconnect): no PID
  std::vector<uint8_t> uFrame;
  addr(uFrame, "DEST", 0, false);
  addr(uFrame, "SRC", 0, true);
  uFrame.push_back(RADIOLIB_AX25_CONTROL_U_DISCONNECT | RADIOLIB_AX25_CONTROL_UNNUMBERED_FRAME);
  frame = decode(uFrame);
  BOOST_TEST(frame.control == (RADIOLIB_AX25_CONTROL_U_DISCONNECT | RADIOLIB_AX25_CONTROL_UNNUMBERED_FRAME));
  BOOST_TEST(frame.protocolID == 0);

  // decoding into a frame that already has repeaters and info must replace them
  std::vector<uint8_t> path;
  addr(path, "APRS", 0, false);
  addr(path, "SRC", 0, false);
  addr(path, "WIDE1", 1, true);
  path.push_back(0x03);
  path.push_back(0xF0);
  path.push_back('!');
  frame = decode(path);
  BOOST_REQUIRE(AX25Receiver::decodeFrame(sFrame.data(), sFrame.size(), &frame) == RADIOLIB_ERR_NONE);
  BOOST_TEST(frame.numRepeaters == 0);
  BOOST_TEST(frame.infoLen == 0);
}

BOOST_AUTO_TEST_CASE(AX25Receiver_DecodeFrameInvalid) {
  BOOST_TEST_MESSAGE("--- Test AX25Receiver::decodeFrame on malformed input ---");
  AX25Frame frame("", 0, "", 0, 0);
  uint8_t buff[100];

  // no address field has the end bit set
  memset(buff, 'A' << 1, sizeof(buff));
  BOOST_TEST(AX25Receiver::decodeFrame(buff, 15, &frame) == RADIOLIB_ERR_PACKET_TOO_SHORT);
  BOOST_TEST(AX25Receiver::decodeFrame(buff, sizeof(buff), &frame) == RADIOLIB_ERR_INVALID_NUM_REPEATERS);

  // only one address
  buff[6] = 0x61;
  BOOST_TEST(AX25Receiver::decodeFrame(buff, 15, &frame) == RADIOLIB_ERR_PACKET_TOO_SHORT);

  // UI frame that ends before PID
  buff[6] = 0x60;
  buff[13] = 0x61;
  buff[14] = 0x03;
  BOOST_TEST(AX25Receiver::decodeFrame(buff, 15, &frame) == RADIOLIB_ERR_PACKET_TOO_SHORT);

  BOOST_TEST(AX25Receiver::decodeFrame(nullptr, 15, &frame) != RADIOLIB_ERR_NONE);
  BOOST_TEST(AX25Receiver::decodeFrame(buff, 15, nullptr) != RADIOLIB_ERR_NONE);
}

BOOST_AUTO_TEST_SUITE_END()
