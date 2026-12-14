#pragma once

#include <Arduino.h>
#include <StorageController.h>
#include <functional>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/task.h>

#include "GpioScheduler.h"

/*
 * GpioController — GPIO backend for the HC00 HardwareControl service.
 *
 * Owns pin state, NVS persistence, and the GPIO task. It no longer exposes a
 * BLE service; HardwareControlModule routes JSON commands into this module.
 */
class GpioController {
public:
    static const uint8_t MAX_PINS = 5;

    enum class Op : uint8_t {
        Set,
        Get,
        SetMode,
        SetTimed,
        State,
        FinalTimed,
    };

    struct Request {
        uint32_t request_id{0};
        Op op{Op::State};
        uint8_t pin{0};
        int value{0};
        uint32_t duration_ms{0};
        int final_value{0};
        uint32_t timer_id{0};
        char mode[8]{0};
    };

    struct PinState {
        uint8_t pin{0};
        int value{0};
        uint8_t mode{0};
    };

    struct Result {
        uint32_t request_id{0};
        bool ok{false};
        char error[32]{0};
        bool has_value{false};
        int value{0};
        uint8_t pin_count{0};
        PinState pins[MAX_PINS];
    };

    struct Event {
        uint32_t request_id{0};
        uint8_t pin{0};
        int value{0};
    };

    GpioController();

    /*
     * Completion events for timed sets. The transport decides what to do with
     * them: ApiBLE queues them for a BLE notification, ApiHTTP may ignore or
     * log them. Default is a no-op, so a transport without notifications does
     * not have to invent a queue.
     */
    using EventHandler = std::function<void(const Event&)>;

    bool begin(GpioScheduler* scheduler, EventHandler onEvent = {});
    bool execute(const Request& request, Result& result, uint32_t timeout_ms);

    /* Prevent GPIO operations from touching a pin owned by another peripheral. */
    void reservePin(uint8_t pin);

private:
    static const uint8_t REQUEST_QUEUE_DEPTH = 16;
    // One bit per pin; GPIO numbers are 0-63 on this family, so the mask
    // never runs out before the board does.
    static const uint8_t MAX_GPIO_NUMBER = 63;
    static const uint8_t RESULT_QUEUE_DEPTH = 4;
    static const uint16_t TASK_STACK = 4096;
    static const uint8_t TASK_PRIO = 2;

    struct GpioPin {
        uint8_t number{0};
        uint8_t mode{0};  // 0=unconfigured, 1=output, 2=input, 3=analog
        uint16_t value{0};
        uint32_t timed_timer_id{0};
        uint32_t timed_request_id{0};
        uint8_t timed_final_value{0};
    };

    struct TimedContext {
        GpioController* owner{nullptr};
        uint8_t index{0};
    };

    bool _isReserved(uint8_t pin) const;

    StorageController _store;
    uint64_t _reservedMask{0};
    QueueHandle_t _requestQueue{nullptr};
    QueueHandle_t _resultQueue{nullptr};
    EventHandler _onEvent;
    TaskHandle_t _taskHandle{nullptr};
    GpioScheduler* _scheduler{nullptr};

    GpioPin _pins[MAX_PINS];
    uint8_t _pinCount{0};
    TimedContext _timedCtx[MAX_PINS];

    void _loadState();
    void _saveState();
    GpioPin* _findPin(uint8_t number);
    GpioPin* _getOrCreatePin(uint8_t number, uint8_t mode);
    int _pinIndex(GpioPin* pin);
    void _fillState(Result& result);
    void _cancelTimed(GpioPin* pin);
    void _postEvent(const Event& event);

    bool _handleRequest(const Request& request, Result& result);
    bool _handleSet(const Request& request, Result& result);
    bool _handleGet(const Request& request, Result& result);
    bool _handleSetMode(const Request& request, Result& result);
    bool _handleSetTimed(const Request& request, Result& result);
    bool _handleFinal(const Request& request, Result& result);

    static void _taskEntry(void* pv);
    void _runTask();
    static void _timedCallback(uint32_t timer_id, void* context);
};
