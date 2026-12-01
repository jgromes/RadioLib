#if !defined(_RADIOLIB_AX25_RECEIVER_H)
#define _RADIOLIB_AX25_RECEIVER_H

#include "../../TypeDef.h"

#if !RADIOLIB_EXCLUDE_AX25 && !RADIOLIB_EXCLUDE_DIRECT_RECEIVE

#include "../PhysicalLayer/PhysicalLayer.h"
#include "AX25.h"

/*!
  \brief Default rate at which the demodulated FSK output pin is sampled, in samples per second.
  Must be an integer multiple of the AFSK baud rate (1200 Bd). The default 26400 gives 22 samples per symbol,
  and an integer number of samples per period of both the mark (22) and space (12) tones. Because the samples
  are 1-bit, the noise is not filtered before sampling, so the higher the sample rate, the better the sensitivity.
  13200 still works, but loses about 2 dB in noise and is much less tolerant of frequency offset; 9600 is not recommended.
*/
#if !defined(RADIOLIB_AX25_RX_SAMPLE_RATE)
  #define RADIOLIB_AX25_RX_SAMPLE_RATE                          (26400)
#endif

/*!
  \brief Size of the sample buffer that is filled from the interrupt, in bytes (8 samples per byte).
  256 bytes at 26400 samples per second means loop() has about 75 ms to call update().
  Must be a power of 2, at most 256.
*/
#if !defined(RADIOLIB_AX25_RX_SAMPLE_BUFF_SIZE)
  #define RADIOLIB_AX25_RX_SAMPLE_BUFF_SIZE                     (256)
#endif

/*!
  \brief Typical peak deviation of 1200 Bd AFSK packet transmissions in Hz, used to estimate frequency offset.
*/
#define RADIOLIB_AX25_RX_NOMINAL_DEVIATION                      (3000)

/*!
  \brief Maximum supported raw AX.25 frame length (10 addresses, control, PID, 256 bytes info, FCS).
*/
#define RADIOLIB_AX25_RX_MAX_FRAME_LEN                          (7*10 + 1 + 1 + 256 + 2)

/*!
  \brief Minimum raw AX.25 frame length (2 addresses, control, FCS).
*/
#define RADIOLIB_AX25_RX_MIN_FRAME_LEN                          (7*2 + 1 + 2)

/*!
  \brief Maximum number of samples per symbol supported by the demodulator.
*/
#define RADIOLIB_AX25_RX_MAX_SAMPLES_PER_SYMBOL                 (32)

/*!
  \class AFSKDemodulator
  \brief Demodulator for Bell 202 AFSK audio that has been hard-limited to 1 bit by the radio's FSK demodulator.

  When an FSK transceiver (SX127x, RF69, CC1101, ...) receives a narrowband FM signal
  in continuous/direct mode, its data output pin reports whether the instantaneous RF frequency
  is above or below the carrier. For an AFSK-modulated FM signal, that pin therefore carries a square-wave
  copy of the audio tones (1200 Hz mark, 2200 Hz space). This class takes periodic samples of that pin
  and recovers the 1200 Bd tone sequence using a pair of non-coherent single-symbol correlators
  and a digital PLL for clock recovery.

  The class is platform-independent and can be fed from any source of 1-bit samples.
*/
class AFSKDemodulator {
  public:
    /*!
      \brief Default constructor.
    */
    AFSKDemodulator();

    /*!
      \brief Initialization method.
      \param sampleRate Rate at which samples will be provided, in samples per second.
      \param mark Mark tone frequency in Hz.
      \param space Space tone frequency in Hz.
      \param baud Symbol rate in baud.
      \returns \ref status_codes
    */
    int16_t begin(uint32_t sampleRate, uint16_t mark = 1200, uint16_t space = 2200, uint16_t baud = 1200);

    /*!
      \brief Reset internal state, without changing configuration.
    */
    void reset();

