/*
 * MicrophoneController.h — INMP441 I2S microphone driver
 *
 * Single-responsibility wrapper around the ESP-IDF legacy I2S RX driver.
 * Owns one I2S port configured as a master receiver and converts the
 * INMP441's 24-bit, left-justified samples into signed 16-bit PCM.
 *
 * ==================== INMP441 Wiring ====================
 *
 *   INMP441        ESP32-S3
 *   ───────        ────────
 *   VDD            3.3 V          (do NOT use 5 V)
 *   GND            GND
 *   L/R            GND            (left channel; VDD selects right)
 *   SCK / BCLK     GPIO 14        (default)
 *   WS / LRCLK     GPIO 41        (default)
 *   SD / DOUT      GPIO 42        (default)
 *
 * GPIO 41 and 42 double as JTAG pins.  They work as normal I2S pins at
 * runtime, but do not use JTAG debugging while the microphone is wired.
 *
 * ==================== Data Format ====================
 *
 * The INMP441 emits 24-bit two's-complement samples in 32-bit slots,
 * left-justified (the low 8 bits are zero).  read() shifts each raw
 * 32-bit word right by 16, returning the upper 16 bits as int16_t PCM,
 * then applies a 100 Hz high-pass filter to remove DC and rumble.
 *
 * Default capture format:
 *   - 16 kHz sample rate
 *   - mono (left channel)
 *   - signed 16-bit PCM
 *
 * ==================== Usage Example ====================
 *
 *   #include <MicrophoneController.h>
 *
 *   MicrophoneController mic;
 *
 *   void setup() {
 *       Serial.begin(921600);
 *       if (!mic.begin()) {
 *           Serial.println("Microphone init failed");
 *       }
 *   }
 *
 *   void loop() {
 *       int16_t samples[320];              // 20 ms at 16 kHz
 *       size_t count = mic.read(samples, 320, 100);
 *       if (count > 0) {
 *           int16_t peak = 0;
 *           for (size_t i = 0; i < count; i++) {
 *               int16_t a = samples[i] < 0 ? -samples[i] : samples[i];
 *               if (a > peak) peak = a;
 *           }
 *           Serial.printf("peak=%d samples=%u\n", peak, (unsigned)count);
 *       }
 *   }
 *
 * ==================== Resource Notes ====================
 *
 * The driver uses I2S_NUM_0 by default.  Pass a different port to the
 * constructor if another peripheral already owns I2S_NUM_0.  Only one
 * instance may own a given port at a time; begin() fails if the port is
 * already installed.
 *
 * DMA is configured with 8 buffers of 128 frames each (~64 ms of audio
 * at 16 kHz).  read() may return fewer samples than requested if the
 * timeout expires; callers should handle partial reads.
 */

#pragma once

#include <Arduino.h>
#include <driver/i2s.h>

class MicrophoneController {
public:
    enum Channel : uint8_t {
        LEFT  = 0,
        RIGHT = 1,
    };

    static constexpr uint32_t DEFAULT_SAMPLE_RATE = 16000;
    static constexpr uint8_t  DEFAULT_BCLK_PIN    = 14;
    static constexpr uint8_t  DEFAULT_WS_PIN      = 41;
    static constexpr uint8_t  DEFAULT_DATA_PIN    = 42;
    static constexpr float    HIGH_PASS_HZ        = 100.0f;

    static constexpr uint8_t  DMA_BUFFER_COUNT    = 8;
    static constexpr uint16_t DMA_BUFFER_LEN      = 128;
    static constexpr size_t   READ_CHUNK_FRAMES   = 256;

    /*
     * Constructor.
     *
     * bclkPin  — I2S bit clock output (SCK on the INMP441).
     * wsPin    — I2S word-select output (WS on the INMP441).
     * dataPin  — I2S data input (SD on the INMP441).
     * port     — ESP-IDF I2S port; I2S_NUM_0 by default.
     * channel  — left or right slot; must match the module's L/R wiring.
     */
    MicrophoneController(uint8_t bclkPin = DEFAULT_BCLK_PIN,
                         uint8_t wsPin = DEFAULT_WS_PIN,
                         uint8_t dataPin = DEFAULT_DATA_PIN,
                         i2s_port_t port = I2S_NUM_0,
                         Channel channel = LEFT);

    /*
     * Install and start the I2S receiver.
     *
     * sampleRate — capture rate in Hz.  Defaults to 16 kHz.
     *
     * Returns true on success.  Calling begin() while already initialized
     * is a no-op that returns true.
     */
    bool begin(uint32_t sampleRate = DEFAULT_SAMPLE_RATE);

    /*
     * Change the capture sample rate.
     *
     * If the receiver is running, the driver is uninstalled and reinstalled
     * with the new rate. This avoids the ESP-IDF mono channel-mask issue in
     * i2s_set_sample_rates(). If not initialized, the rate is stored for the
     * next begin(). Returns true on success.
     */
    bool setSampleRate(uint32_t sampleRate);

    /*
     * Stop and uninstall the I2S receiver.  Safe to call when not
     * initialized.  All buffered audio is discarded.
     */
    void end();

    /*
     * Read mono PCM samples.
     *
     * out       — destination buffer for signed 16-bit samples.
     * samples   — maximum number of samples to write.
     * timeoutMs — overall timeout in milliseconds (0 = non-blocking).
     *
     * Returns the number of samples written.  The value may be smaller
     * than requested when the timeout expires.
     */
    size_t read(int16_t* out, size_t samples, uint32_t timeoutMs = 100);

    /*
     * Discard audio currently buffered in DMA memory.
     */
    void flush();

    bool     isInitialized() const { return _initialized; }
    uint32_t getSampleRate() const { return _sampleRate; }
    uint8_t  getBclkPin()    const { return _bclkPin; }
    uint8_t  getWsPin()      const { return _wsPin; }
    uint8_t  getDataPin()    const { return _dataPin; }
    Channel  getChannel()    const { return _channel; }
    i2s_port_t getPort()     const { return _port; }

private:
    uint8_t     _bclkPin;
    uint8_t     _wsPin;
    uint8_t     _dataPin;
    i2s_port_t  _port;
    Channel     _channel;
    uint32_t    _sampleRate;
    bool        _initialized;
    float       _hpAlpha;
    float       _hpPrevInput;
    float       _hpPrevOutput;
    int32_t     _raw[READ_CHUNK_FRAMES];
};
