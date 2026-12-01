#include "MockPhysicalLayer.hpp"

extern "C" int FuzzAX25Receiver(const uint8_t* data, size_t size) {
  FuzzHal hal;
  FuzzPhysicalLayer phy;
  Module mod(&hal, 1, 2, 3, 4);
  phy.mod = &mod;

  AX25Receiver rx(&phy);
  rx.begin(5);

  // 1) the fuzzer data as a raw frame
  AX25Frame frame("", 0, "", 0, 0);
  AX25Receiver::decodeFrame(data, size, &frame);

  // 2) as bits after NRZI decoding, straight into the HDLC deframer; append the FCS so that
  // some of the inputs make it past the CRC check and into the frame decoder
  uint8_t buff[RADIOLIB_AX25_RX_MAX_FRAME_LEN + 16];
  size_t len = size < sizeof(buff) - 2 ? size : sizeof(buff) - 2;
  memcpy(buff, data, len);
  uint16_t fcs = AX25Receiver::fcs(buff, len);
  buff[len++] = fcs & 0xFF;
  buff[len++] = fcs >> 8;
  for(int i = 0; i < 8; i++) { rx.processBit((RADIOLIB_AX25_FLAG >> i) & 1); }
  uint8_t ones = 0;
  for(size_t i = 0; i < len; i++) {
    for(int j = 0; j < 8; j++) {
      uint8_t bit = (buff[i] >> j) & 1;
      rx.processBit(bit);
      ones = bit ? ones + 1 : 0;
      if(ones == 5) { rx.processBit(0); ones = 0; }
    }
  }
  for(int i = 0; i < 8; i++) { rx.processBit((RADIOLIB_AX25_FLAG >> i) & 1); }
  if(rx.available()) { rx.readFrame(&frame); }

  // 3) as 1-bit samples into the demodulator
  for(size_t i = 0; i < size; i++) {
    for(int j = 0; j < 8; j++) {
      rx.processSample((data[i] >> j) & 1);
    }
  }
  if(rx.available()) { rx.readFrame(&frame); }

  return(0);
}