    /*!
      \brief Process one 1-bit sample.
      \param sample The sample, 0 or 1.
      \returns -1 if no symbol was completed, otherwise the detected tone (1 for mark, 0 for space).
    */
    int8_t process(uint8_t sample);

    /*!
      \brief Reset the duty cycle statistics, see getDutyCycle().
    */
    void resetDutyCycle();

    /*!
      \brief Get the fraction of samples that were 1 since the last call to resetDutyCycle().
      For an FM signal centered in the radio's passband this is 50 %, any frequency offset
      moves the zero crossings of the discriminator and changes the duty cycle.
      \returns Duty cycle in units of 0.1 %, 0 to 1000 (500 when no samples were processed yet).
    */
    uint16_t getDutyCycle() const;

#if !RADIOLIB_GODMODE
  private:
#endif
    // phase accumulators of the mark and space reference oscillators, and their per-sample steps
    uint32_t markPhase = 0;
    uint32_t markStep = 0;
    uint32_t spacePhase = 0;
    uint32_t spaceStep = 0;

    // sliding correlators: each sample's contribution is kept, so that exactly the same value
    // can be subtracted when the sample leaves the window - the sums never drift
    int16_t contrib[RADIOLIB_AX25_RX_MAX_SAMPLES_PER_SYMBOL][4];
    int32_t corr[4];
    uint8_t windowLen = 0;
    uint8_t windowPos = 0;

    // running mean of the input, Q12, and its time constant (as a shift)
    int32_t dcMean = 0;
    uint8_t dcShift = 0;

    // duty cycle statistics
    uint32_t dutyOnes = 0;
    uint32_t dutyTotal = 0;

    // clock recovery
    uint32_t pllPhase = 0;
    uint32_t pllStep = 0;
    uint8_t lastTone = 0;
};

/*!
  \class AX25Receiver
  \brief Receiver for AX.25 frames sent using Bell 202 AFSK over narrowband FM, e.g. 1200 Bd APRS.

  Uses an FSK transceiver in direct mode as an FM discriminator: the radio's data clock interrupt
  is used to sample its data output pin at RADIOLIB_AX25_RX_SAMPLE_RATE, those samples are queued
  from the interrupt and demodulated, deframed (NRZI, HDLC, bit unstuffing) and checked (FCS)
  when update() is called from the main loop.

  Only one AX25Receiver instance can be listening at any given time.
*/
class AX25Receiver {
  public:
    /*!
      \brief Default constructor.
      \param phy Pointer to the wireless module providing PhysicalLayer communication.
    */
    explicit AX25Receiver(PhysicalLayer* phy);

    /*!
      \brief Configure the radio and start sampling its direct mode output.
      The radio has to be configured in FSK mode, at the correct frequency and with a suitable
      receiver bandwidth before calling this method. This method will change the bit rate
      to match the sample rate, which is what drives the data clock used for sampling.
      \param pin MCU pin connected to the radio's direct mode data output (e.g. DIO2 on SX127x).
      \param sampleRate Sample rate in samples per second, must be an integer multiple of 1200.
      Defaults to RADIOLIB_AX25_RX_SAMPLE_RATE.
      \returns \ref status_codes
    */
    int16_t begin(uint32_t pin, uint32_t sampleRate = RADIOLIB_AX25_RX_SAMPLE_RATE);

    /*!
      \brief Stop sampling and put the radio to standby.
      \returns \ref status_codes
    */
    int16_t standby();

    /*!
      \brief Process all queued samples. Must be called regularly from the main loop,
      at least every (RADIOLIB_AX25_RX_SAMPLE_BUFF_SIZE * 8 / sample rate) seconds.
      \returns Number of complete, valid frames waiting to be read (0 or 1).
    */
    size_t update();

    /*!
      \brief Check whether a frame is waiting to be read. Also calls update().
      \returns Number of complete, valid frames waiting to be read (0 or 1).
    */
    size_t available();

