/*
 * DisplayAdapter.cpp — DisplayService configured from board.h.
 */

#include "board/esp32-s3-cam/DisplayAdapter.h"

#include <board.h>

namespace esp32_firmware_apps_apihttp {

namespace {

DisplayService::Font toServiceFont(DisplayFont font) {
    switch (font) {
        case DisplayFont::Small:  return DisplayService::Font::Small;
        case DisplayFont::Large:  return DisplayService::Font::Large;
        case DisplayFont::Medium:
        default:                  return DisplayService::Font::Medium;
    }
}

} // namespace

DisplayAdapter::DisplayAdapter()
    : _display(board_profile::DISPLAY_SDA, board_profile::DISPLAY_SCL,
               board_profile::DISPLAY_ADDRESS, board_profile::DISPLAY_HEIGHT) {}

bool DisplayAdapter::begin() {
    return _display.begin();
}

bool DisplayAdapter::text(uint8_t line, const char* value) {
    if (line >= LINES) return false;
    return _display.line(line).text("%s", value ? value : "");
}

void DisplayAdapter::setFont(uint8_t line, DisplayFont font) {
    if (line >= LINES) return;
    _display.line(line).setFont(toServiceFont(font));
}

void DisplayAdapter::setVisible(uint8_t line, bool visible) {
    if (line >= LINES) return;
    _display.line(line).setVisible(visible);
}

void DisplayAdapter::clear(uint8_t line) {
    if (line >= LINES) return;
    _display.line(line).clear();
}

} // namespace esp32_firmware_apps_apihttp
