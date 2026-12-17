#include "MeshCoreMessagesScreen.h"

#include <array>
#include <cstdio>
#include <ctime>
#include <sstream>

#include "Theme.h"

namespace cardmesh::ui {

namespace {

// See LoraMessagesScreen.cpp's identical footer-item comments -- same
// convention (real-key badges only, blank slots instead of invented ones)
// and the same Z/C-pages-views / F/X-cycles-channel / 'S'-jumps-to-
// Settings' own MeshCore tab scheme.
constexpr std::array<FooterItem, kFooterItemCount> kBrowsingFooterItems = {{
    {"B", LV_SYMBOL_HOME, "Home"},
    {"F/X", nullptr, "Chan"},
    {"Z/C", nullptr, "Page"},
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

constexpr std::array<FooterItem, kFooterItemCount> kNodesFooterItems = {{
    {"B", LV_SYMBOL_HOME, "Home"},
    {},
    {"Z/C", nullptr, "Page"},
    {},
    {"S", LV_SYMBOL_SETTINGS, "Set"},
}};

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
    char line[104];
    std::snprintf(line, sizeof(line), "%s  %s ago  %.0fdBm%s", node.senderName.c_str(),
                  formatAgo(now - node.lastHeardAt).c_str(), static_cast<double>(node.rssi),
                  node.hasPosition ? " [pos]" : "");
    return line;
}

}  // namespace

MeshCoreMessagesScreen::MeshCoreMessagesScreen(MeshCoreMessagesModel& model) : model_(model) { build(); }

void MeshCoreMessagesScreen::build() {
    screen_ = lv_obj_create(nullptr);
    lv_obj_t* screen = screen_;
    lv_obj_set_style_bg_color(screen, lv_color_black(), 0);
    // 0, not the original 4 -- matches every other screen (see
    // DashboardScreen.cpp's identical comment); Footer's geometry assumes
    // an unpadded parent, so margins below are explicit per element.
    lv_obj_set_style_pad_all(screen, 0, 0);

    // Chevron-paged header ("< Chat >"), same shared component and
    // convention as SettingsScreen/LoraMessagesScreen (see PagedHeader.h).
    pagedHeader_ = std::make_unique<PagedHeader>(screen, 6, 6);
    pagedHeader_->setPageName("Chat");

    // Shared top-right status readout -- shares the header's row, same
    // as LoraMessagesScreen; channelLabel_ below gets its own second line.
    statusRow_ = std::make_unique<StatusRow>(screen, 6, 6);

    channelLabel_ = lv_label_create(screen);
    lv_label_set_text(channelLabel_, "Channel: --");
    lv_obj_set_style_text_color(channelLabel_, theme::dim(), 0);
    // See LoraMessagesScreen.cpp's identical fixed-width/dot-truncation comment.
    lv_obj_set_size(channelLabel_, 140, 18);  // LONG_DOT needs a fixed height, not just width, to truncate instead of wrapping
    lv_label_set_long_mode(channelLabel_, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(channelLabel_, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_align(channelLabel_, LV_ALIGN_TOP_RIGHT, -6, 22);

    theme::makeDivider(screen, 308, 6, 38);

    list_ = lv_list_create(screen);
    lv_obj_set_size(list_, 308, 72);
    lv_obj_align(list_, LV_ALIGN_TOP_LEFT, 6, 44);
    theme::applyCardStyle(list_);

    statusLabel_ = lv_label_create(screen);
    lv_label_set_text(statusLabel_, "MESHCORE: STARTING");
    lv_obj_set_style_text_color(statusLabel_, theme::warn(), 0);
    lv_obj_align(statusLabel_, LV_ALIGN_TOP_LEFT, 6, 120);

    composeLabel_ = lv_label_create(screen);
    lv_label_set_text(composeLabel_, "");
    lv_obj_set_style_text_color(composeLabel_, lv_color_white(), 0);
    lv_obj_align(composeLabel_, LV_ALIGN_TOP_LEFT, 6, 120);
    lv_obj_add_flag(composeLabel_, LV_OBJ_FLAG_HIDDEN);

    footer_ = std::make_unique<Footer>(screen, kBrowsingFooterItems);
}

void MeshCoreMessagesScreen::setComposing(bool composing) {
    composing_ = composing;
    if (viewMode_ != MeshCoreViewMode::Chat) {
        return;  // ui_main.cpp doesn't start composing outside Chat view; defensive no-op if it ever does
    }
    if (composing) {
        lv_obj_add_flag(statusLabel_, LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(composeLabel_, LV_OBJ_FLAG_HIDDEN);
        footer_->setItems(kComposingFooterItems);
    } else {
        lv_obj_clear_flag(statusLabel_, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(composeLabel_, LV_OBJ_FLAG_HIDDEN);
        footer_->setItems(kBrowsingFooterItems);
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
        footer_->setItems(composing_ ? kComposingFooterItems : kBrowsingFooterItems);
        pagedHeader_->setPageName("Chat");
    } else {
        lastRenderedNodesSignature_.clear();  // force a render even if unchanged since last visit
        footer_->setItems(kNodesFooterItems);
        pagedHeader_->setPageName("Nodes");
    }
}

void MeshCoreMessagesScreen::nextView() {
    setViewMode(viewMode_ == MeshCoreViewMode::Chat ? MeshCoreViewMode::Nodes : MeshCoreViewMode::Chat);
}

void MeshCoreMessagesScreen::prevView() { nextView(); }

void MeshCoreMessagesScreen::refresh() {
    statusRow_->refresh();
    // Radio-ready/not-ready text (statusLabel_) is read from the model
    // regardless of which view is showing -- previously this only
    // happened inside refreshChat(), so opening straight into Nodes left
    // it stuck on "MESHCORE: STARTING" forever even after the radio
    // became ready, until the user happened to visit Chat.
    {
        std::string statusMessage;
        {
            std::lock_guard<std::mutex> lock(model_.mutex);
            statusMessage = model_.statusMessage;
        }
        if (statusMessage != lastStatusMessage_) {
            lv_label_set_text(statusLabel_, statusMessage.c_str());
            lastStatusMessage_ = statusMessage;
        }
    }
    if (viewMode_ == MeshCoreViewMode::Nodes) {
        refreshNodes();
        return;
    }
    refreshChat();
}

void MeshCoreMessagesScreen::refreshChat() {
    std::size_t count;
    std::vector<MeshCoreMessageEntry> newEntries;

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
