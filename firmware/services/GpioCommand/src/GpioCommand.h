/*
 * GpioCommand.h — the HC00 JSON command vocabulary, transport independent.
 *
 * ONE JOB
 * -------
 * Turn one JSON command ({"id":1,"op":"gpio.set","pin":14,"value":1}) into a
 * typed GpioController request, and turn the result back into the same JSON
 * reply the BLE service has always sent.
 *
 * WHY IT IS SHARED
 * ----------------
 * ApiBLE serves this over AC01 and ApiHTTP serves it from POST /gpio/command.
 * Keeping the parsing and the error words in one place is what makes the two
 * APIs interchangeable; a client that works over one works over the other.
 *
 * The controller owns pins, modes, NVS and the task. This file owns only the
 * wire format, and knows nothing about BLE or HTTP.
 */

#pragma once

#include <Arduino.h>

#include <GpioController.h>

class GpioCommand {
public:
    /* The AC03 / GET /gpio/capabilities document. */
    static const char* capabilitiesJson();

    /*
     * Run one JSON command.
     *
     * `json` is the request text. `response` receives the JSON reply, always a
     * complete object: {"id":N,"ok":true,...} or {"id":N,"ok":false,"error":..}.
     * Returns false only when the controller did not answer in time; the reply
     * is still filled with {"ok":false,"error":"timeout"}.
     */
    static bool handle(const String& json, GpioController& gpio, String& response);

    /* How long a command may wait for the GPIO task. */
    static const uint32_t TIMEOUT_MS = 1000;
};
