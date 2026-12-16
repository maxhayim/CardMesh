#pragma once

#include <array>
#include <memory>
#include <string>
#include <vector>

#include "Footer.h"
#include "PagedHeader.h"
#include "StatusRow.h"
#include "lvgl.h"
#include "storage/Settings.h"

namespace cardmesh::ui {

// Info: display-only, Enter does nothing. Action: Enter triggers a
// ui_main.cpp-owned side effect (checking/installing an update) instead of
// editing a cardmesh::storage::AppSettings field. Cycle: like Toggle, but
// Enter advances through more than two fixed values (e.g. LoraRegion)
// instead of just flipping a bool.
enum class SettingsFieldKind { Text, MaskedText, IntText, Toggle, Cycle, Info, Action };

// Fixed field order -- ui_main.cpp's commitSettingsField() switches on
// these same names, so keep the two in sync (the numeric order matters only
// for which section a field's row lands in, grouped via SettingsScreen.cpp's
// kFieldSpecs; see also addSectionHeader there).
enum class SettingsField {
    // General
    AutoUpdate = 0,
    HomeIsDashboard,
    Version,
    UpdateStatus,
    // MeshMonitor (REST connection + map tiles)
    Server,
    Port,
    Https,
    Token,
    TileServer,
    // Meshtastic. MeshtasticEnabled is a master on/off for the whole
    // protocol being reachable at all (see storage::AppSettings::
    // meshtasticEnabled) -- separate from Status below, which just reports
    // whether the (enabled) protocol's worker happens to be running right
    // now. Owner name (short/long pair) is sent in a NodeInfo broadcast,
    // see storage::AppSettings::ownerShortName/ownerLongName.
    MeshtasticEnabled,
    OwnerShortName,
    OwnerLongName,
    // Meshtastic / MeshCore: both share CardMesh's single direct-LoRa node
    // identity (settings.loraNodeNum) since they time-share one physical
    // radio -- see MeshtasticWorker.h -- so the same node number shows in
    // both sections; only the running/active status differs per protocol.
    MeshtasticNode,
    MeshtasticStatus,
    LoraRegion,
    // Shared by both direct backends (see storage::AppSettings::deviceRole)
    // -- whether this node only sends/receives its own traffic (Client) or
    // also relays other nodes' packets (Router/Repeater). Listed here
    // rather than duplicated in the MeshCore section below.
    DeviceRole,
    ModemPreset,
    // Hop limit (storage::AppSettings::hopLimit) and fixed position
    // (fixedPositionEnabled/fixedLatitude/fixedLongitude) are Meshtastic-
    // only -- MeshCore's packet format has no hop-limit field, and position
    // broadcast reuses Meshtastic's own Position portnum (see
    // MeshtasticWorker::sendPosition). No GPS on this hardware, so this is
    // a manually-entered position (real Meshtastic's "Fixed Position" mode
    // for GPS-less nodes), not a live reading.
    HopLimit,
    FixedPositionEnabled,
    FixedLatitude,
    FixedLongitude,
    // MeshCore. Same MeshCoreEnabled/Status split as Meshtastic above. See
    // storage::AppSettings::meshCoreDeviceName/meshCoreAutoAdvert.
    MeshCoreEnabled,
    MeshCoreDeviceName,
    MeshCoreAutoAdvert,
    MeshCoreNode,
    MeshCoreStatus,
    Count,
};

constexpr std::size_t kSettingsFieldCount = static_cast<std::size_t>(SettingsField::Count);

// Every field above belongs to exactly one tab (see kFieldSpecs in
// SettingsScreen.cpp) -- this is purely a presentation grouping, not a new
// persisted concept, so it lives only here and in SettingsScreen.cpp.
enum class SettingsTab { General = 0, Meshtastic, MeshCore, MeshMonitor, Count };

constexpr std::size_t kSettingsTabCount = static_cast<std::size_t>(SettingsTab::Count);

// On-device editor for connection config and app-level toggles -- the
// first-run setup previously only possible by hand-editing config.json
// over SSH (see storage::Settings). Navigate rows with Up/Down, Enter to
// edit a text field or flip a toggle immediately; composing a text edit is
// driven externally by ui_main.cpp, same pattern as the message screens.
class SettingsScreen {
public:
    SettingsScreen();

