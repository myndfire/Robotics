#include "GpioController.h"

namespace {

bool fail(GpioController::Result& result, const char* error) {
    result.ok = false;
    snprintf(result.error, sizeof(result.error), "%s", error);
    return false;
}

}  // namespace

GpioController::GpioController() {}

void GpioController::reservePin(uint8_t pin) {
    if (pin > MAX_GPIO_NUMBER) return;
    _reservedMask |= (uint64_t{1} << pin);
}

bool GpioController::_isReserved(uint8_t pin) const {
    if (pin > MAX_GPIO_NUMBER) return false;
    return (_reservedMask & (uint64_t{1} << pin)) != 0;
}

bool GpioController::begin(GpioScheduler* scheduler, EventHandler onEvent) {
    _scheduler = scheduler;
    _onEvent = std::move(onEvent);

    memset(_pins, 0, sizeof(_pins));
    _pinCount = 0;
    _loadState();

    for (uint8_t i = 0; i < MAX_PINS; i++) {
        _timedCtx[i].owner = this;
        _timedCtx[i].index = i;
    }

    _requestQueue = xQueueCreate(REQUEST_QUEUE_DEPTH, sizeof(Request));
    _resultQueue = xQueueCreate(RESULT_QUEUE_DEPTH, sizeof(Result));
    if (!_requestQueue || !_resultQueue) {
        Serial.println("GpioController: queue creation failed");
        return false;
    }

    xTaskCreatePinnedToCore(_taskEntry, "gpio_task", TASK_STACK,
                            this, TASK_PRIO, &_taskHandle, 1);

    Serial.println("GpioController: started");
    return true;
}

bool GpioController::execute(const Request& request, Result& result, uint32_t timeout_ms) {
    if (!_requestQueue || !_resultQueue) return false;

    if (xQueueSend(_requestQueue, &request, pdMS_TO_TICKS(timeout_ms)) != pdTRUE) {
        return false;
    }

    const TickType_t total = pdMS_TO_TICKS(timeout_ms);
    const TickType_t start = xTaskGetTickCount();
    TickType_t remaining = total;

    for (;;) {
        Result received{};
        if (xQueueReceive(_resultQueue, &received, remaining) != pdTRUE) {
            return false;
        }
        if (received.request_id == request.request_id) {
            result = received;
            return true;
        }

        const TickType_t elapsed = xTaskGetTickCount() - start;
        if (elapsed >= total) return false;
        remaining = total - elapsed;
    }
}

// ── NVS persistence ──────────────────────────────────────────────────────

void GpioController::_loadState() {
    // Only modes are restored. A stored output value would re-energise a relay
    // or pump after a reboot (or after flashing the other firmware), so
    // outputs boot LOW and values stay in RAM.
    _store.begin("gpio");
    const String pinsStr = _store.get<String>("pins", "");
    _store.end();

    int start = 0;
    while (start < (int)pinsStr.length()) {
        int semi = pinsStr.indexOf(';', start);
        if (semi < 0) semi = pinsStr.length();
        const String entry = pinsStr.substring(start, semi);

        const int colon1 = entry.indexOf(':');
        const int colon2 = entry.indexOf(':', colon1 + 1);
        if (colon1 > 0) {
            const uint8_t num = entry.substring(0, colon1).toInt();
            const uint8_t mode = (colon2 > colon1)
                                     ? entry.substring(colon1 + 1, colon2).toInt()
                                     : entry.substring(colon1 + 1).toInt();

            if (!_isReserved(num) && _pinCount < MAX_PINS) {
                GpioPin pin{};
                pin.number = num;
                pin.mode = mode;
                pin.value = 0;

                if (mode == 1) {
                    pinMode(num, OUTPUT);
                    digitalWrite(num, LOW);   // never restore a stored HIGH
                } else if (mode == 2) {
                    pinMode(num, INPUT);
                    pin.value = digitalRead(num);
                } else if (mode == 3) {
                    pinMode(num, INPUT);
                    pin.value = analogRead(num);
                }
                _pins[_pinCount++] = pin;
            }
        }
        start = semi + 1;
    }
}

void GpioController::_saveState() {
    // Mode only, for the reason in _loadState(): a persisted value would drive
    // hardware at boot without the user asking.
    _store.begin("gpio");
    String pinsStr;
    for (uint8_t i = 0; i < _pinCount; i++) {
        if (i > 0) pinsStr += ";";
        pinsStr += String(_pins[i].number) + ":" + String(_pins[i].mode);
    }
    _store.put<String>("pins", pinsStr);
    _store.end();
}

// ── Pin helpers ──────────────────────────────────────────────────────────

