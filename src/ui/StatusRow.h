#pragma once

#include <chrono>

#include "lvgl.h"

namespace cardmesh::ui {

// Reusable top-right status readout: clock, Bluetooth, WiFi, and battery
// (right-to-left), reading real hardware state (see hardware/
// HardwareStatus.h) -- not decorative placeholders. Originated on
// HomeScreen (see its git history); extracted here so every screen shows
// the identical, real readout instead of each hand-rolling its own copy.
//
// Mount once per screen as a direct child of that screen's root object;
// call refresh() every loop tick while that screen is active, same as
// HomeScreen::refresh() -- internally throttled to once a second, since
// that's all clock/battery/radio state actually change.
class StatusRow {
public:
    // marginRight/topY let a screen tuck this under its own top-margin
    // convention (HomeScreen/Dashboard use 7, Settings/messaging screens
    // use 6/8).
    StatusRow(lv_obj_t* parent, int marginRight, int topY);

    void refresh();

private:
    void update();

    lv_obj_t* clockLabel_ = nullptr;
    lv_obj_t* statusDivider_ = nullptr;
    lv_obj_t* batteryIcon_ = nullptr;
    lv_obj_t* btIcon_ = nullptr;
    lv_obj_t* wifiIcon_ = nullptr;
    int marginRight_;
    int topY_;
    std::chrono::steady_clock::time_point lastPollAt_{};
};

}  // namespace cardmesh::ui
