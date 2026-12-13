/*
 * AutoLock.h — scope-based lock guard for Mutex.
 *
 * Locks in the constructor, unlocks in the destructor. This is what makes the
 * capture path safe: CameraService::Frame carries the lock, so the camera
 * buffer cannot be released while the JPEG is still being written to the
 * socket, even if a route returns early or the client disconnects.
 *
 * Move rules:
 *   - Copying is deleted; two guards must never own one lock.
 *   - Moving transfers ownership and leaves the source inert, so a moved-from
 *     guard unlocking nothing is safe.
 *   - A guard built with a timeout that expired is inert too; test it with
 *     `if (!lock) { ... }` before touching the protected resource.
 *
 * Usage:
 *   AutoLock lock(mutex, pdMS_TO_TICKS(500));
 *   if (!lock) return Frame();      // timed out, nothing is held
 */

#pragma once

#include <Arduino.h>

#include "platform_services/Mutex/Mutex.h"

namespace esp32_firmware_apps_apihttp {

class AutoLock {
public:
    /* Inert guard: owns nothing. Needed so objects can hold a lock by value. */
    AutoLock() = default;

    /*
     * Try to take the mutex.
     *
     * wait — forwarded to Mutex::lock(). On timeout the guard stays inert.
     */
    explicit AutoLock(Mutex& mutex, TickType_t wait = portMAX_DELAY)
        : _mutex(mutex.lock(wait) ? &mutex : nullptr) {}

    ~AutoLock() {
        if (_mutex) _mutex->unlock();
    }

    AutoLock(const AutoLock&) = delete;
    AutoLock& operator=(const AutoLock&) = delete;

    AutoLock(AutoLock&& other) noexcept : _mutex(other._mutex) {
        other._mutex = nullptr;   // moved-from must not unlock
    }

    AutoLock& operator=(AutoLock&&) = delete;

    /* True when this guard holds the mutex. */
    explicit operator bool() const { return _mutex != nullptr; }

    /* True when this guard holds the mutex. */
    bool isLocked() const { return _mutex != nullptr; }

private:
    Mutex* _mutex{nullptr};
};

} // namespace esp32_firmware_apps_apihttp
