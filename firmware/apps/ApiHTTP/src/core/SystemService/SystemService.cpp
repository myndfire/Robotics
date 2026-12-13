/*
 * SystemService.cpp — command queue plus worker loop.
 *
 * See SystemService.h. The worker blocks on the queue, waits REBOOT_GRACE_MS
 * for the socket to flush, performs the action and restarts.
 */

#include "core/SystemService/SystemService.h"

namespace esp32_firmware_apps_apihttp {

SystemService::SystemService(WifiStation& wifi) : _wifi(wifi) {}

bool SystemService::begin() {
    if (!_commands.begin(QUEUE_DEPTH)) return false;
    return _worker.start("sys_cmd", WORKER_STACK, WORKER_PRIO, WORKER_CORE,
                         &SystemService::_entry, this);
}

bool SystemService::requestReboot() {
    return _commands.push(SystemCommand::Reboot, 0);
}

bool SystemService::requestWifiReset() {
    return _commands.push(SystemCommand::WifiReset, 0);
}

void SystemService::_entry(void* self) {
    static_cast<SystemService*>(self)->_run();
}

void SystemService::_run() {
    for (;;) {
        SystemCommand command = SystemCommand::Reboot;
        if (!_commands.pop(command, portMAX_DELAY)) continue;

        // Let the current HTTP response reach the client before the chip dies.
        vTaskDelay(pdMS_TO_TICKS(REBOOT_GRACE_MS));

        if (command == SystemCommand::WifiReset) {
            _wifi.resetCredentials();
        }
        ESP.restart();
    }
}

} // namespace esp32_firmware_apps_apihttp
