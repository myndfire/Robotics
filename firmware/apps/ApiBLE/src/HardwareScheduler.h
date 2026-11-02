#pragma once

#include <Arduino.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

/*
 * HardwareScheduler — lean one-shot hardware timer pool.
 *
 * Actions run in the esp_timer task and must be short and non-blocking.
 * In practice an action should enqueue a command to the owning module task;
 * it must not touch hardware or NVS directly.
 */
class HardwareScheduler {
public:
    using Action = void (*)(uint32_t timer_id, void* context);

    bool begin();
    uint32_t scheduleOnce(uint32_t delay_ms, Action action, void* context);
    bool cancel(uint32_t timer_id);
    uint32_t activeCount() const;

private:
    static const uint8_t MAX_TIMERS = 8;

    struct Entry {
        esp_timer_handle_t handle{nullptr};
        HardwareScheduler* owner{nullptr};
        Action action{nullptr};
        void* context{nullptr};
        uint32_t id{0};
        bool active{false};
    };

    Entry _entries[MAX_TIMERS];
    uint32_t _nextId{1};
    SemaphoreHandle_t _mutex{nullptr};

    static void _onTimer(void* arg);
};
