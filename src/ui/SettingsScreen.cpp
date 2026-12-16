#include "SettingsScreen.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>

#include "Theme.h"
#include "mesh/DeviceRole.h"
#include "mesh/LoraRegions.h"
#include "mesh/ModemPresets.h"

namespace cardmesh::ui {

namespace {

struct FieldSpec {
    const char* label;
    SettingsFieldKind kind;
    // Non-null => a section header with this text is inserted into the
    // tab's list immediately before this row. Grouping is purely cosmetic
    // (see SettingsScreen::build()); it does not change selectedIndex_/
    // rowContainers_ indexing, which stays a flat 0..kSettingsFieldCount-1
    // range.
    const char* sectionHeader;
    // Which tab's list this row is added to -- see SettingsTab.
    SettingsTab tab;
};

constexpr FieldSpec kFieldSpecs[kSettingsFieldCount] = {
    {"Auto-update", SettingsFieldKind::Toggle, nullptr, SettingsTab::General},
    {"Home = icon grid (next boot)", SettingsFieldKind::Toggle, nullptr, SettingsTab::General},
    {"Version", SettingsFieldKind::Info, nullptr, SettingsTab::General},
    {"Update", SettingsFieldKind::Action, nullptr, SettingsTab::General},
    {"Server", SettingsFieldKind::Text, nullptr, SettingsTab::MeshMonitor},
    {"Port", SettingsFieldKind::IntText, nullptr, SettingsTab::MeshMonitor},
    {"HTTPS", SettingsFieldKind::Toggle, nullptr, SettingsTab::MeshMonitor},
    {"Token", SettingsFieldKind::MaskedText, nullptr, SettingsTab::MeshMonitor},
    {"Tile server", SettingsFieldKind::Text, nullptr, SettingsTab::MeshMonitor},
    {"Enabled", SettingsFieldKind::Toggle, nullptr, SettingsTab::Meshtastic},
    {"Short name", SettingsFieldKind::Text, nullptr, SettingsTab::Meshtastic},
    {"Long name", SettingsFieldKind::Text, nullptr, SettingsTab::Meshtastic},
    {"Node #", SettingsFieldKind::Info, "Status", SettingsTab::Meshtastic},
    {"Status", SettingsFieldKind::Info, nullptr, SettingsTab::Meshtastic},
    // Region and Device role are shared by both direct backends (MeshCore
    // maps the same loraRegion to its own presets where one exists, see
    // MeshCoreWorker::meshCoreRegionPreset, and relays under the same
    // deviceRole as Meshtastic) but both rows live under the Meshtastic tab
    // rather than a separate shared one, to avoid a near-empty extra tab.
    // ModemPreset is Meshtastic-only -- MeshCoreWorker still hardcodes its
    // own fixed RF preset per region (see MeshCoreWorker::run()), it just
    // doesn't have a user-selectable BW/SF/CR concept at all.
    {"Region", SettingsFieldKind::Cycle, "Radio", SettingsTab::Meshtastic},
    {"Device role", SettingsFieldKind::Cycle, nullptr, SettingsTab::Meshtastic},
    {"Preset", SettingsFieldKind::Cycle, nullptr, SettingsTab::Meshtastic},
    {"Hop limit", SettingsFieldKind::IntText, nullptr, SettingsTab::Meshtastic},
    {"Fixed position", SettingsFieldKind::Toggle, "Position", SettingsTab::Meshtastic},
    {"Latitude", SettingsFieldKind::Text, nullptr, SettingsTab::Meshtastic},
    {"Longitude", SettingsFieldKind::Text, nullptr, SettingsTab::Meshtastic},
    {"Enabled", SettingsFieldKind::Toggle, nullptr, SettingsTab::MeshCore},
    {"Name", SettingsFieldKind::Text, nullptr, SettingsTab::MeshCore},
    {"Auto advert", SettingsFieldKind::Toggle, nullptr, SettingsTab::MeshCore},
    {"Node #", SettingsFieldKind::Info, "Status", SettingsTab::MeshCore},
    {"Status", SettingsFieldKind::Info, nullptr, SettingsTab::MeshCore},
};

constexpr const char* kTabNames[kSettingsTabCount] = {"General", "Meshtastic", "MeshCore", "MeshMonitor"};

// Matches the real F/X/Z/C/Enter/B bindings EvdevKeyboard actually emits
// (see its own case labels) -- compound badges like "F/X" name the pair of
// real keys that share one described action, same convention as the
// reference mockup this screen's layout was modeled on.
constexpr std::array<FooterItem, kFooterItemCount> kBrowsingFooterItems = {{
    {"F/X", nullptr, "Sel"},
    {"Enter", nullptr, "Chg"},
    {"Z/C", nullptr, "Tab"},
    {"B", nullptr, "Back"},
    {},
}};

// While composing a text edit, Z/C/B fall back to plain text input (see
// ui_main.cpp's composing branch) -- only Enter/Esc still do something, so
// the other slots go blank rather than showing an inactive binding.
constexpr std::array<FooterItem, kFooterItemCount> kEditingFooterItems = {{
    {"Enter", nullptr, "Save"},
    {"Esc", nullptr, "Cancel"},
    {},
    {},
    {},
}};

std::string maskToken(const std::string& token) {
    if (token.empty()) {
        return "(not set)";
    }
    return "\xE2\x80\xA2\xE2\x80\xA2\xE2\x80\xA2\xE2\x80\xA2";  // bullet x4, UTF-8
}

std::string formatNodeNum(std::uint32_t nodeNum) {
    if (nodeNum == 0) {
        return "(not generated yet)";
    }
    char buf[12];
    std::snprintf(buf, sizeof(buf), "!%08x", nodeNum);
    return buf;
}

std::string valueText(const storage::AppSettings& settings, std::size_t index) {
    switch (static_cast<SettingsField>(index)) {
        case SettingsField::Server:
            return settings.server.empty() ? "(not set)" : settings.server;
        case SettingsField::Port: {
            char buf[16];
            std::snprintf(buf, sizeof(buf), "%d", settings.port);
            return buf;
        }
        case SettingsField::Https:
            return settings.https ? "ON" : "OFF";
        case SettingsField::Token:
            return maskToken(settings.apiToken);
        case SettingsField::TileServer:
            return settings.tileServerTemplate;
        case SettingsField::OwnerShortName:
            return settings.ownerShortName;
        case SettingsField::OwnerLongName:
            return settings.ownerLongName;
        case SettingsField::MeshCoreDeviceName:
            return settings.meshCoreDeviceName;
        case SettingsField::AutoUpdate:
            return settings.autoUpdateCheck ? "ON" : "OFF";
        case SettingsField::HomeIsDashboard:
            return settings.homeScreenIsDashboard ? "OFF" : "ON";
        case SettingsField::MeshtasticEnabled:
            return settings.meshtasticEnabled ? "ON" : "OFF";
        case SettingsField::MeshCoreEnabled:
            return settings.meshCoreEnabled ? "ON" : "OFF";
        case SettingsField::MeshCoreAutoAdvert:
            return settings.meshCoreAutoAdvert ? "ON" : "OFF";
        case SettingsField::MeshtasticNode:
        case SettingsField::MeshCoreNode:
            return formatNodeNum(settings.loraNodeNum);
        case SettingsField::LoraRegion:
            return cardmesh::mesh::loraRegionDisplayName(settings.loraRegion);
        case SettingsField::DeviceRole:
            return cardmesh::mesh::deviceRoleDisplayName(settings.deviceRole);
        case SettingsField::ModemPreset:
            return cardmesh::mesh::modemPresetDisplayName(settings.modemPreset);
        case SettingsField::HopLimit: {
            char buf[8];
            std::snprintf(buf, sizeof(buf), "%d", settings.hopLimit);
            return buf;
        }
        case SettingsField::FixedPositionEnabled:
            return settings.fixedPositionEnabled ? "ON" : "OFF";
        case SettingsField::FixedLatitude: {
            char buf[32];
            std::snprintf(buf, sizeof(buf), "%.6f", settings.fixedLatitude);
            return buf;
        }
        case SettingsField::FixedLongitude: {
            char buf[32];
            std::snprintf(buf, sizeof(buf), "%.6f", settings.fixedLongitude);
            return buf;
        }
        case SettingsField::Version:
        case SettingsField::UpdateStatus:
        case SettingsField::MeshtasticStatus:
        case SettingsField::MeshCoreStatus:
            break;  // rendered from ui_main.cpp-supplied text instead, see renderValues()
        case SettingsField::Count:
            break;
    }
    return "";
}

// A single consistent left/right margin for header, list and status row --
// same convention as HomeScreen's kMargin.
constexpr int kMargin = 6;

}  // namespace

SettingsScreen::SettingsScreen() { build(); }

void SettingsScreen::build() {
    screen_ = lv_obj_create(nullptr);
    lv_obj_t* screen = screen_;
    lv_obj_set_style_bg_color(screen, lv_color_black(), 0);
    lv_obj_set_style_pad_all(screen, 0, 0);

    // Paged header ("< Meshtastic >") in place of the earlier lv_tabview
    // button row -- that cost a fixed 20px-tall row of 4 buttons, and
    // "MeshMonitor" alone didn't fit one of those four slots without
    // overflowing into its neighbor. A single current-tab name with Left/
    // Right chevrons has no such limit and reclaims the vertical space.
    // Now a shared component (see PagedHeader.h) -- every service screen
    // uses the same one.
    pagedHeader_ = std::make_unique<PagedHeader>(screen, kMargin, 2);

    // Top-right status readout: shared component, see StatusRow.h -- same
    // real clock/battery/Bluetooth/WiFi readout every other screen shows.
    statusRow_ = std::make_unique<StatusRow>(screen, kMargin, 4);

    // One lv_list per tab, all stacked in the same spot -- only the current
    // tab's list is ever unhidden (see selectTab()).
    for (std::size_t t = 0; t < kSettingsTabCount; t++) {
        lv_obj_t* list = lv_list_create(screen);
        lv_obj_set_size(list, 320 - 2 * kMargin, 100);
        lv_obj_align(list, LV_ALIGN_TOP_LEFT, kMargin, 20);
        theme::applyCardStyle(list);
        if (t != 0) {
            lv_obj_add_flag(list, LV_OBJ_FLAG_HIDDEN);
        }
        tabLists_[t] = list;
    }

    for (std::size_t i = 0; i < kSettingsFieldCount; i++) {
        const auto tabIndex = static_cast<std::size_t>(kFieldSpecs[i].tab);
        tabFieldIndices_[tabIndex].push_back(static_cast<int>(i));
        lv_obj_t* list = tabLists_[tabIndex];
        if (kFieldSpecs[i].sectionHeader != nullptr) {
            // Plain ASCII, not a Unicode em-dash: the device's compiled-in
            // Montserrat font subset has no glyph for U+2014 and renders it
            // as a missing-glyph box -- caught via tools/screenshot before
            // this ever reached the device.
            const std::string headerText = "-- " + std::string(kFieldSpecs[i].sectionHeader) + " --";
            lv_obj_t* header = lv_list_add_text(list, headerText.c_str());
            lv_obj_set_style_text_color(header, theme::accent(), 0);
            // The default theme paints every lv_list_add_text() row with its
            // own light-grey panel background (lv_theme_default.c's
            // lv_list_text_class handling) -- without this it shows as a
            // washed-out box behind each row, clashing with the card's own
            // dark fill.
            lv_obj_set_style_bg_opa(header, LV_OPA_TRANSP, 0);
        }

        // Each row is its own bordered container (name left, value right)
        // instead of a single "Label: value" text line -- matches the
        // reference mockup's two-column rows plus a bordered box around
        // the selected one, rather than just recoloring the text (see
        // updateSelectionHighlight()).
        lv_obj_t* row = lv_obj_create(list);
        lv_obj_set_width(row, LV_PCT(100));
        lv_obj_set_height(row, LV_SIZE_CONTENT);
        lv_obj_set_style_pad_hor(row, 4, 0);
        lv_obj_set_style_pad_ver(row, 2, 0);
        lv_obj_set_style_radius(row, 5, 0);
        // Same selected-card treatment as HomeScreen's tiles: a faint
        // accentDim() tint plus a solid accent() border, not a flat color
        // swap -- see updateSelectionHighlight().
        lv_obj_set_style_bg_color(row, theme::accentDim(), 0);
        lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(row, 0, 0);
        lv_obj_set_style_border_color(row, theme::accent(), 0);
        lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(row, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);
        rowContainers_[i] = row;

        rowNameLabels_[i] = lv_label_create(row);

        lv_obj_t* valueLabel = lv_label_create(row);
        lv_obj_set_style_text_color(valueLabel, theme::dim(), 0);
        // A long value (the tile server URL, a long node name, ...) would
        // otherwise overflow the row and visually collide with the row
        // above/below it -- fixed width + dot-truncation instead, same
        // pattern as LoraMessagesScreen's channelLabel_ (LONG_DOT needs an
        // explicit height too, not just width, to truncate instead of
        // wrapping). The full value is still visible/editable once Enter
        // opens it for editing (see editLabel_).
        lv_obj_set_width(valueLabel, 170);
        lv_obj_set_height(valueLabel, 16);
        lv_label_set_long_mode(valueLabel, LV_LABEL_LONG_DOT);
        lv_obj_set_style_text_align(valueLabel, LV_TEXT_ALIGN_RIGHT, 0);
        rowValueLabels_[i] = valueLabel;
    }

    editLabel_ = lv_label_create(screen);
    lv_label_set_text(editLabel_, "");
    lv_obj_set_style_text_color(editLabel_, lv_color_white(), 0);
    lv_obj_align(editLabel_, LV_ALIGN_TOP_LEFT, kMargin, 122);
    lv_obj_add_flag(editLabel_, LV_OBJ_FLAG_HIDDEN);

    footer_ = std::make_unique<Footer>(screen, kBrowsingFooterItems);

    selectTab(0);
}

void SettingsScreen::selectTab(int tabIndex) {
    lv_obj_add_flag(tabLists_[static_cast<std::size_t>(currentTab_)], LV_OBJ_FLAG_HIDDEN);
    currentTab_ = tabIndex;
    lv_obj_clear_flag(tabLists_[static_cast<std::size_t>(currentTab_)], LV_OBJ_FLAG_HIDDEN);
    pagedHeader_->setPageName(kTabNames[static_cast<std::size_t>(currentTab_)]);

    const auto& fields = tabFieldIndices_[static_cast<std::size_t>(currentTab_)];
    selectedIndex_ = fields.empty() ? 0 : fields.front();
    updateSelectionHighlight();
}

void SettingsScreen::nextTab() {
    selectTab((currentTab_ + 1) % static_cast<int>(kSettingsTabCount));
}

void SettingsScreen::prevTab() {
    selectTab((currentTab_ + static_cast<int>(kSettingsTabCount) - 1) % static_cast<int>(kSettingsTabCount));
}

void SettingsScreen::openTab(SettingsTab tab) { selectTab(static_cast<int>(tab)); }

void SettingsScreen::updateSelectionHighlight() {
    for (std::size_t i = 0; i < kSettingsFieldCount; i++) {
        const bool isSelected = (static_cast<int>(i) == selectedIndex_);
        const std::string nameText = std::string(isSelected ? "> " : "  ") + kFieldSpecs[i].label;
        lv_label_set_text(rowNameLabels_[i], nameText.c_str());
        lv_obj_set_style_text_color(rowNameLabels_[i], isSelected ? theme::accent() : lv_color_white(), 0);
        lv_obj_set_style_border_width(rowContainers_[i], isSelected ? 2 : 0, 0);
        lv_obj_set_style_bg_opa(rowContainers_[i], isSelected ? LV_OPA_20 : LV_OPA_TRANSP, 0);
    }
    // Tabs like Meshtastic hold more rows than the list's fixed height can
    // show at once -- without this, scrolling the selection past the
    // bottom row would highlight a row the user can no longer see.
    lv_obj_scroll_to_view(rowContainers_[static_cast<std::size_t>(selectedIndex_)], LV_ANIM_OFF);
}

void SettingsScreen::moveUp() {
    const auto& fields = tabFieldIndices_[static_cast<std::size_t>(currentTab_)];
    if (fields.empty()) {
        return;
    }
    const auto it = std::find(fields.begin(), fields.end(), selectedIndex_);
    const std::size_t pos = (it != fields.end()) ? static_cast<std::size_t>(it - fields.begin()) : 0;
    selectedIndex_ = fields[(pos + fields.size() - 1) % fields.size()];
    updateSelectionHighlight();
}

void SettingsScreen::moveDown() {
    const auto& fields = tabFieldIndices_[static_cast<std::size_t>(currentTab_)];
    if (fields.empty()) {
        return;
    }
    const auto it = std::find(fields.begin(), fields.end(), selectedIndex_);
    const std::size_t pos = (it != fields.end()) ? static_cast<std::size_t>(it - fields.begin()) : 0;
    selectedIndex_ = fields[(pos + 1) % fields.size()];
    updateSelectionHighlight();
}

void SettingsScreen::renderValues(const storage::AppSettings& settings) {
    for (std::size_t i = 0; i < kSettingsFieldCount; i++) {
        const auto field = static_cast<SettingsField>(i);
        std::string value;
        if (field == SettingsField::Version) {
            value = versionText_;
        } else if (field == SettingsField::UpdateStatus) {
            value = updateStatusText_;
        } else if (field == SettingsField::MeshtasticStatus) {
            value = meshtasticStatusText_;
        } else if (field == SettingsField::MeshCoreStatus) {
            value = meshCoreStatusText_;
        } else {
            value = valueText(settings, i);
        }
        lv_label_set_text(rowValueLabels_[i], value.c_str());
    }
    updateSelectionHighlight();
}

void SettingsScreen::setVersionText(const std::string& text) {
    versionText_ = text;
}

void SettingsScreen::setUpdateStatusText(const std::string& text) {
    updateStatusText_ = text;
}

void SettingsScreen::setMeshtasticStatusText(const std::string& text) {
    meshtasticStatusText_ = text;
}

void SettingsScreen::setMeshCoreStatusText(const std::string& text) {
    meshCoreStatusText_ = text;
}

void SettingsScreen::refresh() {
    statusRow_->refresh();
}

void SettingsScreen::setEditing(bool editing) {
    editing_ = editing;
    if (editing) {
        lv_obj_clear_flag(editLabel_, LV_OBJ_FLAG_HIDDEN);
        footer_->setItems(kEditingFooterItems);
    } else {
        lv_obj_add_flag(editLabel_, LV_OBJ_FLAG_HIDDEN);
        footer_->setItems(kBrowsingFooterItems);
    }
}

void SettingsScreen::setEditingText(const std::string& text) {
    const std::string display = "> " + text;
    lv_label_set_text(editLabel_, display.c_str());
}

SettingsFieldKind SettingsScreen::kindOf(SettingsField field) {
    return kFieldSpecs[static_cast<std::size_t>(field)].kind;
}

std::string SettingsScreen::editableValue(const storage::AppSettings& settings, SettingsField field) {
    if (field == SettingsField::Token) {
        return settings.apiToken;  // the real value, not maskToken()'s display form
    }
    return valueText(settings, static_cast<std::size_t>(field));
}

}  // namespace cardmesh::ui
