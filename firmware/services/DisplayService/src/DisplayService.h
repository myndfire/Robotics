#pragma once

#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>

#include <DisplayController.h>

/*
 * DisplayService — a fixed 4-line OLED screen that an app drives line by line.
 *
 * LAYERING
 * --------
 *   DisplayController (device driver)  I2C, U8g2, per-line queues, scrolling
 *   DisplayService    (this class)     four lines with text and style
 *
 * The service composes DisplayController and owns one render task.  Each
 * line is a handle whose text() call is posted to that line's own FreeRTOS
 * queue in the driver; there is no shared "whole screen" queue.  The render
 * task drains the driver's queue set with processNext() and performs the I2C
 * write.  Apps never touch U8g2, fonts or queues.
 *
 * LAYOUT
 * ------
 * Exactly four lines, split evenly:
 *   height 64 -> 16 px lines     height 32 -> 8 px lines
 *
 * Font sizes per line height (no U8g2 symbols in app code):
 *            Small        Medium       Large
 *   16 px    helvR08      helvB08      helvB10     (10 / 10 bold / 14 bold px)
 *   8 px     5x7          5x8          5x8
 *
 * USAGE
 * -----
 *   DisplayService display(41, 42, 0x3C, 64);
 *   display.begin();
 *   display.line(0).setFont(DisplayService::Font::Large);
 *   display.line(0).text("%s", wifi.ip().c_str());
 *   display.line(1).setFont(DisplayService::Font::Small);
 *   display.line(1).text("AP %s", apIp.c_str());
 *   display.line(3).setVisible(false);
 *
 * PROPERTIES
 * ----------
 *   setFont()     changes the line's font and reposts its cached text.
 *   setVisible()  false blanks the line through the queue but remembers the
 *                 text; true reposts it.
 *   setScroll()   enables horizontal marquee scrolling and reposts the line.
 *   clear()       blanks the line and forgets its text.
 *
 * Threading: setters are called from any task and are guarded by one mutex
 * in the service.  Property changes wait briefly (PROPERTY_POST_TIMEOUT) for
 * the line queue so a style change is not lost right after a text update.
 */

class DisplayService {
public:
    static const uint8_t LINES = 4;

    enum class Font : uint8_t {
        Small,
        Medium,
        Large,
    };

    class Line {
    public:
        // Format and post text to this line's queue. Returns false when the
        // queue did not accept the update within TEXT_POST_TIMEOUT.
        bool text(const char* fmt, ...)
            __attribute__((format(printf, 2, 3)));

        // Blank the line and forget its text.
        void clear();

        // Style of this line; the change is applied and the line repainted.
        void setFont(Font font);
        void setVisible(bool visible);
        void setScroll(bool enabled, uint16_t msPerStep = 250);

    private:
        friend class DisplayService;
        Line(DisplayService* owner, uint8_t index);
        DisplayService* _owner;
        uint8_t         _index;
    };

    DisplayService(uint8_t sda, uint8_t scl,
                   uint8_t addr = 0x3C, uint8_t height = 64);
    ~DisplayService();

    // Start the panel, the line queues and the render task.
    bool begin();

    // Handle to line 0..3 (out-of-range returns line 3? no: see below).
    Line& line(uint8_t index);

    uint8_t sdaPin() const { return _sda; }
    uint8_t sclPin() const { return _scl; }
    uint8_t lineHeight() const { return _display.getLineHeight(); }

private:
    static const uint16_t TASK_STACK = 4096;
    static const UBaseType_t TASK_PRIO = 1;
    static const BaseType_t TASK_CORE = 1;
    static const TickType_t PROPERTY_POST_TIMEOUT = pdMS_TO_TICKS(20);
    // One full 128x64 frame over 400 kHz I2C takes about 25 ms, so text
    // updates need room for the render task to drain a full depth-2 queue.
    static const TickType_t TEXT_POST_TIMEOUT = pdMS_TO_TICKS(250);

    struct LineState {
        char     text[DisplayController::TEXT_BUFFER_SIZE];
        Font     font;
        bool     visible;
        bool     scroll;
    };

    DisplayController _display;
    uint8_t           _sda;
    uint8_t           _scl;

    LineState         _state[LINES];
    SemaphoreHandle_t _mutex;
    TaskHandle_t      _task;
    Line              _lines[LINES];

    const uint8_t* _fontFor(Font font) const;

    bool _post(uint8_t index, const char* text, TickType_t timeout);
    bool _postCurrent(uint8_t index, TickType_t timeout);
    void _applyFont(uint8_t index);

    static void _taskEntry(void* self);
    void _renderLoop();
};
