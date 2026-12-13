/*
 * Mutex.h — one FreeRTOS mutex, owned by the object that guards a resource.
 *
 * ApiHTTP captures a JPEG and writes it to a socket while the camera buffer
 * must stay alive. One mutex per CameraService serialises capture and settings
 * changes, so a resolution change cannot happen in the middle of a transfer.
 *
 * Usage:
 *   Mutex mutex;
 *   mutex.begin();
 *   {
 *       AutoLock lock(mutex);          // waits forever by default
 *       if (!lock) { ... }             // only if a timeout was given
 *       // protected work
 *   }                                  // unlocked here
 */

#pragma once

#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

namespace esp32_firmware_apps_apihttp {

class Mutex {
public:
    Mutex() = default;
    Mutex(const Mutex&) = delete;
    Mutex& operator=(const Mutex&) = delete;

    /*
     * Create the underlying semaphore. Call once, before any lock().
     * Returns false when FreeRTOS could not allocate the semaphore, in which
     * case every lock() fails and the caller must treat the resource as
     * unavailable.
     */
    bool begin() {
        if (_handle) return true;
        _handle = xSemaphoreCreateMutex();
        return _handle != nullptr;
    }

    /*
     * Take the mutex.
     *
     * wait — how long to block. portMAX_DELAY waits forever; 0 returns
     *        immediately. Pass a bounded value on an HTTP path so a stuck
     *        holder turns into an error response instead of a dead server.
     *
     * Returns true when the mutex is now held by the caller.
     */
    bool lock(TickType_t wait = portMAX_DELAY) {
        if (!_handle) return false;
        return xSemaphoreTake(_handle, wait) == pdTRUE;
    }

    /*
     * Release the mutex. Only call this when lock() returned true. Prefer
     * AutoLock, which cannot forget.
     */
    void unlock() {
        if (_handle) xSemaphoreGive(_handle);
    }

    /* True once begin() succeeded. */
    bool isReady() const { return _handle != nullptr; }

private:
    SemaphoreHandle_t _handle{nullptr};
};

} // namespace esp32_firmware_apps_apihttp
