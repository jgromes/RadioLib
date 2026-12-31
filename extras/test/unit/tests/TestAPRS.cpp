// boost test header
#include <boost/test/unit_test.hpp>

#include <cstdlib>
#include <string>

// APRS header
#include "protocols/APRS/APRS.h"

// physical layer that only stores the last transmitted frame
class TestCapturePhy: public PhysicalLayer {
  public:
    std::string frame;
    Module* getMod() override { return(nullptr); }
    int16_t transmit(const uint8_t* data, size_t len, uint8_t addr = 0) override {
      (void)addr;
      frame.assign(reinterpret_cast<const char*>(data), len);
      return(RADIOLIB_ERR_NONE);
    }
};

// send a Mic-E frame and decode the whole degrees of longitude, speed and course, the way a receiver does
static void micERoundTrip(float lon, uint16_t heading, uint16_t speed, int* lonDeg, int* spd, int* course) {
  TestCapturePhy phy;
  APRSClient aprs(&phy);
  BOOST_REQUIRE_EQUAL(aprs.begin('>', "N0CALL", 1), RADIOLIB_ERR_NONE);
  BOOST_REQUIRE_EQUAL(aprs.sendMicE(48.5f, lon, heading, speed, RADIOLIB_APRS_MIC_E_TYPE_EN_ROUTE), RADIOLIB_ERR_NONE);

  // "<header>N0CALL-1>DDDDDD,WIDE1-1:`information"
  std::string dest = phy.frame.substr(phy.frame.find('>', RADIOLIB_APRS_LORA_HEADER_LEN) + 1, 6);
  std::string info = phy.frame.substr(phy.frame.find(':') + 1);
  BOOST_REQUIRE_GE(info.size(), 9);

  // longitude degrees, the offset and direction are in the destination field
  int deg = (uint8_t)info[1] - 28;
  if(dest[4] >= 'P') { deg += 100; }
  if((deg >= 180) && (deg <= 189)) {
    deg -= 80;
  } else if((deg >= 190) && (deg <= 199)) {
    deg -= 190;
  }
  *lonDeg = (dest[5] >= 'P') ? -deg : deg;

  // speed and course
  int sp = (uint8_t)info[4] - 28;
  int dc = (uint8_t)info[5] - 28;
  int se = (uint8_t)info[6] - 28;
  *spd = sp*10 + dc/10;
  if(*spd >= 800) { *spd -= 800; }
  *course = (dc % 10)*100 + se;
  if(*course >= 400) { *course -= 400; }
}

BOOST_AUTO_TEST_SUITE(suite_APRS)

BOOST_AUTO_TEST_CASE(APRS_MicE_Longitude) {
  BOOST_TEST_MESSAGE("--- Test APRS Mic-E longitude encoding ---");

  // use the middle of each degree to stay clear of float rounding
  for(int deg = 0; deg < 180; deg++) {
    int lonDeg, spd, course;
    micERoundTrip((float)deg + 0.5f, 0, 0, &lonDeg, &spd, &course);
    BOOST_CHECK_EQUAL(lonDeg, deg);
    micERoundTrip(-((float)deg + 0.5f), 0, 0, &lonDeg, &spd, &course);
    BOOST_CHECK_EQUAL(lonDeg, -deg);
  }
}

BOOST_AUTO_TEST_CASE(APRS_MicE_SpeedCourse) {
  BOOST_TEST_MESSAGE("--- Test APRS Mic-E speed and course encoding ---");

  for(int speed = 0; speed < 800; speed++) {
    int lonDeg, spd, course;
    int heading = speed % 361;
    micERoundTrip(15.5f, heading, speed, &lonDeg, &spd, &course);
    BOOST_CHECK_EQUAL(spd, speed);
    BOOST_CHECK_EQUAL(course, heading);
  }
}

BOOST_AUTO_TEST_SUITE_END()
