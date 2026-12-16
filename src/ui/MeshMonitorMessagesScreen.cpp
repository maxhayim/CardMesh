#include "MeshMonitorMessagesScreen.h"

#include <array>

#include "Theme.h"

namespace cardmesh::ui {

namespace {

std::string formatRow(const models::Message& message) {
    return message.senderName + ": " + message.text;
}

// See LoraMessagesScreen.cpp's identical footer-item comments -- Z/C pages
// to/from the sibling DashboardScreen (see ui_main.cpp), and 'S' jumps
// straight to Settings' own MeshMonitor tab.
constexpr std::array<FooterItem, kFooterItemCount> kBrowsingFooterItems = {{
    {"B", LV_SYMBOL_HOME, "Home"},
    {"Z/C", nullptr, "Page"},
    {},
    {"Enter", nullptr, "Write"},
    {"S", LV_SYMBOL_SETTINGS, "Set"},
}};

constexpr std::array<FooterItem, kFooterItemCount> kComposingFooterItems = {{
    {"Esc", nullptr, "Cancel"},
    {},
    {},
    {"Enter", nullptr, "Send"},
    {},
}};

}  // namespace

MeshMonitorMessagesScreen::MeshMonitorMessagesScreen(MeshMonitorMessagesModel& model) : model_(model) { build(); }

void MeshMonitorMessagesScreen::build() {
    screen_ = lv_obj_create(nullptr);
    lv_obj_t* screen = screen_;
    lv_obj_set_style_bg_color(screen, lv_color_black(), 0);
    // 0, not the original 4 -- matches every other screen (see
    // DashboardScreen.cpp's identical comment); Footer's geometry assumes
    // an unpadded parent, so margins below are explicit per element.
    lv_obj_set_style_pad_all(screen, 0, 0);

    // Chevron-paged header ("< Messages >"), same shared component and
    // convention as DashboardScreen -- Z/C pages between the two (see
    // ui_main.cpp), replacing the old plain "MeshMonitor" title.
    pagedHeader_ = std::make_unique<PagedHeader>(screen, 6, 6);
    pagedHeader_->setPageName("Messages");

    statusRow_ = std::make_unique<StatusRow>(screen, 6, 6);

    theme::makeDivider(screen, 308, 6, 24);

    list_ = lv_list_create(screen);
    lv_obj_set_size(list_, 308, 96);
    lv_obj_align(list_, LV_ALIGN_TOP_LEFT, 6, 30);
    theme::applyCardStyle(list_);

    composeLabel_ = lv_label_create(screen);
    lv_label_set_text(composeLabel_, "");
    lv_obj_set_style_text_color(composeLabel_, lv_color_white(), 0);
    lv_obj_align(composeLabel_, LV_ALIGN_TOP_LEFT, 6, 128);
    lv_obj_add_flag(composeLabel_, LV_OBJ_FLAG_HIDDEN);

    footer_ = std::make_unique<Footer>(screen, kBrowsingFooterItems);
}

void MeshMonitorMessagesScreen::setComposing(bool composing) {
    composing_ = composing;
    if (composing) {
        lv_obj_clear_flag(composeLabel_, LV_OBJ_FLAG_HIDDEN);
        footer_->setItems(kComposingFooterItems);
    } else {
        lv_obj_add_flag(composeLabel_, LV_OBJ_FLAG_HIDDEN);
        footer_->setItems(kBrowsingFooterItems);
    }
}

void MeshMonitorMessagesScreen::setComposeText(const std::string& text) {
    const std::string display = "> " + text;
    lv_label_set_text(composeLabel_, display.c_str());
}

void MeshMonitorMessagesScreen::refresh() {
    statusRow_->refresh();

    std::size_t count;
    std::vector<models::Message> newEntries;

    {
        std::lock_guard<std::mutex> lock(model_.mutex);
        count = model_.messages.size();
        if (count > lastRenderedCount_) {
            newEntries.assign(model_.messages.begin() + static_cast<long>(lastRenderedCount_), model_.messages.end());
        }
    }

    if (newEntries.empty()) {
        return;
    }

    for (const auto& entry : newEntries) {
        const std::string row = formatRow(entry);
        lv_obj_t* rowLabel = lv_list_add_text(list_, row.c_str());
        // See LoraMessagesScreen::refresh() -- same default-theme light
        // row background, same fix.
        lv_obj_set_style_bg_opa(rowLabel, LV_OPA_TRANSP, 0);
        lv_obj_set_style_text_color(rowLabel, lv_color_white(), 0);
    }
    lastRenderedCount_ = count;

    lv_obj_scroll_to_y(list_, LV_COORD_MAX, LV_ANIM_OFF);
}

}  // namespace cardmesh::ui