    lv_obj_t* screenObj() const { return screen_; }

    // Moves within the active tab's own rows only (wraps at that tab's
    // ends) -- crossing a tab boundary is always an explicit nextTab()/
    // prevTab(), never a side effect of scrolling past the last row.
    void moveUp();
    void moveDown();
    SettingsField selected() const { return static_cast<SettingsField>(selectedIndex_); }

    // Switches the active tab (wraps around); selects that tab's first row.
    // Driven by ui_main.cpp's Left/Right (PanLeft/PanRight) handling while
    // the Settings screen is active, same keys Map/Home already use for
    // their own left/right navigation.
    void nextTab();
    void prevTab();

    // Jumps straight to a specific tab -- used by ui_main.cpp's 'S' shortcut
    // from a service screen (e.g. Meshtastic's LoraMessagesScreen) so it
    // lands on that service's own tab instead of wherever Settings' tab
    // cursor was last left.
    void openTab(SettingsTab tab);

    // Re-renders every row's displayed value from the given settings.
    void renderValues(const storage::AppSettings& settings);

    // Whether the selected field is a toggle (Enter flips it immediately)
    // or a text field (Enter starts editing it) -- lets ui_main.cpp decide
    // without duplicating SettingsScreen.cpp's field table.
    static SettingsFieldKind kindOf(SettingsField field);

    // Current displayed value for a text-kind field, as the starting point
    // for an edit (Token returns the REAL value, not the masked display).
    static std::string editableValue(const storage::AppSettings& settings, SettingsField field);

    // Shows/hides the edit line while editing the selected field's value.
    void setEditing(bool editing);
    void setEditingText(const std::string& text);

    // The About section's two rows -- owned by ui_main.cpp (kVersion and
    // UpdateModel respectively), since SettingsScreen otherwise only knows
    // about cardmesh::storage::AppSettings. Call setUpdateStatusText() every
    // loop iteration same as DashboardScreen's updateStatusLine; it's cheap
    // (a string compare) and the status can change asynchronously from the
    // update worker thread at any time while Settings is open.
    void setVersionText(const std::string& text);
    void setUpdateStatusText(const std::string& text);

    // Meshtastic/MeshCore sections' "Status" row -- owned by ui_main.cpp
    // (MeshtasticWorker::isRunning()/MeshCoreWorker::isRunning()), same
    // reasoning as setVersionText() above.
    void setMeshtasticStatusText(const std::string& text);
    void setMeshCoreStatusText(const std::string& text);

    // Polls the shared top-right status row (clock/battery/Bluetooth/WiFi,
    // see StatusRow.h) -- ui_main.cpp calls this every loop tick while
    // Settings is active, same as HomeScreen::refresh().
    void refresh();

private:
    void build();
    void updateSelectionHighlight();
    void selectTab(int tabIndex);

    lv_obj_t* screen_ = nullptr;
    lv_obj_t* editLabel_ = nullptr;
    std::unique_ptr<PagedHeader> pagedHeader_;
    std::unique_ptr<StatusRow> statusRow_;
    std::array<lv_obj_t*, kSettingsTabCount> tabLists_{};
    std::array<lv_obj_t*, kSettingsFieldCount> rowContainers_{};
    std::array<lv_obj_t*, kSettingsFieldCount> rowNameLabels_{};
    std::array<lv_obj_t*, kSettingsFieldCount> rowValueLabels_{};
    std::unique_ptr<Footer> footer_;

    // Field indices belonging to each tab, in display order -- computed
    // once in build() from kFieldSpecs so moveUp/moveDown/nextTab/prevTab
    // don't need to re-derive it on every key press.
    std::array<std::vector<int>, kSettingsTabCount> tabFieldIndices_;

    int currentTab_ = 0;
    int selectedIndex_ = 0;
    bool editing_ = false;
    std::string versionText_ = "--";
    std::string updateStatusText_ = "--";
    std::string meshtasticStatusText_ = "--";
    std::string meshCoreStatusText_ = "--";
};

}  // namespace cardmesh::ui