GpioController::GpioPin* GpioController::_findPin(uint8_t number) {
    for (uint8_t i = 0; i < _pinCount; i++) {
        if (_pins[i].number == number) return &_pins[i];
    }
    return nullptr;
}

GpioController::GpioPin* GpioController::_getOrCreatePin(uint8_t number, uint8_t mode) {
    GpioPin* pin = _findPin(number);
    if (pin) {
        pin->mode = mode;
        return pin;
    }
    if (_pinCount >= MAX_PINS) return nullptr;

    GpioPin created{};
    created.number = number;
    created.mode = mode;
    created.value = 0;
    _pins[_pinCount] = created;
    return &_pins[_pinCount++];
}

int GpioController::_pinIndex(GpioPin* pin) {
    const int index = static_cast<int>(pin - _pins);
    if (index < 0 || index >= MAX_PINS) return -1;
    return index;
}

void GpioController::_cancelTimed(GpioPin* pin) {
    if (!pin) return;
    if (pin->timed_timer_id != 0 && _scheduler) {
        _scheduler->cancel(pin->timed_timer_id);
    }
    pin->timed_timer_id = 0;
    pin->timed_request_id = 0;
    pin->timed_final_value = 0;
}

void GpioController::_fillState(Result& result) {
    uint8_t order[MAX_PINS];
    for (uint8_t i = 0; i < _pinCount; i++) order[i] = i;

    for (uint8_t i = 1; i < _pinCount; i++) {
        uint8_t key = order[i];
        int j = i - 1;
        while (j >= 0 && _pins[order[j]].number > _pins[key].number) {
            order[j + 1] = order[j];
            j--;
        }
        order[j + 1] = key;
    }

    result.pin_count = _pinCount;
    for (uint8_t i = 0; i < _pinCount; i++) {
        GpioPin& pin = _pins[order[i]];
        int value = pin.value;
        if (pin.mode == 2) {
            value = digitalRead(pin.number);
            pin.value = value;
        } else if (pin.mode == 3) {
            value = analogRead(pin.number);
            pin.value = value;
        }
        PinState state{};
        state.pin = pin.number;
        state.value = value;
        state.mode = pin.mode;
        result.pins[i] = state;
    }
}

void GpioController::_postEvent(const Event& event) {
    if (_onEvent) _onEvent(event);
}

// ── Request handlers ─────────────────────────────────────────────────────

bool GpioController::_handleRequest(const Request& request, Result& result) {
    switch (request.op) {
        case Op::Set:        return _handleSet(request, result);
        case Op::Get:        return _handleGet(request, result);
        case Op::SetMode:    return _handleSetMode(request, result);
        case Op::SetTimed:   return _handleSetTimed(request, result);
        case Op::State:      _fillState(result); result.ok = true; return true;
        case Op::FinalTimed: return _handleFinal(request, result);
        default:             return fail(result, "unknown_op");
    }
}

bool GpioController::_handleSet(const Request& request, Result& result) {
    if (_isReserved(request.pin)) return fail(result, "pin_reserved");
    if (request.value != 0 && request.value != 1) {
        return fail(result, "invalid_value");
    }

    GpioPin* pin = _getOrCreatePin(request.pin, 1);
    if (!pin) return fail(result, "pin_limit");

    _cancelTimed(pin);
    pin->mode = 1;
    pinMode(request.pin, OUTPUT);
    digitalWrite(request.pin, request.value ? HIGH : LOW);
    pin->value = static_cast<uint16_t>(request.value);
    _saveState();

    result.ok = true;
    return true;
}

bool GpioController::_handleGet(const Request& request, Result& result) {
    if (_isReserved(request.pin)) return fail(result, "pin_reserved");
    GpioPin* pin = _findPin(request.pin);
    if (!pin || pin->mode == 0) return fail(result, "not_configured");

    int value = pin->value;
    if (pin->mode == 2) {
        value = digitalRead(request.pin);
    } else if (pin->mode == 3) {
        value = analogRead(request.pin);
    }
    pin->value = static_cast<uint16_t>(value);

    result.ok = true;
    result.has_value = true;
    result.value = value;
    return true;
}

