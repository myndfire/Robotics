# StatusDashboardDemo

Demo app for the **StatusDashboard** service: a 128×64 OLED that scrolls
uptime, free heap, PSRAM, Wi-Fi RSSI and the SDK version, updated by four
FreeRTOS tasks.

The service and its task layout are documented in
[`StatusDashboard`](../../services/StatusDashboard/README.md). This page covers
only building and wiring this app.

## Wiring

| Signal | ESP32-S3 DevKitC-1 |
|---|---|
| OLED SDA | GPIO 41 |
| OLED SCL | GPIO 42 |
| OLED VCC | 3.3 V |
| GND | GND |

Pins come from the constructor in `src/main.cpp`: `StatusDashboard dashboard(41, 42)`.
The full pin map is in [HARDWARE.md](../../device_drivers/HARDWARE.md).

## Build and run

Install PlatformIO once:

```bash
brew install platformio
```

```bash
cd firmware/apps/StatusDashboardDemo
pio run
pio run --target upload --target monitor
```

Monitor baud rate is `921600` (`monitor_speed` in `platformio.ini`).

Expected output:

```text
StatusDashboard service demo — 4 tasks, 3 scrolling lines
  Line 0: u8g2_font_5x8_tf, lines 1-3: default u8g2_font_5x7_tf
```

## Troubleshooting

| Symptom | Check |
|---|---|
| OLED stays dark | SDA on GPIO 41, SCL on GPIO 42, 3.3 V, common ground |
| RSSI shows nothing useful | The board joins no network; that line is empty without Wi-Fi |