    /*!
      \brief Read the waiting frame as raw bytes (address, control, PID and info fields, without FCS).
      \param data Buffer to write the frame to.
      \param len Pointer to the buffer size; will be overwritten with the actual frame length.
      \returns \ref status_codes
    */
    int16_t readRaw(uint8_t* data, size_t* len);

    /*!
      \brief Read the waiting frame and decode it.
      \param frame Frame to write the result into. Any previous content will be replaced.
      \returns \ref status_codes
    */
    int16_t readFrame(AX25Frame* frame);

    /*!
      \brief Decode a raw AX.25 frame (as returned by readRaw).
      \param data Raw frame bytes, without FCS.
      \param len Number of bytes.
      \param frame Frame to write the result into. Any previous content will be replaced.
      \returns \ref status_codes
    */
    static int16_t decodeFrame(const uint8_t* data, size_t len, AX25Frame* frame);

    /*!
      \brief Get the estimated frequency offset of the last valid frame.
      The estimate is derived from the duty cycle of the discriminator output and assumes the
      transmitter uses the usual 3 kHz deviation, so it is approximate. It is however good enough
      to calibrate the crystal error of the receiving board: a positive value means the transmitter
      is above the frequency the radio is tuned to, so the radio should be retuned up by this amount.
      Reception becomes unreliable once the offset approaches the transmitter's deviation (~2 kHz),
      at 144 MHz that is just 14 ppm.
      \returns Estimated offset in Hz.
    */
    int32_t getFrequencyOffset() const;

    /*!
      \brief Feed a single 1-bit sample. This is what the interrupt-driven path uses internally,
      it can also be called directly when the samples come from a different source (timer interrupt,
      a recording etc.). Do not mix with begin() and update().
      \param sample The sample, 0 or 1.
    */
    void processSample(uint8_t sample);

    /*!
      \brief Number of frames that were discarded because of FCS mismatch. Useful for tuning.
    */
    uint32_t crcErrors = 0;

    /*!
      \brief Number of valid frames that were dropped because the previous one was not read yet.
    */
    uint32_t framesDropped = 0;

    /*!
      \brief Number of sample buffer bytes lost because update() was not called often enough.
    */
    uint32_t samplesOverflowed = 0;

#if !RADIOLIB_GODMODE
  private:
#endif
    PhysicalLayer* phyLayer;
    RadioLibHal* hal = NULL;
    AFSKDemodulator demod;
    uint32_t sampleRate = RADIOLIB_AX25_RX_SAMPLE_RATE;

    // sample queue written by the interrupt
    volatile uint8_t sampleBuff[RADIOLIB_AX25_RX_SAMPLE_BUFF_SIZE];
    volatile uint8_t sampleHead = 0;
    volatile uint8_t sampleTail = 0;
    volatile uint8_t sampleAcc = 0;
    volatile uint8_t sampleAccLen = 0;
    volatile uint8_t sampleOverflow = 0;
    uint32_t dataPin = RADIOLIB_NC;

    // NRZI and HDLC state
    uint8_t lastTone = 0;
    uint16_t hdlcBits = 0;
    uint16_t hdlcByte = 0;
    bool hdlcInFrame = false;
    uint8_t frameBuff[RADIOLIB_AX25_RX_MAX_FRAME_LEN];
    size_t frameLen = 0;

    // completed frame
    uint8_t readyBuff[RADIOLIB_AX25_RX_MAX_FRAME_LEN];
    size_t readyLen = 0;
    bool readyAvailable = false;
    // duty cycles in units of 0.1 %
    uint16_t readyDutyCycle = 500;
    uint16_t lastDutyCycle = 500;

    void processBit(uint8_t bit);
    void finishFrame();
    static uint16_t fcs(const uint8_t* data, size_t len);
    static void decodeAddress(const uint8_t* addr, char* callsign, uint8_t* ssid);

    friend void AX25ReceiverReadSample(void);
};

#endif

#endif
