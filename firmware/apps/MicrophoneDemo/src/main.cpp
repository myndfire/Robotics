/*
 * MicrophoneDemo — INMP441 I2S microphone level monitor
 *
 * Wiring:
 *   INMP441 VDD          -> 3.3 V
 *   INMP441 GND          -> GND
 *   INMP441 L/R          -> GND (left channel)
 *   INMP441 SCK / BCLK   -> GPIO 14
 *   INMP441 WS / LRCLK   -> GPIO 41
 *   INMP441 SD / DOUT    -> GPIO 42
 *
 * Prints peak, RMS, and dBFS over USB serial at ~10 Hz.
 */

#include <Arduino.h>
#include <MicrophoneController.h>
#include <math.h>

namespace {

constexpr uint32_t SAMPLE_RATE = 16000;
constexpr size_t   BLOCK_SAMPLES = SAMPLE_RATE / 10;  // 100 ms

MicrophoneController mic;
int16_t samples[BLOCK_SAMPLES];

}  // namespace

void setup() {
    Serial.begin(921600);
    delay(500);

    Serial.println();
    Serial.println("MicrophoneDemo — INMP441 on I2S");
    Serial.println("  BCLK=GPIO14  WS=GPIO41  DIN=GPIO42  L/R=GND");
    Serial.printf("  %lu Hz, mono, 16-bit PCM\n", (unsigned long)SAMPLE_RATE);

    if (!mic.begin(SAMPLE_RATE)) {
        Serial.println("Microphone init failed. Check wiring and power.");
    }
}

void loop() {
    if (!mic.isInitialized()) {
        delay(1000);
        return;
    }

    const size_t count = mic.read(samples, BLOCK_SAMPLES, 1000);
    if (count == 0) {
        Serial.println("No samples received (timeout)");
        return;
    }

    int32_t peak = 0;
    int64_t sumSquares = 0;
    for (size_t i = 0; i < count; i++) {
        const int32_t value = samples[i];
        const int32_t magnitude = value < 0 ? -value : value;
        if (magnitude > peak) peak = magnitude;
        sumSquares += static_cast<int64_t>(value) * value;
    }

    const double rms = sqrt(static_cast<double>(sumSquares) / count);
    const double dbfs = rms > 0.0 ? 20.0 * log10(rms / 32768.0) : -120.0;

    Serial.printf("samples=%u peak=%ld rms=%.1f dBFS=%.1f\n",
                  (unsigned)count, (long)peak, rms, dbfs);
}
