#include <boost/test/unit_test.hpp>

#include "ModuleFixture.hpp"

#include "modules/SX127x/SX1276.h"

// emulated SX127x, just the register file and interrupt flags
class EmulatedSX127x : public EmulatedRadio {
  public:
    uint8_t HandleSPI(uint8_t b) override {
      // the first byte is address and direction
      if(this->first) {
        this->first = false;
        this->write = b & 0x80;
        this->addr = b & 0x7F;
        return(0x00);
      }

      uint8_t val = this->regs[this->addr];
      if(this->write) {
        // interrupt flags are cleared by writing 1
        this->regs[this->addr] = (this->addr == RADIOLIB_SX127X_REG_IRQ_FLAGS) ? (val & ~b) : b;
      }
      return(val);
    }

    void HandleGPIO() override {
      if(this->cs->event) {
        this->first = true;
      }
    }

    // end the scan: both interrupts are raised at the same time
    void finishScan(bool detected) {
      this->regs[RADIOLIB_SX127X_REG_IRQ_FLAGS] = RADIOLIB_SX127X_CLEAR_IRQ_FLAG_CAD_DONE;
      this->irq->value = 1;
      if(detected) {
        this->regs[RADIOLIB_SX127X_REG_IRQ_FLAGS] |= RADIOLIB_SX127X_CLEAR_IRQ_FLAG_CAD_DETECTED;
        this->gpio->value = 1;
      }
    }

    // release the interrupt pins
    void reset() {
      this->irq->value = 0;
      this->gpio->value = 0;
    }

  private:
    uint8_t regs[128] = { 0 };
    uint8_t addr = 0;
    bool first = true;
    bool write = false;
};

// HAL that ends the running scan after the given number of pin reads, right before the next one
class ScanHal : public TestHal {
  public:
    EmulatedSX127x* chip = nullptr;
    int readsLeft = -1;
    bool detected = false;

    uint32_t digitalRead(uint32_t pin) override {
      if((this->readsLeft >= 0) && (this->readsLeft-- == 0)) {
        this->chip->finishScan(this->detected);
      }
      return(TestHal::digitalRead(pin));
    }
};

class SX127xFixture {
  public:
    ScanHal hal;
    EmulatedSX127x chip;
    Module mod = Module(&hal, EMULATED_RADIO_NSS_PIN, EMULATED_RADIO_IRQ_PIN, EMULATED_RADIO_RST_PIN, EMULATED_RADIO_GPIO_PIN);
    SX1276 radio = SX1276(&mod);

    SX127xFixture() {
      hal.init();
      hal.connectRadio(&chip);
      hal.chip = &chip;
      hal.spiLogEnabled = false;
      mod.init();
      radio.setActiveModem(RADIOLIB_SX127X_LORA);
    }
};

BOOST_AUTO_TEST_SUITE(suite_SX127x)

  BOOST_FIXTURE_TEST_CASE(SX127x_scanChannel, SX127xFixture)
  {
    BOOST_TEST_MESSAGE("--- Test SX127x::scanChannel ---");

    // the scan may end before the first pin read or between any two
    for(int reads : { 0, 1, 2, 3, 4 }) {
      for(bool detected : { false, true }) {
        chip.reset();
        hal.readsLeft = reads;
        hal.detected = detected;
        BOOST_TEST(radio.scanChannel() == (detected ? RADIOLIB_LORA_DETECTED : RADIOLIB_CHANNEL_FREE),
          "scan ended after pin read " << reads << ", detected = " << detected);
        BOOST_TEST(hal.readsLeft == -1, "returned before the scan ended");
      }
    }
  }

BOOST_AUTO_TEST_SUITE_END()
