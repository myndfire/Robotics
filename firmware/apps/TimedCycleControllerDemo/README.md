# TimedCycleControllerDemo

Demo app for the **TimedCycleController** service: drives a relay on a repeating
ON/OFF cycle, shows the phase and remaining time on a 128×64 OLED, and takes
`on=N`, `off=N` and `s` commands over serial.

The service, its NVS keys and its task layout are documented in
[`TimedCycleController`](../../services/TimedCycleController/README.md). This
page covers only building and wiring this app.

## Wiring

| Signal | ESP32-S3 DevKitC-1 |
|---|---|
| Relay IN | GPIO 4 |
| OLED SDA | GPIO 41 |
| OLED SCL | GPIO 42 |
| OLED VCC | 3.3 V |
| GND | GND |

Pins come from the constructor in `src/main.cpp`:
`TimedCycleController controller(4, 41, 42)`. The full pin map is in
[HARDWARE.md](../../device_drivers/HARDWARE.md).

Power the relay coil from its own 5 V supply if it draws more than the board can
provide, and keep the relay's switching side away from the OLED wiring.

## Build and run

Install PlatformIO once:

```bash
brew install platformio
```

```bash
cd firmware/apps/TimedCycleControllerDemo
pio run
pio run --target upload --target monitor
```

Monitor baud rate is `921600` (`monitor_speed` in `platformio.ini`).

Expected output:

```text
TimedCycleController service demo
  Line 0: u8g2_font_5x8_tf, lines 1-3: default u8g2_font_5x7_tf
Relay: GPIO4 | OLED: SDA=41 SCL=42
Cycle: ON=10s OFF=20s
Commands: on=N  off=N  s (status)
```

The durations shown at boot come from NVS (`"timedcycle"` namespace); the
first run uses the service defaults.

## Troubleshooting

| Symptom | Check |
|---|---|
| Relay never clicks | Relay IN on GPIO 4, coil supply, common ground |
| OLED stays dark | SDA on GPIO 41, SCL on GPIO 42, 3.3 V |
| Durations reset | NVS unavailable; the serial log names the failed write |
