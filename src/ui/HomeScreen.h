#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <vector>

#include "StatusRow.h"
#include "lvgl.h"

namespace cardmesh::ui {

// Which tile is highlighted/selected on the Home icon grid, in left-to-right
// order (matches the tiles_ array index in HomeScreen.cpp).
enum class HomeTile { Meshtastic = 0, MeshCore = 1, MeshMonitor = 2, Settings = 3 };

constexpr int kHomeTileCount = 4;

// The app's icon-grid landing screen -- three tiles (Meshtastic, MeshCore,
// MeshMonitor), keyboard-navigable left/right with Enter to open one, each
// showing a lit/hollow badge for whether that protocol currently owns the
// radio/connection. See src/ui_main.cpp for the navigation wiring and the
// 'S' key that flips whether this or the Dashboard is home on next launch.
class HomeScreen {
public:
    HomeScreen();

    lv_obj_t* screenObj() const { return screen_; }

    void moveLeft();
    void moveRight();
    HomeTile selected() const { return static_cast<HomeTile>(selectedIndex_); }

    // Cheap no-op diffing like other screens' refresh() -- call every tick
    // while this screen is active.
    void refresh(bool meshtasticActive, bool meshCoreActive, bool meshMonitorActive);

    // Dims a protocol's tile (see storage::AppSettings::meshtasticEnabled/
    // meshCoreEnabled) -- purely visual here; ui_main.cpp is what actually
    // refuses to enter a disabled tile (StartCompose's Home-tile switch and
    // Dashboard's 'K' shortcut both check the setting directly, not this).
    // The cursor can still land on a disabled tile via moveLeft/moveRight
    // (it isn't skipped), it just dims to show Enter won't do anything.
    void setServiceEnabled(HomeTile tile, bool enabled);

private:
    void build();
    void updateSelectionHighlight();

    struct Tile {
        lv_obj_t* card = nullptr;
        // Settings (index 3) has no "owns the radio/connection" concept, so
        // it never gets a badge object at all -- stays null, see build().
        lv_obj_t* badge = nullptr;
        // Only set for tiles with a real logo asset (not Settings, which
        // has no official logo and uses a drawn gear glyph instead). Owns
        // the decoded PNG bytes that lv_image_dsc_t::data points into --
        // must outlive the lv_image object, see build().
        std::unique_ptr<std::vector<std::uint8_t>> logoBytes;
        std::unique_ptr<lv_image_dsc_t> logoDsc;
    };

    lv_obj_t* screen_ = nullptr;
    std::array<Tile, kHomeTileCount> tiles_;
    int selectedIndex_ = 0;
    bool lastActive_[kHomeTileCount] = {false, false, false, false};
    bool everRefreshed_ = false;

    // Top-right status row (clock/battery/Bluetooth/WiFi, all real sysfs
    // state) -- shared with every other screen, see StatusRow.h. refresh()
    // below just forwards to this on the same per-tick cadence.
    std::unique_ptr<StatusRow> statusRow_;
};

}  // namespace cardmesh::ui
