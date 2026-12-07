/*
 * SpeakerDemo — MAX98357A I2S amplifier tone test
 *
 * Wiring:
 *   MAX98357A VIN   -> 3.3 V
 *   MAX98357A GND   -> GND
 *   MAX98357A BCLK  -> GPIO 47
 *   MAX98357A LRC   -> GPIO 48
 *   MAX98357A DIN   -> GPIO 1
 *   MAX98357A SD    -> 3.3 V
 *   MAX98357A GAIN  -> GND
 *   Speaker         -> + / - (4–8 Ω, BTL output)
 */

#include <Arduino.h>
#include <SpeakerController.h>

namespace {
constexpr uint32_t SAMPLE_RATE = 16000;
SpeakerController speaker;
}

void setup() {
    Serial.begin(921600);
    delay(500);

    Serial.println();
    Serial.println("SpeakerDemo — MAX98357A on I2S");
    Serial.println("  BCLK=GPIO47  LRC=GPIO48  DIN=GPIO1");
    Serial.println("  SD=3.3V  GAIN=GND  VIN=3.3V");

    if (!speaker.begin(SAMPLE_RATE)) {
        Serial.println("Speaker init failed. Check wiring and power.");
        return;
    }
    speaker.setVolume(70);
}

void loop() {
    if (!speaker.isInitialized()) {
        delay(1000);
        return;
    }

    Serial.println("Playing 440 Hz");
    speaker.playTone(440, 500);
    delay(200);

    Serial.println("Playing 660 Hz");
    speaker.playTone(660, 500);
    delay(200);

    Serial.println("Playing 880 Hz");
    speaker.playTone(880, 500);
    delay(200);

    Serial.println("Sweep 200–2000 Hz");
    for (uint16_t f = 200; f <= 2000; f += 100) {
        speaker.playTone(f, 80);
    }

    Serial.println("Done. Repeating in 3 s.");
    delay(3000);
}