bool GpioController::_handleSetMode(const Request& request, Result& result) {
    if (_isReserved(request.pin)) return fail(result, "pin_reserved");
    uint8_t mode = 0;
    if (strcmp(request.mode, "out") == 0) mode = 1;
    else if (strcmp(request.mode, "in") == 0) mode = 2;
    else if (strcmp(request.mode, "ain") == 0) mode = 3;
    if (mode == 0) return fail(result, "invalid_mode");

    GpioPin* pin = _getOrCreatePin(request.pin, mode);
    if (!pin) return fail(result, "pin_limit");

    _cancelTimed(pin);
    pin->mode = mode;

    if (mode == 1) {
        pinMode(request.pin, OUTPUT);
        digitalWrite(request.pin, pin->value ? HIGH : LOW);
    } else if (mode == 2) {
        pinMode(request.pin, INPUT);
        pin->value = digitalRead(request.pin);
    } else {
        pinMode(request.pin, INPUT);
        pin->value = analogRead(request.pin);
    }

    _saveState();
    result.ok = true;
    return true;
}

bool GpioController::_handleSetTimed(const Request& request, Result& result) {
    if (_isReserved(request.pin)) return fail(result, "pin_reserved");
    if (request.value != 0 && request.value != 1) {
        return fail(result, "invalid_value");
    }
    if (request.final_value != 0 && request.final_value != 1) {
        return fail(result, "invalid_final_value");
    }
    if (request.duration_ms == 0) {
        return fail(result, "invalid_duration");
    }
    if (!_scheduler) {
        return fail(result, "scheduler_unavailable");
    }

    GpioPin* pin = _getOrCreatePin(request.pin, 1);
    if (!pin) return fail(result, "pin_limit");

    const int index = _pinIndex(pin);
    if (index < 0) return fail(result, "pin_limit");

    _cancelTimed(pin);
    pin->mode = 1;
    pinMode(request.pin, OUTPUT);

    // Persist the final state before driving the temporary state so a reboot
    // during the timed set boots into the intended final state.
    pin->value = static_cast<uint16_t>(request.final_value);
    _saveState();

    digitalWrite(request.pin, request.value ? HIGH : LOW);
    pin->value = static_cast<uint16_t>(request.value);
    pin->timed_final_value = static_cast<uint8_t>(request.final_value);
    pin->timed_request_id = request.request_id;

    const uint32_t timer_id = _scheduler->scheduleOnce(
        request.duration_ms, &GpioController::_timedCallback, &_timedCtx[index]);

    if (timer_id == 0) {
        digitalWrite(request.pin, request.final_value ? HIGH : LOW);
        pin->value = static_cast<uint16_t>(request.final_value);
        pin->timed_final_value = 0;
        pin->timed_request_id = 0;
        return fail(result, "scheduler_full");
    }

    pin->timed_timer_id = timer_id;
    result.ok = true;
    return true;
}

bool GpioController::_handleFinal(const Request& request, Result& result) {
    GpioPin* pin = _findPin(request.pin);
    if (!pin || pin->timed_timer_id == 0 ||
        pin->timed_timer_id != request.timer_id) {
        result.ok = true;
        return true;
    }

    digitalWrite(pin->number, pin->timed_final_value ? HIGH : LOW);
    pin->value = pin->timed_final_value;

    Event event{};
    event.request_id = pin->timed_request_id;
    event.pin = pin->number;
    event.value = static_cast<int>(pin->value);

    pin->timed_timer_id = 0;
    pin->timed_request_id = 0;
    pin->timed_final_value = 0;

    _postEvent(event);
    result.ok = true;
    return true;
}

// ── FreeRTOS task ────────────────────────────────────────────────────────

void GpioController::_taskEntry(void* pv) {
    static_cast<GpioController*>(pv)->_runTask();
}

void GpioController::_runTask() {
    Request request;
    for (;;) {
        if (!_requestQueue) {
            vTaskDelay(pdMS_TO_TICKS(100));
            continue;
        }
        if (xQueueReceive(_requestQueue, &request, portMAX_DELAY) != pdTRUE) {
            continue;
        }

        Result result{};
        result.request_id = request.request_id;
        const bool ok = _handleRequest(request, result);
        result.ok = ok;

        if (request.request_id != 0 && request.op != Op::FinalTimed) {
            if (xQueueSend(_resultQueue, &result, 0) != pdTRUE) {
                Serial.println("GpioController: result queue full");
            }
        }
    }
}

void GpioController::_timedCallback(uint32_t timer_id, void* context) {
    TimedContext* ctx = static_cast<TimedContext*>(context);
    if (!ctx || !ctx->owner) return;

    GpioController* self = ctx->owner;
    const uint8_t index = ctx->index;
    if (index >= MAX_PINS) return;

    Request request{};
    request.request_id = 0;
    request.op = Op::FinalTimed;
    request.pin = self->_pins[index].number;
    request.timer_id = timer_id;

    if (xQueueSend(self->_requestQueue, &request, 0) != pdTRUE) {
        Serial.printf("GpioController: final queue full for timer %lu\n",
                      (unsigned long)timer_id);
    }
}
