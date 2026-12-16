# ApiHTTP — turn the camera board into a Wi-Fi camera

This page takes you from a board in a box to a photo in your browser. You need
no wiring, no phone app, and no account: the board joins your Wi-Fi and serves a
web page you open like any other site.

Everything on this page runs from a terminal. Copy each command exactly.

## What you need

| Item | Why |
|---|---|
| nulllaborg ESP32-S3-CAM board | The board this app is written for. The camera is built in. |
| USB-C **data** cable | A charge-only cable gives no serial port, so you cannot flash the board. |
| A 2.4 GHz Wi-Fi network | The ESP32-S3 radio has no 5 GHz support. |
| A computer with a terminal | macOS, Linux and Windows all work. |

## Words you will meet

| Word | What it means here |
|---|---|
| **firmware** | The program that runs on the board itself, not on your computer. |
| **flash** (or **upload**) | Copy firmware from your computer into the board's memory. |
| **ESP32** | The small computer on the board. It has Wi-Fi, Bluetooth, memory and pins. |
| **serial console** | A text window that shows what the board prints while it runs. |
| **PlatformIO** (`pio`) | The tool that compiles the firmware and flashes the board. |
| **Wi-Fi station** | The board acting as a normal Wi-Fi client, joined to your network. |
| **access point** | The board acting as a Wi-Fi network of its own. You join it to configure the camera. |

## Steps

Follow them in order. Each step says what success looks like.

### 1. Install the build tool

```bash
brew install platformio
```

Success: `pio --version` prints `6.2.0` or newer. Every app pins the same
pioarduino platform, `55.03.313`, which accepts the Python 3.14/3.15 that
Homebrew's PlatformIO runs on.

### 2. Plug in the board

Connect the board with the USB-C data cable, then look for a new serial device:

```bash
ls /dev/cu.usbmodem*        # macOS
ls /dev/ttyUSB* /dev/ttyACM*  # Linux
```

On Windows, open Device Manager and look for a COM port.

Success: one device appears, for example `/dev/cu.usbmodem101`. No device means a
charge-only cable or a missing USB driver.

### 3. Go to the app folder

```bash
cd firmware/apps/ApiHTTP
```

Success: `pwd` ends in `firmware/apps/ApiHTTP`.

### 4. Build

```bash
pio run
```

Success: the last line starts with `[SUCCESS]`. The build takes a minute the
first time because PlatformIO downloads the ESP32 toolchain.

### 5. Flash the board

```bash
pio run --target upload
```

Success: `Hash of data verified.` and then `Hard resetting via RTS pin...`.

### 6. Watch what the board prints

```bash
pio run --target upload --target monitor
```

The console speed is `monitor_speed` in `platformio.ini` (`921600`). Leave the
window open; the next steps use it.

Success: the board prints `Wi-Fi connected: <address>` and then `ApiHTTP ready`.

### 7. Put the camera on your Wi-Fi (first boot only)

On the first boot the board has no Wi-Fi password, so it starts a small network
of its own.

1. On your computer or phone, open the Wi-Fi list and pick `CAM-xxxxxx-Setup`.
   `xxxxxx` comes from the board's MAC address, so two boards never clash; the
   serial log prints the exact name, for example `CAM-4015F0-Setup`.
2. That first-boot network is **open**, so there is no password.
3. A setup page opens by itself. If it does not, open `http://192.168.4.1`.
4. Pick your home network, type its password, and save.

Success: the serial log prints `Wi-Fi connected: <address>` with your network's
address, then `ApiHTTP ready`.

After setup the board keeps a rescue network with the same name. It is now
protected by WPA2, with the password `cam-xxxxxx` — the camera name in lower
case. The serial log prints it at boot:

```
setup:     http://192.168.4.1/  (network CAM-4015F0-Setup, password cam-4015f0)
```

### 8. Open the dashboard

In a browser, open `http://<address>/`, using the address from step 6.

Success: a page with the camera name and a photo that refreshes every two
seconds.

## Finding the camera later

The address comes from your router. It hands out addresses with DHCP (Dynamic
Host Configuration Protocol) and can give the camera a different one after a
reboot. Three places show the current address:

| Where | What you see |
|---|---|
| The serial log at boot | `Wi-Fi connected: 192.168.1.140` |
| The router's list of connected devices | an entry named `cam-xxxxxx` |
| The setup network | join `CAM-xxxxxx-Setup` and open `http://192.168.4.1/info` |

`192.168.4.1` is fixed (`WifiStation::SETUP_AP_IP`), so that route works at any
site, even when the camera's normal address is unknown.

## If it did not work

| Symptom | Cause and fix |
|---|---|
| `pio: command not found` | Step 1 did not finish, or the terminal was open before it. Open a new terminal. |
| No file in `/dev/cu.usbmodem*` | Charge-only cable, or another program owns the port. Try a different cable. |
| `Could not open /dev/cu.usbmodem…: Resource temporarily unavailable` | A serial monitor is already using the port. Close it and upload again. |
| `ModuleNotFoundError: No module named 'yaml'` | PlatformIO was installed without `--with pyyaml`. Rerun step 1. |
| `ModuleNotFoundError: No module named 'intelhex'` | PlatformIO was installed without `--with intelhex`. Rerun step 1. |
| `WARNING: camera init failed` on the serial console | The camera ribbon cable is loose. Reseat it and power-cycle. |
| The browser shows nothing | The board is still booting, or the address is wrong. Wait for `ApiHTTP ready` and check the address again. |
| The Wi-Fi password dialog repeats | Your computer saved an old version of that network. Choose "Forget This Network", then join again. |
| `CAM-xxxxxx-Setup` is not in the Wi-Fi list | Bring the computer closer, or forget a saved copy of the network first. |
| The camera disappears after a while | The router gave it a new address, or the signal is weak. Use the setup network to read the current address. |

## What to read next

| Document | Contents |
|---|---|
| [`ApiHTTP/README.md`](ApiHTTP/README.md) | The same setup, with more detail and troubleshooting |
| [`ApiHTTP/API.md`](ApiHTTP/API.md) | Every endpoint, field and error code |
| [`ApiHTTP/DESIGN.md`](ApiHTTP/DESIGN.md) | How the firmware is built inside |
| [`ApiHTTP/test/README.md`](ApiHTTP/test/README.md) | Scripts that check a running camera |

`/info` is the quickest way to see what the board thinks its state is:

```bash
curl http://<address>/info
```
