#include "MeshCoreMessagesScreen.h"

#include <cstdio>
#include <ctime>
#include <sstream>

#include "Theme.h"

namespace cardmesh::ui {

namespace {

std::string formatRow(const MeshCoreMessageEntry& entry) {
    if (entry.outgoing) {
        return ">> " + entry.text;
    }
    return entry.senderName + ": " + entry.text;
}

// See LoraMessagesScreen.cpp's identical helper.
std::string formatAgo(std::int64_t seconds) {
    if (seconds < 0) seconds = 0;
    char buf[16];
    if (seconds < 60) {
        std::snprintf(buf, sizeof(buf), "%llds", static_cast<long long>(seconds));
    } else if (seconds < 3600) {
        std::snprintf(buf, sizeof(buf), "%lldm", static_cast<long long>(seconds / 60));
    } else if (seconds < 86400) {
        std::snprintf(buf, sizeof(buf), "%lldh", static_cast<long long>(seconds / 3600));
    } else {
        std::snprintf(buf, sizeof(buf), "%lldd", static_cast<long long>(seconds / 86400));
    }
    return buf;
}

std::string formatNodeRow(const MeshCoreNodeEntry& node, std::int64_t now) {
    char line[96];
    std::snprintf(line, sizeof(line), "%s  %s ago  %.0fdBm", node.senderName.c_str(),
                  formatAgo(now - node.lastHeardAt).c_str(), static_cast<double>(node.rssi));
    return line;
}

}  // namespace

MeshCoreMessagesScreen::MeshCoreMessagesScreen(MeshCoreMessagesModel& model) : model_(model) { build(); }

void MeshCoreMessagesScreen::build() {
    screen_ = lv_obj_create(nullptr);
    lv_obj_t* screen = screen_;
    lv_obj_set_style_bg_color(screen, lv_color_black(), 0);
    lv_obj_set_style_pad_all(screen, 4, 0);

    // See LoraMessagesScreen.cpp's identical tab-strip comment.
    tabBar_ = lv_obj_create(screen);
    lv_obj_set_size(tabBar_, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_style_bg_opa(tabBar_, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(tabBar_, 0, 0);
    lv_obj_set_style_pad_all(tabBar_, 0, 0);
    lv_obj_set_style_pad_column(tabBar_, 10, 0);
    lv_obj_set_flex_flow(tabBar_, LV_FLEX_FLOW_ROW);
    lv_obj_align(tabBar_, LV_ALIGN_TOP_LEFT, 2, 2);

    tabChatLabel_ = lv_label_create(tabBar_);
    lv_label_set_text(tabChatLabel_, "Chat");
    tabNodesLabel_ = lv_label_create(tabBar_);
    lv_label_set_text(tabNodesLabel_, "Nodes");
    updateTabHighlight();

    channelLabel_ = lv_label_create(screen);
    lv_label_set_text(channelLabel_, "Channel: --");
    lv_obj_set_style_text_color(channelLabel_, theme::dim(), 0);
    // See LoraMessagesScreen.cpp's identical fixed-width/dot-truncation comment.
    lv_obj_set_size(channelLabel_, 140, 18);  // LONG_DOT needs a fixed height, not just width, to truncate instead of wrapping
    lv_label_set_long_mode(channelLabel_, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(channelLabel_, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_align(channelLabel_, LV_ALIGN_TOP_RIGHT, -2, 2);

    theme::makeDivider(screen, 312, 2, 20);

    list_ = lv_list_create(screen);
    lv_obj_set_size(list_, 312, 112);
    lv_obj_align(list_, LV_ALIGN_TOP_LEFT, 2, 26);
    theme::applyCardStyle(list_);

    statusLabel_ = lv_label_create(screen);
    lv_label_set_text(statusLabel_, "MESHCORE: STARTING");
    lv_obj_set_style_text_color(statusLabel_, theme::warn(), 0);
    lv_obj_align(statusLabel_, LV_ALIGN_BOTTOM_LEFT, 2, -16);

    composeLabel_ = lv_label_create(screen);
    lv_label_set_text(composeLabel_, "");
    lv_obj_set_style_text_color(composeLabel_, lv_color_white(), 0);
    lv_obj_align(composeLabel_, LV_ALIGN_BOTTOM_LEFT, 2, -16);
    lv_obj_add_flag(composeLabel_, LV_OBJ_FLAG_HIDDEN);

    helpLabel_ = lv_label_create(screen);
    lv_label_set_text(helpLabel_, "[Enter] compose  [Z/C] channel  [N]odes  [B]ack");
    lv_obj_set_style_text_color(helpLabel_, theme::dim(), 0);
    lv_obj_align(helpLabel_, LV_ALIGN_BOTTOM_LEFT, 2, -2);
}

void MeshCoreMessagesScreen::setComposing(bool composing) {
    composing_ = composing;
    if (viewMode_ != MeshCoreViewMode::Chat) {
        return;  // ui_main.cpp doesn't start composing outside Chat view; defensive no-op if it ever does
    }
    if (composing) {
        lv_obj_add_flag(statusLabel_, LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(composeLabel_, LV_OBJ_FLAG_HIDDEN);
        lv_label_set_text(helpLabel_, "[Enter] send  [Esc] cancel");
    } else {
        lv_obj_clear_flag(statusLabel_, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(composeLabel_, LV_OBJ_FLAG_HIDDEN);
        lv_label_set_text(helpLabel_, "[Enter] compose  [Z/C] channel  [N]odes  [B]ack");
    }
}

void MeshCoreMessagesScreen::setComposeText(const std::string& text) {
    const std::string display = "> " + text;
    lv_label_set_text(composeLabel_, display.c_str());
}

void MeshCoreMessagesScreen::setChannelName(const std::string& name) {
    const std::string text = "Channel: " + name;
    lv_label_set_text(channelLabel_, text.c_str());
}

void MeshCoreMessagesScreen::setViewMode(MeshCoreViewMode mode) {
    if (viewMode_ == mode) {
        return;
    }
    viewMode_ = mode;
    lv_obj_clean(list_);

    if (mode == MeshCoreViewMode::Chat) {
        // The list was just cleared, so Chat's incremental append must
        // start over from scratch, not from wherever lastRenderedCount_
        // had gotten to the last time Chat was showing.
        lastRenderedCount_ = 0;
        lv_label_set_text(helpLabel_, composing_ ? "[Enter] send  [Esc] cancel"
                                                  : "[Enter] compose  [Z/C] channel  [N]odes  [B]ack");
    } else {
        lastRenderedNodesSignature_.clear();  // force a render even if unchanged since last visit
        lv_label_set_text(helpLabel_, "[N] chat  [B]ack");
    }
    updateTabHighlight();
}

void MeshCoreMessagesScreen::updateTabHighlight() {
    lv_obj_set_style_text_color(tabChatLabel_, viewMode_ == MeshCoreViewMode::Chat ? theme::accent() : theme::dim(), 0);
    lv_obj_set_style_text_color(tabNodesLabel_, viewMode_ == MeshCoreViewMode::Nodes ? theme::accent() : theme::dim(),
                                 0);
}

void MeshCoreMessagesScreen::refresh() {
    if (viewMode_ == MeshCoreViewMode::Nodes) {
        refreshNodes();
        return;
    }
    refreshChat();
}

void MeshCoreMessagesScreen::refreshChat() {
    std::size_t count;
    std::string statusMessage;
    std::vector<MeshCoreMessageEntry> newEntries;

    {
        std::lock_guard<std::mutex> lock(model_.mutex);
        count = model_.messages.size();
        statusMessage = model_.statusMessage;
        if (count > lastRenderedCount_) {
            newEntries.assign(model_.messages.begin() + static_cast<long>(lastRenderedCount_), model_.messages.end());
        }
    }

    if (statusMessage != lastStatusMessage_) {
        lv_label_set_text(statusLabel_, statusMessage.c_str());
        lastStatusMessage_ = statusMessage;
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
        lv_obj_set_style_text_color(rowLabel, entry.outgoing ? theme::accent() : lv_color_white(), 0);
    }
    lastRenderedCount_ = count;

    lv_obj_scroll_to_y(list_, LV_COORD_MAX, LV_ANIM_OFF);
}

void MeshCoreMessagesScreen::refreshNodes() {
    std::vector<MeshCoreNodeEntry> nodes;
    {
        std::lock_guard<std::mutex> lock(model_.mutex);
        nodes = model_.nodes;
    }

    std::ostringstream signatureStream;
    for (const auto& node : nodes) {
        signatureStream << node.senderName << ':' << node.lastHeardAt << ';';
    }
    const std::string signature = signatureStream.str();
    if (signature == lastRenderedNodesSignature_) {
        return;
    }
    lastRenderedNodesSignature_ = signature;

    lv_obj_clean(list_);
    if (nodes.empty()) {
        lv_obj_t* rowLabel = lv_list_add_text(list_, "No nodes heard yet");
        lv_obj_set_style_bg_opa(rowLabel, LV_OPA_TRANSP, 0);
        lv_obj_set_style_text_color(rowLabel, theme::dim(), 0);
        return;
    }
    const std::int64_t now = static_cast<std::int64_t>(std::time(nullptr));
    for (const auto& node : nodes) {
        const std::string row = formatNodeRow(node, now);
        lv_obj_t* rowLabel = lv_list_add_text(list_, row.c_str());
        lv_obj_set_style_bg_opa(rowLabel, LV_OPA_TRANSP, 0);
        lv_obj_set_style_text_color(rowLabel, lv_color_white(), 0);
    }
}

}  // namespace cardmesh::ui
