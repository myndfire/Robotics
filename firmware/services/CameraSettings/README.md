# CameraSettings (firmware service)

The camera settings schema shared by **ApiHTTP** and **ApiBLE**. It exists so
the HTTP camera and the Bluetooth camera can never disagree about a setting's
name, range or default.

## Why this library exists

Imagine two remote controls for one camera: one over Wi-Fi, one over Bluetooth.
If each kept its own list of settings, they would slowly drift: a new key added
here, a changed range there, and a user who sets `quality` over Bluetooth
wonders why the web page shows something else. This library is the one list.

Both apps link it and compose it into their own transports:

| App | Transport | Format |
|---|---|---|
| ApiHTTP | HTTP | JSON |
| ApiBLE | Bluetooth CA02 characteristic | `key=value,key=value` text |

Both formats are produced by the same code, and both parsers end in one key
table. So `{"quality":20}` and `quality=20` behave identically.

## What is inside

| File | One job |
|---|---|
| `CameraSettings.h/.cpp` | The value object: fourteen fields, their ranges, defaults, and the spelling of enum names. `sanitize()` repairs values read from storage. |
| `CameraSettingsCodec.h/.cpp` | Wire formats: `toJson`/`fromJson` and `toText`/`fromText`. Atomic parsing; one key table. |
| `CameraSettingsSchema.h/.cpp` | The `params` document: type, limits and default for every key, built from `CameraSettings` so it cannot describe a rule the firmware does not enforce. |
| `CameraSettingsStore.h/.cpp` | NVS persistence: `load()` with defaults and repair, `save()` writing every key, and the one-time frame-size migration. |

Nothing here knows about HTTP, BLE, or the camera driver. That is why the same
code works in both apps.

## The fourteen settings

| Key | Meaning | Range / values | Default |
|---|---|---|---|
| `size` | Frame size | 22 names, `qvga` … `qsxga` | `qvga` |
| `quality` | JPEG compression (0 = best, 63 = smallest) | 0–63 | 20 |
| `brightness` | Light or dark | −2–2 | 0 |
| `contrast` | Light/dark separation | −2–2 | 0 |
| `saturation` | Colour strength | −2–2 | 0 |
| `effect` | Colour filter (0 off … 6 sepia) | 0–6 | 0 |
| `vflip` | Upside down | true/false | false |
| `hflip` | Mirrored | true/false | false |
| `wb` | White balance | auto, sunny, cloudy, office, home | auto |
| `aec` | Automatic exposure | true/false | true |
| `shutter` | Manual exposure time | 0–1200 | 0 |
| `gain` | Manual sensor gain | 0–30 | 0 |
| `flash_gain` | Gain while the flash is on | 0–30 | 20 |
| `flash_shutter` | Exposure time while the flash is on | 0–1200 | 800 |

## Using it

```cpp
#include <CameraSettings.h>
#include <CameraSettingsCodec.h>
#include <CameraSettingsSchema.h>
#include <CameraSettingsStore.h>

CameraSettings settings;              // defaults, all fourteen fields
String error;
if (!CameraSettingsCodec::fromJson("{\"quality\":10}", settings, error)) {
    // error is "unknown_key", "bad_value" or "bad_request"
}
// settings.quality == 10, every other field unchanged

CameraSettingsStore store;
store.begin();
store.save(settings);                 // survives a reboot
settings = store.load();              // defaults fill missing keys, values repaired

String schema = CameraSettingsSchema::paramsJson();   // for GET /camera/params
```

## Adding a setting

Four places, in this order:

1. `CameraSettings.h` — add the field and, if needed, a range constant.
2. `CameraSettings.cpp` — teach `sanitize()` how to repair it.
3. `CameraSettingsCodec.cpp` — one branch in `applyKey()` plus one entry in
   `toJson()` and `toText()`.
4. `CameraSettingsStore.cpp` — one key in `load()` and one write in `save()`.

The schema document follows automatically because it reads the constants and a
default-constructed `CameraSettings`. The shell tests in
`firmware/apps/ApiHTTP/test/30-settings-read.sh` check the key list, so a
forgotten step 3 or 4 fails the suite.

## Rules worth knowing

- **Parsing is atomic.** A request with one bad key changes nothing.
- **Requests are strict, storage is repaired.** Out-of-range input is rejected;
  out-of-range values found in NVS are clamped by `sanitize()`.
- **Saving writes every key.** A single changed setting becomes a complete,
  consistent record.
- **Names are case-insensitive**, output is lower case (`QVGA` in, `qvga` out).
- **Exposure fields have no driver getter**, so callers keep the last applied
  values; ApiBLE and ApiHTTP both do this.
