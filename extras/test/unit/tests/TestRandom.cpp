#include <boost/test/unit_test.hpp>
#include <algorithm>
#include <cstring>
#include <functional>
#include <vector>

#include "TestHal.hpp"

namespace {
class RandomHal : public TestHal {
  public:
    std::vector<std::vector<uint8_t>> transfers;
    std::function<void(const uint8_t*, size_t, uint8_t*)> reply;

    int16_t spiTransfer(uint8_t* out, size_t len, uint8_t* in) override {
      transfers.emplace_back(out, out + len);
      memset(in, 0x22, len);
      reply(out, len, in);
      return(RADIOLIB_ERR_NONE);
    }

    void delay(unsigned long) override { }
    void delayMicroseconds(unsigned long) override { }
};

struct RandomFixture {
  RandomHal hal;
  EmulatedRadio hardware;
  Module mod{&hal, EMULATED_RADIO_NSS_PIN, EMULATED_RADIO_IRQ_PIN, EMULATED_RADIO_RST_PIN, EMULATED_RADIO_GPIO_PIN};

  RandomFixture() {
    hal.connectRadio(&hardware);
    mod.init();
  }
};

struct SxFixture : RandomFixture {
  SX1262 radio{&mod};
  uint8_t lna = 0x55, mixer = 0xA5;
  bool failRx = false;
  unsigned int samples = 0;

  SxFixture() {
    mod.spiConfig.stream = true;
    mod.spiConfig.widths[RADIOLIB_MODULE_SPI_WIDTH_ADDR] = Module::BITS_16;
    mod.spiConfig.widths[RADIOLIB_MODULE_SPI_WIDTH_CMD] = Module::BITS_8;
    mod.spiConfig.cmds[RADIOLIB_MODULE_SPI_COMMAND_READ] = 0x1D;
    mod.spiConfig.cmds[RADIOLIB_MODULE_SPI_COMMAND_WRITE] = 0x0D;
    mod.spiConfig.cmds[RADIOLIB_MODULE_SPI_COMMAND_STATUS] = 0xC0;
    mod.spiConfig.statusPos = 1;
    mod.spiConfig.parseStatusCb = SX126x::SPIparseStatus;
    hal.reply = [this](const uint8_t* out, size_t len, uint8_t* in) {
      if(out[0] == 0x82) {
        BOOST_TEST((lna & 0x01) == 0);
        BOOST_TEST((mixer & 0x80) == 0);
        if(failRx) {
          in[1] = RADIOLIB_SX126X_STATUS_CMD_FAILED;
        }
      } else if((len >= 3) && (out[0] == 0x1D) && (out[1] == 0x08) && (out[2] == 0x19)) {
        BOOST_REQUIRE_EQUAL(len, 8U);
        const uint8_t sample[] = { uint8_t(++samples), 0x00, 0xFF, 0xC6 };
        memcpy(in + 4, sample, sizeof(sample));
      } else if((len >= 4) && (out[1] == 0x08) && ((out[2] == 0xE2) || (out[2] == 0xE5))) {
        uint8_t& reg = (out[2] == 0xE2) ? lna : mixer;
        if(out[0] == 0x1D) {
          BOOST_REQUIRE_EQUAL(len, 5U);
          in[4] = reg;
        } else if(out[0] == 0x0D) {
          reg = out[3];
        }
      }
    };
  }
};
}

BOOST_AUTO_TEST_SUITE(suite_Random)

BOOST_FIXTURE_TEST_CASE(SX126x_AnalogSettings, SxFixture) {
  failRx = true;
  BOOST_TEST(radio.randomByte() == 0);
  BOOST_TEST(lna == 0x55);
  BOOST_TEST(mixer == 0xA5);
  BOOST_TEST(std::count(hal.transfers.begin(), hal.transfers.end(), std::vector<uint8_t>{0x0D, 0x08, 0xE5, 0x25}) == 1);

  // when the RNG is already enabled, neither bit should be set on return
  lna = 0x54;
  mixer = 0x25;
  radio.randomByte();
  BOOST_TEST(lna == 0x54);
  BOOST_TEST(mixer == 0x25);
}

BOOST_FIXTURE_TEST_CASE(SX126x_Burst, SxFixture) {
  BOOST_TEST(radio.randomByte() == 1);
  BOOST_TEST(lna == 0x55);
  BOOST_TEST(mixer == 0xA5);
  BOOST_TEST(std::count(hal.transfers.begin(), hal.transfers.end(), std::vector<uint8_t>{0x80, 0x00}) == 1);
  size_t count = hal.transfers.size();
  BOOST_TEST(radio.randomByte() == 0);
  BOOST_TEST(radio.randomByte() == 0xFF);
  BOOST_TEST(radio.randomByte() == 0xC6);
  BOOST_TEST(hal.transfers.size() == count);
  BOOST_TEST(radio.randomByte() == 2);
  radio.reset(false);
  BOOST_TEST(radio.randomByte() == 3);
}

BOOST_FIXTURE_TEST_CASE(SX126x_TransferError, SxFixture) {
  auto handleRegister = hal.reply;
  hal.reply = [&](const uint8_t* out, size_t len, uint8_t* in) {
    handleRegister(out, len, in);
    if((out[0] == RADIOLIB_SX126X_CMD_READ_REGISTER) && (len == 8)) {
      in[1] = RADIOLIB_SX126X_STATUS_CMD_FAILED;
    }
  };
  BOOST_TEST(radio.randomByte() == 0);
  BOOST_TEST(lna == 0x55);
  BOOST_TEST(mixer == 0xA5);
  hal.reply = handleRegister;
  BOOST_TEST(radio.randomByte() == 2);
}

BOOST_AUTO_TEST_SUITE_END()
