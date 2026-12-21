# ApiHTTP — a Wi-Fi camera

This app turns the nulllaborg ESP32-S3-CAM into a camera you reach over Wi-Fi.
You flash it once, type your Wi-Fi password into a setup page, and the board
then serves photos over HTTP to any browser, `curl`, or script on your network.

In about ten minutes you will have:

- a photo that refreshes in your browser,
- a JPEG file saved to your computer,
- a camera you can find again even after its address changes.

This page is the operator guide: build it, set it up, use it. The wire contract
lives in [`API.md`](API.md), and the internal design in [`DESIGN.md`](DESIGN.md).

## What you need

| Item | Why |
|---|---|
| nulllaborg ESP32-S3-CAM | The board this app targets. It has the camera and PSRAM built in. |
| USB-C **data** cable | A charge-only cable gives no serial port, so you cannot flash or watch the log. |
| A 2.4 GHz Wi-Fi network | The ESP32-S3 radio has no 5 GHz support, so a 5 GHz-only network never connects. |
| SSD1306 OLED (optional) | 0.96" 128×64 on SDA 41 / SCL 42, address 0x3C. Shows the camera's IP address. 128×32 also works. |

You also need [PlatformIO](https://platformio.org/), a build tool that compiles
and flashes ESP32 firmware. Install it once:

```bash
brew install platformio
```

Success: `pio --version` prints `6.2.0` or newer. Every app in this repository
pins the same pioarduino platform, `55.03.313`, which accepts the Python
3.14/3.15 that Homebrew's PlatformIO runs on.

Then move into the app folder. Every command on this page runs from there unless
it says otherwise:

```bash
cd firmware/apps/ApiHTTP
```

There is nothing to wire. The camera pins come from
[`firmware/boards/esp32-s3-cam/board.h`](../../boards/esp32-s3-cam/board.h)
(OV2640); `CameraAdapter` configures the camera driver with them. If you want
the full pin map, see that file or
[`device_drivers/HARDWARE.md`](../../device_drivers/HARDWARE.md).

## Step 1 — Build and flash

1. Plug the board into USB-C.
   Success: a serial port appears. On macOS, `ls /dev/cu.usb*` lists it.

2. Build the firmware:
   ```bash
   pio run
   ```
   Success: the last line says `[SUCCESS]`. The first build downloads the ESP32
   toolchain and the Wi-Fi setup library, so give it a few minutes.

3. Flash the board and open the serial log in one command:
   ```bash
   pio run --target upload --target monitor
   ```
   Success: the log shows `ApiHTTP booting as CAM-xxxxxx`, then
   `ApiHTTP ready`.

The serial log runs at 921600 baud, which `platformio.ini` sets for you. Leave
the window open: it prints the camera's address in the next step. Press `Ctrl+C`
to quit.

A monitor opened after the board has already booted stays blank. ApiHTTP only
prints while it starts up, and opening the serial port does not reset the chip.
When that happens, run `./tools/monitor.py` from this directory: it resets the
board over the port and prints the boot log, then exits once the log goes quiet.
It needs no packages, only the Python that macOS or Linux already provide.

## Step 2 — Join your Wi-Fi (first boot only)

The board has no Wi-Fi password yet, so it starts a small Wi-Fi network of its
own. A board that starts its own network to ask for your details is running a
**captive portal**: a web page that exists only until it has what it needs.

1. On a phone or laptop, open the Wi-Fi list and look for a network named
   `CAM-xxxxxx-Setup`.
   `xxxxxx` is the last three bytes of the board's MAC address, so two boards
   never collide. For example: `CAM-4015F0-Setup`.

2. Join it. On this first boot the network is open, so there is no password.

3. A setup page opens by itself on most computers. If it does not, open a
   browser and go to `http://192.168.4.1`.

4. Pick your home network from the list, type its password, and save.
   Success: the serial log prints `Wi-Fi connected: <address>`, and the camera
   starts serving photos at that address.

The setup page has no timeout (`WifiStation::PORTAL_TIMEOUT_S` = 0), because a
board that cannot join the network has nothing else to do. A timeout would turn
one wrong password into a restart loop.

### Three things that surprise people

**Your computer loses internet while it is on the camera's network.** That is
normal: the camera is not a router, so it cannot pass your computer's traffic to
the internet. Rejoin your own network when you are done.

**The setup network comes back after setup, now with a padlock.** The board
keeps it as a rescue route. The first-boot version is open; the permanent one is
protected by WPA2 (the encryption used by most home Wi-Fi) with the password
`cam-xxxxxx`, the camera name in lower case. The serial log prints it at boot:

```
setup:     http://192.168.4.1/  (network CAM-4015F0-Setup, password cam-4015f0)
```

> Trap: a laptop that already saved the open version may refuse to join the
> protected one, or join nothing and show no error. If that happens, choose
> "Forget This Network" for `CAM-xxxxxx-Setup` and join again with the password.

**The dashboard opens by itself now.** Join `CAM-xxxxxx-Setup` with that
password and the operating system shows its usual "Sign in to network" sheet:
tap it and the dashboard loads. That works because the board answers the
system's connectivity check with a redirect (`/generate_204`,
`/hotspot-detect.html`, `connecttest.txt`, `ncsi.txt`, `success.txt` in
[`API.md`](API.md#portal-probes)) and resolves every name to `192.168.4.1`.

If no sheet appears, ignore the "no internet" warning and open
`http://192.168.4.1` yourself. That address is fixed
(`WifiStation::SETUP_AP_IP`), so it works at every site.

### Where the address comes from

The camera now has an address on your network, handed out automatically by your
router. That automatic handout is **DHCP** (Dynamic Host Configuration
Protocol). The router decides the address, so it can change after a reboot, and
at another site it will certainly be different.

The board shows you the address in three places, covered in **Finding the
camera again** below.

## Step 3 — Take your first photo

Replace `<ip>` with the address the board printed on the serial console.

1. Open the dashboard in a browser:
   ```
   http://<ip>/
   ```
   Success: you see the camera name, its IP address, and a photo that refreshes
   every two seconds.

2. Save one photo to your computer:
   ```bash
   curl -o photo.jpg http://<ip>/camera/capture
   ```
   Success: `photo.jpg` opens as an image. A valid JPEG starts with the bytes
   `FF D8` and ends with `FF D9`, so any viewer or script can check it.

**Setup is finished here.** Everything below is optional: it covers how to find
the camera again, the other things it can do, how to rename it, and what to
check when something goes wrong.

## Finding the camera again

An address from the router is temporary. A camera installed at a site you do not
control will get a different address there, and possibly a different one on your
next visit too.

The board shows its address in three places:

| Where to look | What you see |
|---|---|
| The serial log at boot | `Wi-Fi connected: 192.168.1.140` |
| The router's DHCP client list | an entry named `cam-xxxxxx` |
| `http://192.168.4.1/info` on the setup network | the `ip` field |

### Join the camera's own network

The board keeps its setup network running at every site, so this route works
even when the site network hides everything.

1. Join `CAM-xxxxxx-Setup`. It is open with no password before the first setup;
   after that it is protected with the password `cam-xxxxxx`, the camera id in
   lower case. The serial log prints it at boot.
2. A sign-in sheet opens with the dashboard. If it does not, open
   `http://192.168.4.1/info` in a browser.

Success: a JSON reply whose `ip` field is the camera's address on the site
network:

```json
{"id":"CAM-4015F0","ip":"192.168.1.140","ap_ip":"192.168.4.1", ...}
```

`192.168.4.1` is fixed, so it is the same at every site. That is the point: it
is the one address that needs nothing from the local network.

Two costs come with it. You must be within Wi-Fi range of the board, and the
board's own network has no internet, so you cannot look anything up while
joined. The camera also has one radio for both jobs, so photos are slower while
a laptop is connected to it.

### Give the camera a fixed address

If your router allows it, you can remove the guessing entirely. This is a
**DHCP reservation**: a rule that always gives one device the same address.

1. Open the router's admin page and find its DHCP client list.
2. Look for the hostname `cam-xxxxxx`, and reserve that address for it.
3. Reboot the camera: `curl -X POST http://<ip>/reboot`.

Success: the address survives reboots and lease expiry.

This is a router setting, so you must repeat it at each site.

## OLED display (optional)

Wire an SSD1306 OLED to the board and it shows the camera's address, so you do
not need the serial log or the router's client list to find it.

| Panel pin | ESP32-S3 |
|---|---|
| VCC | 3V3 |
| GND | GND |
| SDA | GPIO 41 |
| SCL | GPIO 42 |

The firmware is configured for the common **0.96" 128×64 SSD1306** at address
`0x3C`. The screen always has four lines; this app uses the first two for
Wi-Fi and leaves the other two free for any other writer, including the agent
display tools. Text uses proportional Helvetica in 16 px lines (14 px bold
address, 10 px bold AP), so it does not have the blocky look of the 5×7 demo
fonts:

```
192.168.1.140
AP 192.168.4.1
(line 2 is free)
(line 3 is free)
```

- **At boot** it shows the last address saved in NVS (namespace `net`, key
  `ip`), even before Wi-Fi is up. With no saved address it reads `no Wi-Fi`.
- **After Wi-Fi connects** it switches to the live station address and saves
  it, so the next boot can show it immediately. It writes NVS only when the
  address changes.
- **The second line** is the setup access point address, `192.168.4.1`.
- **Lines 2 and 3** are untouched by the firmware at boot and can be written
  through the display API (see [`API.md`](API.md#display)).
- GPIO 41 and 42 are reserved by the display: a GPIO command for them answers
  `pin_reserved`.

Different wiring, address, or a 128×32 panel: change the constants in
[`firmware/boards/esp32-s3-cam/board.h`](../../boards/esp32-s3-cam/board.h):

```cpp
inline constexpr uint8_t DISPLAY_SDA     = 41;
inline constexpr uint8_t DISPLAY_SCL     = 42;
inline constexpr uint8_t DISPLAY_ADDRESS = 0x3C;
inline constexpr uint8_t DISPLAY_HEIGHT  = 64;   // 32 for a 128x32 panel
```

`DisplayAdapter` builds the shared `firmware/services/DisplayService` (four
lines, one queue per line, built on `DisplayController`) from those pins and
address, and exposes it to the app as `DisplayPort`. Any writer can use any
line 0-3. ApiHTTP's own `src/display/WifiDisplay` is the small Wi-Fi policy
layer on top: it shows the station address on line 0 and the setup AP on line
1 (both configurable through its constructor), leaves the other lines alone,
and saves the last address in NVS (`net`/`ip`) through the platform
`StorageService` only when it changes. The HTTP display commands and agent
tools write to the same `DisplayPort`; there is no line ownership, so a writer
on line 0/1 can be overwritten when the Wi-Fi addresses change.

## Everyday use

| I want to… | Command |
|---|---|
| see a live photo | open `http://<ip>/` in a browser |
| save a photo | `curl -o photo.jpg http://<ip>/camera/capture` |
| take a photo with the flash on | `curl -o flash.jpg 'http://<ip>/camera/capture?flash=1'` |
| read the camera settings | `curl http://<ip>/camera/settings` |
| check signal and free memory | `curl http://<ip>/info` |
| change a setting | `curl -X POST -H 'Content-Type: application/json' -d '{"quality":10}' http://<ip>/camera/settings` |
| see every setting and its limits | `curl http://<ip>/camera/params` |
| hold the flash on | `curl -X POST -H 'Content-Type: application/json' -d '{"cmd":"flash_on"}' http://<ip>/camera/command` |
| stage a factory reset without disturbing the camera | `curl -X POST http://<ip>/camera/factory_settings` |
| find it again | join `CAM-xxxxxx-Setup`, then open `http://192.168.4.1/info` |

The flash stays on for 150 ms before the capture, so the photo is not dark.
That delay is `CameraService::FLASH_WARMUP_MS`.

A host program can use the Python client instead of building URLs by hand:

```python
import asyncio
from embedded_system_services import ApiHttpClient

async def main():
    async with ApiHttpClient("<ip>", expected_id="CAM-<your suffix>") as cam:
        info = await cam.info()
        print(info.id, info.ip, info.rssi)
        jpeg = await cam.capture(flash=True)
        with open("photo.jpg", "wb") as out:
            out.write(jpeg)
        await cam.update_settings(quality=10, size="vga")

asyncio.run(main())
```

`expected_id` makes the client fail loudly if that address now belongs to a
different camera. [`API.md`](API.md) documents every endpoint, field and error
code, and [`python-libs/README.md`](../../../python-libs/README.md) documents
the client.

## Settings you can change

Settings are JSON. Send only the keys you want to change; the others keep their
current value, so one request cannot reset them by accident.

```bash
curl -X POST -H 'Content-Type: application/json' \
     -d '{"quality":10,"size":"vga"}' http://<ip>/camera/settings
```

The reply is the complete settings after the change:

```json
{"settings":{"size":"vga","quality":10,...}}
```

| Key | What it does | Values | Default |
|---|---|---|---|
| `size` | Photo size | `qvga`, `vga`, `svga`, `xga`, `hd`, `sxga`, `uxga`, and more | `qvga` |
| `quality` | JPEG compression; **0 is best and largest, 63 is smallest** | `0`–`63` | `20` |
| `brightness` | Light or dark | `-2`–`2` | `0` |
| `vflip` | Upside down | `true` / `false` | `false` |
| `wb` | White balance | `auto`, `sunny`, `cloudy`, `office`, `home` | `auto` |
| `aec` | Automatic exposure | `true` / `false` | `true` |
| `shutter`, `gain` | Manual exposure when `aec` is off | `0`–`1200`, `0`–`30` | `0`, `0` |
| `flash_gain`, `flash_shutter` | Exposure while the flash is on | `0`–`30`, `0`–`1200` | `20`, `800` |

`contrast`, `saturation`, `effect`, `hflip` and every accepted size name are in
[`API.md`](API.md#the-fourteen-camera-settings). `GET /camera/params` lists the
same limits as JSON, so a program does not have to hard-code them.

Names are case-insensitive, so `"VGA"` works. One unknown key or one bad value
rejects the whole request and nothing changes, so you never end up with half a
change.

Every accepted change is written to NVS (non-volatile storage: a small area of
flash that keeps its contents without power) **before the reply**, so it
survives a power cut.

`POST /camera/factory_settings` writes the factory values to that same NVS
record but leaves the running camera alone: the current picture stays as it is,
and the factory values appear at the next boot. Use it to stage a factory
reset. This is the same behaviour as the Bluetooth camera, and
both share one schema in `firmware/services/CameraSettings`.

## Change the camera's name

Each camera is called `<prefix>-<suffix>`. The suffix is fixed and comes from the
board's MAC address (its hardware network address). Only the prefix is yours.

A prefix uses letters, digits and hyphens, is 1 to 12 characters long
(`DeviceIdentity::PREFIX_MAX_LEN`), and cannot start or end with a hyphen.

```bash
curl -X POST -H 'Content-Type: application/json' \
     -d '{"prefix":"GARAGE"}' http://<ip>/config
```

Success: the reply says `"reboot_required":true`. After you restart the board, a
camera that was `CAM-A1B2C3` is now `GARAGE-A1B2C3`, and its setup network is
`GARAGE-A1B2C3-Setup`. Your suffix will differ, because it comes from your own
board's MAC address.

The new name only takes effect after a reboot, because the network name is set
while the board joins Wi-Fi. Restart it with `curl -X POST http://<ip>/reboot`.

Renaming also renames the setup network: it becomes `GARAGE-A1B2C3-Setup`, and
its password becomes `garage-a1b2c3`.

## Troubleshooting

| Symptom | Cause and fix |
|---|---|
| No serial port, or the flash fails | The cable is charge-only, or another program such as a serial monitor already owns the port. Close it and try again. |
| The serial log is blank | Either the monitor attached after boot, or the board is in the wrong USB mode. Run `./tools/monitor.py`, which resets the board and prints its boot log. A charge-only cable shows the same symptom. |
| The board works in a browser but `curl` says `No route to host` | macOS grants local-network access per app. Enable your terminal under System Settings → Privacy & Security → Local Network, then quit and reopen it. `curl http://127.0.0.1` still works while blocked, so it looks like a dead board. |
| `ERROR: Python version must be between 3.10 and 3.13` | The build is using an older platform release that refuses Python 3.14+. This repository pins `55.03.313`; a checkout from before that pin still says `55.03.35`, so update it. |
| `curl` hangs, then times out | Your network isolates devices from each other. Guest networks and "AP isolation" do this. Use a normal network or a travel router. |
| The old address stops working | DHCP gave the camera a new address. Check the router's client list, or join `CAM-xxxxxx-Setup` and open `http://192.168.4.1/info`. |
| A login window opened by itself | Windows or macOS found a captive portal. It is not an error. Close any unexpected page and open `http://192.168.4.1`. |
| No internet while joined to `CAM-xxxxxx-Setup` | Expected: the board is not a router. Rejoin your own network when you are done. |
| `CAM-xxxxxx-Setup` now asks for a password | The permanent setup network uses WPA2 with the password `cam-xxxxxx`, the camera name in lower case. |
| `CAM-xxxxxx-Setup` refuses the connection | The saved network is the old open version. Choose "Forget This Network", then join again with the password. |
| The password dialog reappears with "connection timeout" | The WPA2 handshake never completes. Check `/info` while you retry: `ap_clients` stays `0` when no client ever associates. If `rssi` is near −90 the station link is starving the shared radio; move the board closer to the router. `channel` shows the channel the access point inherited from the station. |
| I cannot find the camera at all | Join `CAM-xxxxxx-Setup` with the password `cam-xxxxxx`, then open `http://192.168.4.1/info`. If that network is missing too, the board is out of range or its radio failed: check the serial log for `the setup access point did not start`. |
| No photo appears | Check the serial log for `camera init failed`. Reseat the camera connector, then power-cycle the board. |
| `503 camera_unavailable` | The camera did not start, or another capture was already running. Wait one second and retry; each reply carries `Retry-After: 1`. |
| `500 capture_failed` | The sensor returned no frame. Reseat the camera connector, then power-cycle. |
| `400 unknown_key` | A setting name is misspelled. Compare it with the settings section above. |
| `500 storage_failed` | The camera's config memory (NVS) refused the write. The serial log names the reason at boot; usually the partition is full because the board ran other apps before. Erase the flash with `pio run --target erase` and set it up again; erasing also forgets the Wi-Fi details, so the setup network returns. |
| A setting did not change | The reply carried an error. `curl` prints it as `error=<code>`. |
| Two requests feel slow | The camera serves one request at a time, so two overlapping captures take about twice as long. Wait rather than retrying in a loop. |

## Where to go next

| Document | Read it when |
|---|---|
| [`API.md`](API.md) | You are writing a program that talks to the camera |
| [`DESIGN.md`](DESIGN.md) | You are changing the firmware and need to know why it is built this way |
| [`HARDWARE.md`](../../device_drivers/HARDWARE.md) | You need the pin map or wiring |
| [`python-libs/`](../../../python-libs/) | You want the Python client for one camera or a fleet |
| [`test/`](test/) | You want to check a flashed camera against this API |

Watching several cameras: give each one its own prefix, poll them one at a time,
and pass `expected_id` so a changed address is reported instead of silently
monitored. Keep a list of the IDs: the IDs are stable, the addresses are not.

## New to this? Glossary

- **Access point** — a device that creates a Wi-Fi network other devices can
  join. Your router is one; the camera becomes one for its setup network.
- **Captive portal** — a temporary Wi-Fi network whose only job is to show a
  setup page. Here it collects your Wi-Fi password.
- **Client isolation** — a network setting that stops devices from talking to
  each other. It blocks direct HTTP access.
- **DHCP** — the router hands out IP addresses automatically. They can change
  after a reboot, which is why names and address reservations exist.
- **DHCP reservation** — a router rule that always gives one device the same
  address. Removes the guessing, but must be set at each site.
- **Hostname** — the camera's readable name on the network, `cam-a1b2c3`.
- **IP address** — the number a device uses on a network, for example
  `192.168.1.140`. It is assigned per network, so it can change.
- **JPEG** — the compressed image format the camera produces. A file starts with
  `FF D8` and ends with `FF D9`.
- **MAC address** — a fixed hardware address burned into the Wi-Fi chip. The
  camera ID's suffix comes from it, so two boards never share an ID.
- **NVS** — non-volatile storage: a small key/value area of flash that keeps
  settings and Wi-Fi details across power cuts.
- **PSRAM** — extra RAM beside the chip. The camera needs it to hold image
  buffers.
- **SSID** — the name of a Wi-Fi network, such as `CAM-4015F0-Setup`.
- **Subnet** — the range of addresses one network uses, such as
  `192.168.1.0` to `192.168.1.255`.
- **WPA2** — the encryption most home Wi-Fi uses. It needs a password of at
  least 8 characters.
