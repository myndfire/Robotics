# GpioController (device driver)

ESP32-S3 GPIO driver: pin modes, timed sets, pin reservation, and NVS-stored
configuration. It knows nothing about BLE, HTTP or JSON — the transports add
those.

## Why a driver and a service

| Layer | File | Owns |
|---|---|---|
| Driver | `device_drivers/GpioController` | pins, modes, one-shot timers, NVS namespace `gpio`, the worker task |
| Service | `services/GpioCommand` | the HC00 JSON vocabulary (`gpio.set`, `gpio.get`, `gpio.set_mode`, `gpio.set_timed`, `gpio.state`) |

ApiBLE serves the commands over the AC00 characteristics; ApiHTTP serves the
same commands from `POST /gpio/command`. Because both call `GpioCommand`, the
two APIs accept identical input and return identical errors.

## Usage

```cpp
#include <GpioController.h>
#include <GpioScheduler.h>

GpioScheduler  scheduler;
GpioController gpio;

void setup() {
    scheduler.begin();
    gpio.reservePin(4);          // keep a peripheral's line out of reach
    gpio.begin(&scheduler, [](const GpioController::Event& e) {
        // optional: timed-set completion (BLE notify, log, ...)
    });
}
```

Commands are typed, not textual:

```cpp
GpioController::Request request{};
request.request_id = 1;
request.op = GpioController::Op::Set;
request.pin = 14;
request.value = 1;

GpioController::Result result;
if (gpio.execute(request, result, 1000)) {
    // result.ok, result.value, result.error
}
```

## Behaviour worth knowing

- **Only modes are persisted** in NVS namespace `gpio`. Outputs boot LOW:
  a stored `HIGH` must never re-energise a relay or pump after a reboot, or
  after flashing the other firmware that shares the namespace.
- **Values are RAM state.** Read them back with `gpio.get` / `gpio.state`.
- **`reservePin()` is permanent for the boot.** A reserved pin answers
  `reserved`; ApiBLE reserves the audio pins, ApiHTTP the camera pins.
- **Timed sets run in the timer task** and post one completion event; they never
  touch hardware or NVS directly.
- **`execute()` is thread-safe** from any task except the GPIO task itself, and
  blocks up to the timeout while the worker handles the request.
