# GpioCommand (service)

The HC00 GPIO command vocabulary, transport independent. It turns one JSON
command into a typed `GpioController` call and the result back into JSON.

```
gpio.set        {"id":1,"op":"gpio.set","pin":14,"value":1}
gpio.get        {"id":2,"op":"gpio.get","pin":14}
gpio.set_mode   {"id":3,"op":"gpio.set_mode","pin":14,"mode":"out"}
gpio.set_timed  {"id":4,"op":"gpio.set_timed","pin":14,"value":1,
                 "duration_ms":5000,"final_value":0}
gpio.state      {"id":5,"op":"gpio.state"}
```

Replies are the ones PROTOCOL.md documents:

```json
{"id":1,"ok":true}
{"id":2,"ok":true,"value":1}
{"id":5,"ok":true,"pins":[{"pin":14,"value":1,"mode":"out"}]}
{"id":1,"ok":false,"error":"invalid_pin"}
```

Error words: `invalid_json`, `missing_id`, `missing_op`, `invalid_pin`,
`invalid_value`, `invalid_mode`, `invalid_args`, `invalid_duration`,
`invalid_final_value`, `unknown_op`, `reserved`, `not_configured`, `timeout`.

## Used by both transports

| Transport | Where | How |
|---|---|---|
| BLE | ApiBLE `HardwareControlModule` | writes to AC01 → `GpioCommand::handle` → AC02 notify |
| HTTP | ApiHTTP `GpioRoutes` | `POST /gpio/command` → `GpioCommand::handle` → JSON body |

`GET /gpio/state` and `GET /gpio/capabilities` in ApiHTTP call `handle()` and
`capabilitiesJson()` respectively, so there is no second implementation.

## Usage

```cpp
#include <GpioCommand.h>

String response;
GpioCommand::handle(jsonText, gpio, response);   // response is always JSON
```

`handle()` returns false only on timeout; the reply is still filled with
`{"ok":false,"error":"timeout"}` so a transport can answer either way.
