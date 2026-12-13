# MoistureMonitorDemo

Demo app for the **MoistureMonitor** service: reads an LM393 soil moisture
sensor and shows DRY / WET / OK on a 128×64 I2C OLED, with the raw and
percentage values on the three scrolling text lines.

The service, its calibration keys and its task layout are documented in
[`MoistureMonitor`](../../services/MoistureMonitor/README.md). This page covers
only building and wiring this app.

## Wiring

| Signal | ESP32-S3 DevKitC-1 |
|---|---|
| Sensor AO (analog out) | GPIO 1 |
| OLED SDA | GPIO 41 |
| OLED SCL | GPIO 42 |
| Sensor VCC / OLED VCC | 3.3 V |
| GND | GND |

Pins come from the constructor in `src/main.cpp`:
`MoistureMonitor monitor(1, 41, 42)`. The full pin map is in
[HARDWARE.md](../../device_drivers/HARDWARE.md).

## Build and run

Install PlatformIO once:

```bash
brew install platformio
```

```bash
cd firmware/apps/MoistureMonitorDemo
pio run
pio run --target upload --target monitor
```

Monitor baud rate is `921600` (`monitor_speed` in `platformio.ini`).

Expected output:

```text
MoistureMonitor service demo
  Line 0: u8g2_font_5x8_tf, lines 1-3: default u8g2_font_5x7_tf
Sensor AO: GPIO1 | OLED: SDA=41 SCL=42
```

The OLED shows the status on the top line and the values below it. Calibration
is stored in the NVS namespace `"moisture"` and survives a power cycle.

## Troubleshooting

| Symptom | Check |
|---|---|
| OLED stays dark | SDA on GPIO 41, SCL on GPIO 42, 3.3 V, common ground |
| Always DRY or always WET | Sensor AO on GPIO 1; run the two-point calibration over serial |
| Values never change | Probe in soil, not in air; check the sensor's 3.3 V supply |
