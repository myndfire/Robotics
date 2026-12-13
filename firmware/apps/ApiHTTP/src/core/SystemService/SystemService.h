/*
 * SystemService.h — destructive actions, executed after the HTTP response.
 *
 * POST /reboot and POST /wifi/reset cannot restart the chip inside the request
 * handler: the client would see a dropped connection instead of "rebooting".
 * So the handler only queues a command, the response is written, and a worker
 * task performs the action a moment later.
 *
 * The queue also gives the "busy" answer: when it is full, the request is
 * rejected with 503 instead of being silently dropped.
 */

#pragma once

#include <Arduino.h>

#include "core/WifiStation/WifiStation.h"
#include "platform_services/MessageQueue/MessageQueue.h"
#include "platform_services/WorkerTask/WorkerTask.h"

namespace esp32_firmware_apps_apihttp {

enum class SystemCommand : uint8_t {
    Reboot,     // restart the chip
    WifiReset,  // forget Wi-Fi credentials, then restart
};

class SystemService {
public:
    /* Queue slots. Enough for a burst; beyond this the API answers 503 busy. */
    static const UBaseType_t QUEUE_DEPTH = 4;

    /* Worker stack in bytes. */
    static const uint32_t WORKER_STACK = 3072;

    /* Worker priority; I/O helper, no need to compete with Wi-Fi. */
    static const UBaseType_t WORKER_PRIO = 1;

    /* Core to pin the worker to. Core 1 runs the Arduino loop. */
    static const BaseType_t WORKER_CORE = 1;

    /* Grace period before restarting, so the TCP response can flush. */
    static const uint32_t REBOOT_GRACE_MS = 250;

    explicit SystemService(WifiStation& wifi);

    /* Create the queue and start the worker. False when either step failed. */
    bool begin();

    /* Queue a restart. False when the queue is full. */
    bool requestReboot();

    /* Queue a Wi-Fi credential reset plus restart. False when the queue is full. */
    bool requestWifiReset();

private:
    static void _entry(void* self);
    void _run();

    WifiStation&                _wifi;
    MessageQueue<SystemCommand> _commands;
    WorkerTask                  _worker;
};

} // namespace esp32_firmware_apps_apihttp
