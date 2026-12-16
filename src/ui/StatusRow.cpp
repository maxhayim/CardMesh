#include "StatusRow.h"

#include <ctime>

#include "Theme.h"
#include "hardware/HardwareStatus.h"

namespace cardmesh::ui {

using cardmesh::hardware::BatteryStatus;
using cardmesh::hardware::BluetoothState;
using cardmesh::hardware::WifiState;
using cardmesh::hardware::readBatteryStatus;
using cardmesh::hardware::readBluetoothState;
using cardmesh::hardware::readWifiSignalPercent;
using cardmesh::hardware::readWifiState;

StatusRow::StatusRow(lv_obj_t* parent, int marginRight, int topY) : marginRight_(marginRight), topY_(topY) {
    clockLabel_ = lv_label_create(parent);
    lv_obj_set_style_text_color(clockLabel_, lv_color_white(), 0);

    statusDivider_ = lv_label_create(parent);
    lv_label_set_text(statusDivider_, "|");
    lv_obj_set_style_text_color(statusDivider_, theme::accent(), 0);

    batteryIcon_ = lv_label_create(parent);

    btIcon_ = lv_label_create(parent);
    lv_label_set_text(btIcon_, LV_SYMBOL_BLUETOOTH);
    lv_obj_set_style_text_color(btIcon_, lv_color_white(), 0);

    wifiIcon_ = lv_label_create(parent);
    lv_label_set_text(wifiIcon_, LV_SYMBOL_WIFI);
    lv_obj_set_style_text_color(wifiIcon_, theme::accent(), 0);

    update();
}

void StatusRow::update() {
    char clockBuf[8];
    const std::time_t now = std::time(nullptr);
    std::tm localNow{};
    localtime_r(&now, &localNow);
    std::strftime(clockBuf, sizeof(clockBuf), "%H:%M", &localNow);
    lv_label_set_text(clockLabel_, clockBuf);

    const BatteryStatus battery = readBatteryStatus();
    const char* batteryGlyph = LV_SYMBOL_BATTERY_EMPTY;
    lv_color_t batteryColor = theme::accent();
    if (battery.percent < 0) {
        // Unavailable (no battery sysfs entry found) -- dim(), not accent(),
        // so this can't be mistaken for a healthy/full battery at a glance.
        batteryGlyph = LV_SYMBOL_BATTERY_EMPTY;
        batteryColor = theme::dim();
    } else if (battery.chargingKnown && battery.charging) {
        batteryGlyph = LV_SYMBOL_CHARGE;
        batteryColor = theme::accent();
    } else if (battery.percent >= 80) {
        batteryGlyph = LV_SYMBOL_BATTERY_FULL;
    } else if (battery.percent >= 55) {
        batteryGlyph = LV_SYMBOL_BATTERY_3;
    } else if (battery.percent >= 30) {
        batteryGlyph = LV_SYMBOL_BATTERY_2;
    } else if (battery.percent >= 15) {
        batteryGlyph = LV_SYMBOL_BATTERY_1;
    } else {
        batteryGlyph = LV_SYMBOL_BATTERY_EMPTY;
        batteryColor = theme::warn();
    }
    lv_label_set_text(batteryIcon_, batteryGlyph);
    lv_obj_set_style_text_color(batteryIcon_, batteryColor, 0);

    // WiFi: accent() + (if available) actual signal percent when connected.
    // dim() at reduced opacity distinguishes "hardware present but not
    // connected" from "no wifi hardware found at all" -- previously
    // indistinguishable since the read result was discarded entirely.
    const WifiState wifiState = readWifiState();
    std::string wifiText = LV_SYMBOL_WIFI;
    lv_color_t wifiColor = theme::dim();
    lv_opa_t wifiOpa = LV_OPA_COVER;
    if (wifiState == WifiState::Connected) {
        wifiColor = theme::accent();
        const int signal = readWifiSignalPercent();
        if (signal >= 0) {
            wifiText += " " + std::to_string(signal) + "%";
        }
    } else if (wifiState == WifiState::Disconnected) {
        wifiColor = theme::dim();
    } else {
        wifiColor = theme::dim();
        wifiOpa = LV_OPA_50;
    }
    lv_label_set_text(wifiIcon_, wifiText.c_str());
    lv_obj_set_style_text_color(wifiIcon_, wifiColor, 0);
    lv_obj_set_style_text_opa(wifiIcon_, wifiOpa, 0);

    // Bluetooth: white when enabled, dim() for disabled/unavailable. This
    // is adapter state only (rfkill), not a Meshtastic/MeshCore connection
    // -- see readBluetoothState()'s comment for why an actual
    // paired-connection indicator isn't implemented here.
    const BluetoothState btState = readBluetoothState();
    lv_color_t btColor = lv_color_white();
    lv_opa_t btOpa = LV_OPA_COVER;
    if (btState == BluetoothState::Disabled) {
        btColor = theme::dim();
    } else if (btState == BluetoothState::Unavailable) {
        btColor = theme::dim();
        btOpa = LV_OPA_50;
    }
    lv_obj_set_style_text_color(btIcon_, btColor, 0);
    lv_obj_set_style_text_opa(btIcon_, btOpa, 0);

    // Re-chain right-to-left: lv_obj_align_to is a one-shot position, not a
    // live constraint, and every label above may have just changed width
    // (the clock's "9:05" vs "13:00", the battery glyph switching levels,
    // the wifi label gaining/losing a signal-percent suffix).
    lv_obj_align(clockLabel_, LV_ALIGN_TOP_RIGHT, -marginRight_, topY_);
    lv_obj_align_to(statusDivider_, clockLabel_, LV_ALIGN_OUT_LEFT_MID, -6, 0);
    lv_obj_align_to(batteryIcon_, statusDivider_, LV_ALIGN_OUT_LEFT_MID, -6, 0);
    lv_obj_align_to(btIcon_, batteryIcon_, LV_ALIGN_OUT_LEFT_MID, -8, 0);
    lv_obj_align_to(wifiIcon_, btIcon_, LV_ALIGN_OUT_LEFT_MID, -8, 0);
}

void StatusRow::refresh() {
    const auto now = std::chrono::steady_clock::now();
    if (now - lastPollAt_ < std::chrono::seconds(1)) {
        return;
    }
    lastPollAt_ = now;
    update();
}

}  // namespace cardmesh::ui
