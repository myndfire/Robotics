#include "HardwareScheduler.h"

bool HardwareScheduler::begin() {
    _mutex = xSemaphoreCreateMutex();
    if (!_mutex) {
        Serial.println("HardwareScheduler: mutex creation failed");
        return false;
    }

    bool ok = true;
    for (uint8_t i = 0; i < MAX_TIMERS; i++) {
        esp_timer_create_args_t args{};
        args.callback = &HardwareScheduler::_onTimer;
        args.arg = &_entries[i];
        args.dispatch_method = ESP_TIMER_TASK;
        args.name = "hw_sched";

        esp_err_t err = esp_timer_create(&args, &_entries[i].handle);
        _entries[i].owner = this;
        _entries[i].action = nullptr;
        _entries[i].context = nullptr;
        _entries[i].id = 0;
        _entries[i].active = false;
        if (err != ESP_OK) {
            _entries[i].handle = nullptr;
            ok = false;
            Serial.printf("HardwareScheduler: timer %u create failed (%d)\n", i, err);
        }
    }

    Serial.println("HardwareScheduler: started");
    return ok;
}

uint32_t HardwareScheduler::scheduleOnce(uint32_t delay_ms, Action action, void* context) {
    if (!_mutex || !action || delay_ms == 0) return 0;

    Entry* slot = nullptr;
    uint32_t id = 0;

    xSemaphoreTake(_mutex, portMAX_DELAY);
    for (uint8_t i = 0; i < MAX_TIMERS; i++) {
        if (_entries[i].handle && !_entries[i].active) {
            slot = &_entries[i];
            break;
        }
    }
    if (!slot) {
        xSemaphoreGive(_mutex);
        return 0;
    }

    id = _nextId++;
    if (id == 0) id = _nextId++;
    slot->id = id;
    slot->action = action;
    slot->context = context;
    slot->active = true;

    // Start while holding the mutex so a concurrent cancel cannot free this
    // slot and let another schedule overwrite the timer period.
    esp_err_t err = esp_timer_start_once(slot->handle, (uint64_t)delay_ms * 1000ULL);
    if (err != ESP_OK) {
        slot->active = false;
        slot->action = nullptr;
        slot->context = nullptr;
        slot->id = 0;
        xSemaphoreGive(_mutex);
        Serial.printf("HardwareScheduler: start failed for id %lu (%d)\n",
                      (unsigned long)id, err);
        return 0;
    }
    xSemaphoreGive(_mutex);

    return id;
}

bool HardwareScheduler::cancel(uint32_t timer_id) {
    if (!_mutex || timer_id == 0) return false;

    esp_timer_handle_t handle = nullptr;
    xSemaphoreTake(_mutex, portMAX_DELAY);
    for (uint8_t i = 0; i < MAX_TIMERS; i++) {
        if (_entries[i].handle && _entries[i].active && _entries[i].id == timer_id) {
            _entries[i].active = false;
            _entries[i].action = nullptr;
            _entries[i].context = nullptr;
            handle = _entries[i].handle;
            break;
        }
    }
    xSemaphoreGive(_mutex);

    if (!handle) return false;
    esp_timer_stop(handle);
    return true;
}

uint32_t HardwareScheduler::activeCount() const {
    if (!_mutex) return 0;
    uint32_t count = 0;
    xSemaphoreTake(_mutex, portMAX_DELAY);
    for (uint8_t i = 0; i < MAX_TIMERS; i++) {
        if (_entries[i].active) count++;
    }
    xSemaphoreGive(_mutex);
    return count;
}

void HardwareScheduler::_onTimer(void* arg) {
    Entry* entry = static_cast<Entry*>(arg);
    if (!entry || !entry->owner) return;

    HardwareScheduler* self = entry->owner;
    Action action = nullptr;
    void* context = nullptr;
    uint32_t id = 0;

    xSemaphoreTake(self->_mutex, portMAX_DELAY);
    if (entry->active) {
        entry->active = false;
        action = entry->action;
        context = entry->context;
        id = entry->id;
        entry->action = nullptr;
        entry->context = nullptr;
    }
    xSemaphoreGive(self->_mutex);

    if (action) action(id, context);
}
