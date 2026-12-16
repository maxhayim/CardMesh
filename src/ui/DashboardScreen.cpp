#include "DashboardScreen.h"

#include <array>
#include <cstdio>

#include "EmojiFont.h"
#include "Theme.h"

namespace cardmesh::ui {

namespace {

void setValueText(lv_obj_t* label, int value) {
    char buf[16];
    std::snprintf(buf, sizeof(buf), "%d", value);
    lv_label_set_text(label, buf);
}

// Matches the real R/M/T/K/S bindings EvdevKeyboard emits (see its own case
// labels) -- same bordered-Footer treatment as every other screen. Quit
// ('Q') is left off: only 5 slots exist and the "Hold ESC for 3s to exit"
// toast (see ui_main.cpp) already covers that path globally.
//
// Refresh/Settings drop their icon (unlike Map/Text): badge+icon+full word
// didn't fit a fixed ~61px segment and clipped against the divider/rounded
// edge (caught via tools/screenshot) -- same rule LoraMessagesScreen's
// "Write" item already documents, badge+label alone already says enough.
constexpr std::array<FooterItem, kFooterItemCount> kFooterItems = {{
    {"R", nullptr, "Refresh"},
    {"M", LV_SYMBOL_GPS, "Map"},
    {"T", LV_SYMBOL_ENVELOPE, "Text"},
    {"K", nullptr, "Kore"},
    {"S", nullptr, "Settings"},
}};

}  // namespace

DashboardScreen::DashboardScreen(DashboardModel& model) : model_(model) { build(); }

DashboardScreen::~DashboardScreen() { destroyEmojiFont(sourceLabelFont_); }

void DashboardScreen::build() {
    screen_ = lv_obj_create(nullptr);
    lv_obj_t* screen = screen_;
    lv_obj_set_style_bg_color(screen, lv_color_black(), 0);
    // 0, not the original 4 -- matches every other screen's convention
    // (Home, Settings, messaging screens), since Footer's own geometry
    // (see Footer.cpp) assumes it's a direct, unpadded child of the
    // screen; margins below are now explicit per element instead.
    lv_obj_set_style_pad_all(screen, 0, 0);

    // Chevron-paged header ("< Dashboard >"), same shared component and
    // convention as SettingsScreen/the messaging screens (see
    // PagedHeader.h). Dashboard has no internal pages of its own -- Z/C
    // instead pages to its sibling MeshMonitorMessagesScreen (see
    // ui_main.cpp) -- but shows the same chevron style for visual
    // consistency across every screen.
    pagedHeader_ = std::make_unique<PagedHeader>(screen, 6, 6);
    pagedHeader_->setPageName("Dashboard");

    // MeshMonitor REST connection state -- a fixed offset past the header
    // (not anchored to it, since PagedHeader doesn't expose its internal
    // label) wide enough to clear "< Dashboard >" at this font size.
    statusDot_ = lv_label_create(screen);
    lv_label_set_text(statusDot_, LV_SYMBOL_WARNING);
    lv_obj_set_style_text_color(statusDot_, theme::warn(), 0);
    lv_obj_align(statusDot_, LV_ALIGN_TOP_LEFT, 112, 6);

    statusRow_ = std::make_unique<StatusRow>(screen, 6, 6);

    theme::makeDivider(screen, 308, 6, 24);

    sourceLabel_ = lv_label_create(screen);
    lv_label_set_text(sourceLabel_, "SOURCE: --");
    lv_obj_set_style_text_color(sourceLabel_, lv_color_white(), 0);
    lv_obj_align(sourceLabel_, LV_ALIGN_TOP_LEFT, 6, 30);

    sourceLabelFont_ = createEmojiFont(16, LV_FONT_DEFAULT);
    if (sourceLabelFont_ != nullptr) {
        lv_obj_set_style_text_font(sourceLabel_, sourceLabelFont_, 0);
    }

    // A single rounded "card" behind the stat rows -- Meshtastic's own
    // node-list row styling, scaled up to hold the whole stat block rather
    // than one card per row (this screen is only 320x170). Shrunk from the
    // original 84px tall: the bordered Footer (see below) now owns a fixed
    // 28px-plus-margin strip at the very bottom that the old plain-text
    // help line didn't need.
    lv_obj_t* card = lv_obj_create(screen);
    lv_obj_set_size(card, 308, 74);
    lv_obj_align(card, LV_ALIGN_TOP_LEFT, 6, 50);
    theme::applyCardStyle(card);
    // The default theme adds its own ~8-10px pad_all to every plain lv_obj
    // (see lv_theme_default.c's generic "card" style) -- without zeroing it
    // here, the row y-offsets below (set against the card's own top-left,
    // not its padded content box) silently need ~10px more card height
    // than they ask for, clipping the last ("Unread") row (caught via
    // tools/screenshot).
    lv_obj_set_style_pad_all(card, 0, 0);

    // 16px row spacing, not the original 20px -- the bordered Footer (see
    // below) costs more vertical space than the old plain-text help line
    // did, so all 4 rows are packed slightly tighter to still fit above it
    // without clipping (caught via tools/screenshot: Unread was clipped
    // off at 20px spacing in a shorter card).
    struct Row {
        const char* label;
        int y;
        lv_obj_t** valueOut;
    };
    const Row rows[] = {
        {"Nodes", 4, &nodesValue_},
        {"Active", 20, &activeValue_},
        {"Channels", 36, &channelsValue_},
        {"Unread", 52, &unreadValue_},
    };

    for (const auto& row : rows) {
        lv_obj_t* nameLabel = lv_label_create(card);
        lv_label_set_text(nameLabel, row.label);
        lv_obj_set_style_text_color(nameLabel, theme::dim(), 0);
        lv_obj_align(nameLabel, LV_ALIGN_TOP_LEFT, 6, row.y);

        lv_obj_t* valueLabel = lv_label_create(card);
        lv_label_set_text(valueLabel, "--");
        lv_obj_set_style_text_color(valueLabel, lv_color_white(), 0);
        lv_obj_align(valueLabel, LV_ALIGN_TOP_RIGHT, -6, row.y);
        *row.valueOut = valueLabel;
    }

    updateLabel_ = lv_label_create(screen);
    lv_label_set_text(updateLabel_, "");
    lv_obj_set_style_text_color(updateLabel_, lv_color_make(0xff, 0xcc, 0x00), 0);
    lv_obj_align(updateLabel_, LV_ALIGN_TOP_LEFT, 6, 124);

    footer_ = std::make_unique<Footer>(screen, kFooterItems);
}

void DashboardScreen::refresh() {
    statusRow_->refresh();

    bool connected;
    std::string sourceName;
    std::string statusMessage;
    int nodeCount;
    int activeCount;
    int channelCount;
    int unreadCount;
    std::string updateStatusLine;

    {
        std::lock_guard<std::mutex> lock(model_.mutex);
        connected = model_.connected;
        sourceName = model_.sourceName;
        statusMessage = model_.statusMessage;
        nodeCount = model_.nodeCount;
        activeCount = model_.activeCount;
        channelCount = model_.channelCount;
        unreadCount = model_.unreadCount;
        updateStatusLine = model_.updateStatusLine;
    }

    if (connected != lastConnected_) {
        lv_label_set_text(statusDot_, connected ? LV_SYMBOL_OK : LV_SYMBOL_CLOSE);
        lv_obj_set_style_text_color(statusDot_, connected ? theme::accent() : theme::danger(), 0);
        lastConnected_ = connected;
    }
    if (sourceName != lastSourceName_ || statusMessage != lastStatusMessage_) {
        const std::string text =
            connected ? ("SOURCE: " + sourceName) : (sourceName.empty() ? statusMessage : sourceName);
        lv_label_set_text(sourceLabel_, text.c_str());
        lastSourceName_ = sourceName;
        lastStatusMessage_ = statusMessage;
    }
    if (nodeCount != lastNodeCount_) {
        setValueText(nodesValue_, nodeCount);
        lastNodeCount_ = nodeCount;
    }
    if (activeCount != lastActiveCount_) {
        setValueText(activeValue_, activeCount);
        lastActiveCount_ = activeCount;
    }
    if (channelCount != lastChannelCount_) {
        setValueText(channelsValue_, channelCount);
        lastChannelCount_ = channelCount;
    }
    if (unreadCount != lastUnreadCount_) {
        setValueText(unreadValue_, unreadCount);
        // MeshCore's unread-badge convention: draw attention in red when
        // there's something new, otherwise it's just another plain stat.
        lv_obj_set_style_text_color(unreadValue_, unreadCount > 0 ? theme::danger() : lv_color_white(), 0);
        lastUnreadCount_ = unreadCount;
    }
    if (updateStatusLine != lastUpdateStatusLine_) {
        lv_label_set_text(updateLabel_, updateStatusLine.c_str());
        lastUpdateStatusLine_ = updateStatusLine;
    }
}

}  // namespace cardmesh::ui
