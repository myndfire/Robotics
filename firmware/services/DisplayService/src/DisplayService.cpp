#include "DisplayService.h"

/*
 * DisplayService.cpp — four-line OLED service over DisplayController.
 *
 * Each Line::text() posts to the driver's own per-line queue (postLine);
 * one render task drains the queue set via processNext().  See the header
 * for the layout, fonts and threading contract.
 */

namespace {
const char* BLANK = "";
}

DisplayService::Line::Line(DisplayService* owner, uint8_t index)
    : _owner(owner), _index(index) {}

DisplayService::DisplayService(uint8_t sda, uint8_t scl,
                               uint8_t addr, uint8_t height)
    : _display(sda, scl, addr, height,
               (uint8_t)(height >= LINES * DisplayController::LINE_HEIGHT
                             ? height / LINES
                             : DisplayController::LINE_HEIGHT)),
      _sda(sda),
      _scl(scl),
      _mutex(nullptr),
      _task(nullptr),
      _lines{Line(this, 0), Line(this, 1), Line(this, 2), Line(this, 3)}
{
    for (uint8_t i = 0; i < LINES; i++) {
        _state[i].text[0] = '\0';
        _state[i].font    = Font::Medium;
        _state[i].visible = true;
        _state[i].scroll  = false;
    }
}

DisplayService::~DisplayService() {
    if (_task) {
        vTaskDelete(_task);
        _task = nullptr;
    }
    if (_mutex) {
        vSemaphoreDelete(_mutex);
        _mutex = nullptr;
    }
}

bool DisplayService::begin() {
    _display.begin();

    _mutex = xSemaphoreCreateMutex();
    if (!_mutex) {
        Serial.println("DisplayService: mutex creation failed");
        return false;
    }

    // Default style is Medium on every line; the driver starts with 5x7.
    for (uint8_t i = 0; i < LINES; i++) {
        _applyFont(i);
    }

    const BaseType_t created = xTaskCreatePinnedToCore(
        _taskEntry, "display_service", TASK_STACK, this,
        TASK_PRIO, &_task, TASK_CORE);
    if (created != pdPASS) {
        _task = nullptr;
        Serial.println("DisplayService: task creation failed");
        return false;
    }

    Serial.println("DisplayService: started");
    return true;
}

DisplayService::Line& DisplayService::line(uint8_t index) {
    return _lines[index < LINES ? index : LINES - 1];
}

void DisplayService::_taskEntry(void* self) {
    static_cast<DisplayService*>(self)->_renderLoop();
}

void DisplayService::_renderLoop() {
    for (;;) {
        _display.processNext(portMAX_DELAY);
    }
}

const uint8_t* DisplayService::_fontFor(Font font) const {
    const bool tall = _display.getLineHeight() > DisplayController::LINE_HEIGHT;
    if (tall) {
        switch (font) {
            case Font::Small: return u8g2_font_helvR08_tf;
            case Font::Large: return u8g2_font_helvB10_tf;
            case Font::Medium:
            default:          return u8g2_font_helvB08_tf;
        }
    }
    switch (font) {
        case Font::Small: return u8g2_font_5x7_tf;
        case Font::Large:
        case Font::Medium:
        default:          return u8g2_font_5x8_tf;
    }
}

void DisplayService::_applyFont(uint8_t index) {
    _display.setFont(index, _fontFor(_state[index].font));
}

bool DisplayService::_post(uint8_t index, const char* text, TickType_t timeout) {
    return _display.postLine(index, text ? text : BLANK, timeout);
}

bool DisplayService::_postCurrent(uint8_t index, TickType_t timeout) {
    if (!_state[index].visible) {
        return _post(index, BLANK, timeout);
    }
    return _post(index, _state[index].text, timeout);
}

// ── Line handles ─────────────────────────────────────────────────────

bool DisplayService::Line::text(const char* fmt, ...) {
    if (!_owner || !fmt) return false;

    char buffer[DisplayController::TEXT_BUFFER_SIZE];
    va_list args;
    va_start(args, fmt);
    vsnprintf(buffer, sizeof(buffer), fmt, args);
    va_end(args);

    DisplayService* owner = _owner;
    if (owner->_mutex) xSemaphoreTake(owner->_mutex, portMAX_DELAY);
    strncpy(owner->_state[_index].text, buffer,
            sizeof(owner->_state[_index].text) - 1);
    owner->_state[_index].text[sizeof(owner->_state[_index].text) - 1] = '\0';
    // Wait for the render task to drain a full queue; a frame takes ~25 ms,
    // so the short property timeout can drop updates.
    const bool posted = owner->_postCurrent(_index, TEXT_POST_TIMEOUT);
    if (owner->_mutex) xSemaphoreGive(owner->_mutex);
    return posted;
}

void DisplayService::Line::clear() {
    if (!_owner) return;

    DisplayService* owner = _owner;
    if (owner->_mutex) xSemaphoreTake(owner->_mutex, portMAX_DELAY);
    owner->_state[_index].text[0] = '\0';
    owner->_post(_index, BLANK, 0);
    if (owner->_mutex) xSemaphoreGive(owner->_mutex);
}

void DisplayService::Line::setFont(Font font) {
    if (!_owner) return;

    DisplayService* owner = _owner;
    if (owner->_mutex) xSemaphoreTake(owner->_mutex, portMAX_DELAY);
    owner->_state[_index].font = font;
    owner->_applyFont(_index);
    owner->_postCurrent(_index, PROPERTY_POST_TIMEOUT);
    if (owner->_mutex) xSemaphoreGive(owner->_mutex);
}

void DisplayService::Line::setVisible(bool visible) {
    if (!_owner) return;

    DisplayService* owner = _owner;
    if (owner->_mutex) xSemaphoreTake(owner->_mutex, portMAX_DELAY);
    owner->_state[_index].visible = visible;
    owner->_postCurrent(_index, PROPERTY_POST_TIMEOUT);
    if (owner->_mutex) xSemaphoreGive(owner->_mutex);
}

void DisplayService::Line::setScroll(bool enabled, uint16_t msPerStep) {
    if (!_owner) return;

    DisplayService* owner = _owner;
    if (owner->_mutex) xSemaphoreTake(owner->_mutex, portMAX_DELAY);
    owner->_state[_index].scroll = enabled;
    owner->_display.setScrollSpeed(_index, msPerStep);
    owner->_display.setScrollEnabled(_index, enabled);
    owner->_postCurrent(_index, PROPERTY_POST_TIMEOUT);
    if (owner->_mutex) xSemaphoreGive(owner->_mutex);
}
