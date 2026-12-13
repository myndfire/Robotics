/*
 * WorkerTask.h — one FreeRTOS task, created and destroyed by its owner.
 *
 * SystemService runs its command loop on one of these. The entry point is a
 * plain function pointer plus a void* argument, which keeps the wrapper free
 * of std::function and of any heap allocation at task start.
 *
 * Usage:
 *   void taskEntry(void* arg) { static_cast<Owner*>(arg)->run(); }
 *
 *   WorkerTask worker;
 *   worker.start("sys", 3072, 1, 1, taskEntry, &owner);
 *   ...
 *   worker.stop();
 */

#pragma once

#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

namespace esp32_firmware_apps_apihttp {

class WorkerTask {
public:
    using Entry = void (*)(void*);

    WorkerTask() = default;
    WorkerTask(const WorkerTask&) = delete;
    WorkerTask& operator=(const WorkerTask&) = delete;

    /*
     * Create and start the task.
     *
     * name     — task name shown by the FreeRTOS task list (<= 15 chars).
     * stack    — stack size in bytes.
     * priority — FreeRTOS priority; 1 is fine for I/O helpers.
     * core     — core to pin to, or tskNO_AFFINITY.
     * entry    — function that runs the loop; must not return.
     * arg      — passed through to entry unchanged.
     *
     * Returns false when the task is already running or creation failed.
     */
    bool start(const char* name, uint32_t stack, UBaseType_t priority,
               BaseType_t core, Entry entry, void* arg) {
        if (_handle || !entry) return false;
        BaseType_t ok = xTaskCreatePinnedToCore(
            entry, name, stack, arg, priority, &_handle, core);
        if (ok != pdPASS) {
            _handle = nullptr;
            return false;
        }
        return true;
    }

    /*
     * Delete the task.
     *
     * When a task deletes itself, this only clears the handle: the task ends
     * as soon as it returns from its entry point. Calling stop() when nothing
     * is running is safe.
     */
    void stop() {
        if (!_handle) return;
        if (xTaskGetCurrentTaskHandle() == _handle) {
            _handle = nullptr;
            return;
        }
        vTaskDelete(_handle);
        _handle = nullptr;
    }

    /* True while a task created by start() is alive. */
    bool running() const { return _handle != nullptr; }

private:
    TaskHandle_t _handle{nullptr};
};

} // namespace esp32_firmware_apps_apihttp
