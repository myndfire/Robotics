/*
 * MessageQueue.h — fixed-capacity FreeRTOS queue that carries plain values.
 *
 * ApiHTTP uses one queue to hand destructive commands (reboot, Wi-Fi reset)
 * from the HTTP handler to SystemService's worker task, so the HTTP response
 * is written before the chip restarts.
 *
 * Why the static_assert: elements are copied byte for byte by FreeRTOS. A type
 * with a destructor (String, std::function, a container) would be copied
 * without its ownership rules and could be freed twice. Use a fixed-size
 * char[] field inside a plain struct instead of a String.
 *
 * Usage:
 *   struct Command { uint8_t kind; char note[8]; };
 *   MessageQueue<Command> queue;
 *   queue.begin(4);
 *   queue.push(cmd);                  // wait = 0: false when full
 *   Command out;
 *   queue.pop(out, portMAX_DELAY);    // worker blocks here
 */

#pragma once

#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <type_traits>

namespace esp32_firmware_apps_apihttp {

template <typename T>
class MessageQueue {
    static_assert(std::is_trivially_copyable<T>::value,
                  "MessageQueue<T> carries POD messages; use fixed-size char[] fields");

public:
    MessageQueue() = default;
    MessageQueue(const MessageQueue&) = delete;
    MessageQueue& operator=(const MessageQueue&) = delete;

    /*
     * Create the queue with a fixed number of slots. Call once, during setup.
     * Returns false when FreeRTOS could not allocate the queue.
     */
    bool begin(UBaseType_t depth) {
        if (_queue) return true;
        if (depth == 0) return false;
        _queue = xQueueCreate(depth, sizeof(T));
        return _queue != nullptr;
    }

    /*
     * Add one value.
     *
     * wait — how long to block when the queue is full. Production code on an
     *        HTTP path should pass 0 and treat false as "busy".
     *
     * Returns false when the queue is full or not created.
     */
    bool push(const T& value, TickType_t wait = 0) {
        if (!_queue) return false;
        return xQueueSend(_queue, &value, wait) == pdTRUE;
    }

    /*
     * Remove one value, blocking up to wait. Returns false on timeout or when
     * the queue is not created. Only worker tasks should block here.
     */
    bool pop(T& out, TickType_t wait = portMAX_DELAY) {
        if (!_queue) return false;
        return xQueueReceive(_queue, &out, wait) == pdTRUE;
    }

    /*
     * Read the front value without removing it. Returns false when empty.
     */
    bool peek(T& out, TickType_t wait = 0) const {
        if (!_queue) return false;
        return xQueuePeek(_queue, &out, wait) == pdTRUE;
    }

    /* Number of values currently waiting. */
    UBaseType_t size() const {
        return _queue ? uxQueueMessagesWaiting(_queue) : 0;
    }

    /* Drop every waiting value. */
    void clear() {
        if (_queue) xQueueReset(_queue);
    }

private:
    QueueHandle_t _queue{nullptr};
};

} // namespace esp32_firmware_apps_apihttp
