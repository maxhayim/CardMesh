#include "LoraMessagesScreen.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <ctime>
#include <sstream>

#include "Theme.h"

namespace cardmesh::ui {

namespace {

std::string formatRow(const LoraMessageEntry& entry) {
    if (entry.outgoing) {
        return ">> " + entry.text;
    }
    char idBuf[12];
    std::snprintf(idBuf, sizeof(idBuf), "%08x", entry.fromNode);
    return "!" + std::string(idBuf) + ": " + entry.text;
}

// Coarse "Ns"/"Nm"/"Nh"/"Nd" ago, matching the compactness every competitor
// app's node/channel list uses (see cardmesh_competitor_feature_backlog
// memory) rather than a full timestamp that wouldn't fit this screen width.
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

std::string formatNodeRow(const LoraNodeEntry& node, std::int64_t now) {
    char idBuf[12];
    std::snprintf(idBuf, sizeof(idBuf), "%08x", node.nodeId);
    char line[96];
    std::snprintf(line, sizeof(line), "!%s  %s ago  %.0fdBm%s", idBuf, formatAgo(now - node.lastHeardAt).c_str(),
                  static_cast<double>(node.rssi), node.hasPosition ? "  [pos]" : "");
    return line;
}

// One row per known channel: name plus a preview of its last message (if
// any) and how long ago it arrived, or "No messages yet" otherwise --
// there's no unread count (see LoraViewMode's comment on this not being a
// picker); this is a glanceable overview, not an inbox with per-channel
// read state.
struct ChannelSummary {
    std::string name;
    bool hasMessage = false;
    std::string preview;
    std::int64_t timestamp = 0;
};

std::string formatChannelRow(const ChannelSummary& summary, std::int64_t now) {
    if (!summary.hasMessage) {
        return summary.name + ": no messages yet";
    }
    std::string preview = summary.preview;
    constexpr std::size_t kMaxPreview = 28;
    if (preview.size() > kMaxPreview) {
        preview = preview.substr(0, kMaxPreview) + "...";
    }
    return summary.name + " (" + formatAgo(now - summary.timestamp) + "): " + preview;
}

}  // namespace

namespace {

// Browsing: the screen's real bindings are Back('B'), channel cycle
// (Z/C -- PanLeft/PanRight, see ui_main.cpp), and StartCompose(Enter).
// Badges name those actual keys, not "F1"-"F4" -- this hardware has no
// function-key row at all (see EvdevKeyboard.h), so those labels named a
// key a user could never press (GitHub issue: F1-F4 "don't seem to
// work"). There's no 5th real action on this screen today, so that slot
// is left blank rather than inventing one -- see Footer.h on why fake
// items aren't used to fill out the row.
// "Enter" is long enough next to its label that adding an icon too
// starts clipping the label text in the segment's fixed width (see
// Footer.cpp) -- badge+label alone already says everything the icon
// would have, so Write skips the icon. Home/Ch-/Ch+ keep theirs since
// their 1-char badges leave room for it.
constexpr std::array<FooterItem, kFooterItemCount> kBrowsingFooterItems = {{
    {"B", LV_SYMBOL_HOME, "Home"},
    {"Z", LV_SYMBOL_LEFT, "Ch -"},
    {"C", LV_SYMBOL_RIGHT, "Ch +"},
    {"Enter", nullptr, "Write"},
    {"L", nullptr, "Chans"},
}};

// Composing: channel cycling is disabled while typing (Z/C are message
// text, not shortcuts -- see EvdevKeyboard::pollText), so those slots go
// blank instead of showing a binding that's temporarily inactive. Cancel
// is Esc (EvdevKeyboard::pollText's cancelPressed), not a fictional "F1".
// Both badges here are long enough that, same as Write above, the icon
// is dropped to leave room for the label text.
constexpr std::array<FooterItem, kFooterItemCount> kComposingFooterItems = {{
    {"Esc", nullptr, "Cancel"},
    {},
    {},
    {"Enter", nullptr, "Send"},
    {},
}};

// Channels and Nodes are read-only overviews (see LoraViewMode) -- 'B'
// leaves the whole screen same as Chat view, and the other toggle key
// switches between them without going through Chat first, since a user
// comparing both is a real use case.
constexpr std::array<FooterItem, kFooterItemCount> kChannelsFooterItems = {{
    {"B", LV_SYMBOL_HOME, "Home"},
    {},
    {},
    {"N", nullptr, "Nodes"},
    {"L", nullptr, "Chat"},
}};

constexpr std::array<FooterItem, kFooterItemCount> kNodesFooterItems = {{
    {"B", LV_SYMBOL_HOME, "Home"},
    {},
    {},
    {"L", nullptr, "Chans"},
    {"N", nullptr, "Chat"},
}};

}  // namespace

LoraMessagesScreen::LoraMessagesScreen(LoraMessagesModel& model) : model_(model) { build(); }

void LoraMessagesScreen::build() {
    screen_ = lv_obj_create(nullptr);
    lv_obj_t* screen = screen_;
    lv_obj_set_style_bg_color(screen, lv_color_black(), 0);
    lv_obj_set_style_pad_all(screen, 0, 0);

    titleLabel_ = lv_label_create(screen);
    lv_label_set_text(titleLabel_, "Direct LoRa");
    lv_obj_set_style_text_color(titleLabel_, theme::accent(), 0);
    lv_obj_align(titleLabel_, LV_ALIGN_TOP_LEFT, 8, 4);

    channelLabel_ = lv_label_create(screen);
    lv_label_set_text(channelLabel_, "Channel: --");
    lv_obj_set_style_text_color(channelLabel_, theme::dim(), 0);
    lv_obj_align(channelLabel_, LV_ALIGN_TOP_RIGHT, -8, 4);

    theme::makeDivider(screen, 304, 8, 22);

    list_ = lv_list_create(screen);
    lv_obj_set_size(list_, 304, 84);
    lv_obj_align(list_, LV_ALIGN_TOP_LEFT, 8, 28);
    theme::applyCardStyle(list_);

    statusLabel_ = lv_label_create(screen);
    lv_label_set_text(statusLabel_, "LORA: STARTING");
    lv_obj_set_style_text_color(statusLabel_, theme::warn(), 0);
    lv_obj_align(statusLabel_, LV_ALIGN_TOP_LEFT, 8, 116);

    composeLabel_ = lv_label_create(screen);
    lv_label_set_text(composeLabel_, "");
    lv_obj_set_style_text_color(composeLabel_, lv_color_white(), 0);
    lv_obj_align(composeLabel_, LV_ALIGN_TOP_LEFT, 8, 116);
    lv_obj_add_flag(composeLabel_, LV_OBJ_FLAG_HIDDEN);

    footer_ = std::make_unique<Footer>(screen, kBrowsingFooterItems);
}

void LoraMessagesScreen::setComposing(bool composing) {
    composing_ = composing;
    if (viewMode_ != LoraViewMode::Chat) {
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

void LoraMessagesScreen::setChannelName(const std::string& name) {
    const std::string text = "Channel: " + name;
    lv_label_set_text(channelLabel_, text.c_str());
}

void LoraMessagesScreen::setKnownChannelNames(std::vector<std::string> names) { knownChannelNames_ = std::move(names); }

void LoraMessagesScreen::setComposeText(const std::string& text) {
    const std::string display = "> " + text;
    lv_label_set_text(composeLabel_, display.c_str());
}

void LoraMessagesScreen::setViewMode(LoraViewMode mode) {
    if (viewMode_ == mode) {
        return;
    }
    viewMode_ = mode;
    lv_obj_clean(list_);

    switch (mode) {
        case LoraViewMode::Chat:
            // The list was just cleared, so Chat's incremental append must
            // start over from scratch, not from wherever lastRenderedCount_
            // had gotten to the last time Chat was showing.
            lastRenderedCount_ = 0;
            lv_label_set_text(titleLabel_, "Direct LoRa");
            footer_->setItems(composing_ ? kComposingFooterItems : kBrowsingFooterItems);
            break;
        case LoraViewMode::Channels:
            lastRenderedChannelsSignature_.clear();  // force a render even if unchanged since last visit
            lv_label_set_text(titleLabel_, "Channels");
            footer_->setItems(kChannelsFooterItems);
            break;
        case LoraViewMode::Nodes:
            lastRenderedNodesSignature_.clear();  // force a render even if unchanged since last visit
            lv_label_set_text(titleLabel_, "Nodes");
            footer_->setItems(kNodesFooterItems);
            break;
    }
}

void LoraMessagesScreen::refresh() {
    switch (viewMode_) {
        case LoraViewMode::Chat:
            refreshChat();
            break;
        case LoraViewMode::Channels:
            refreshChannels();
            break;
        case LoraViewMode::Nodes:
            refreshNodes();
            break;
    }
}

void LoraMessagesScreen::refreshChat() {
    std::size_t count;
    std::string statusMessage;
    std::vector<LoraMessageEntry> newEntries;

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
        // lv_list's text-row class carries LVGL's own default (light)
        // theme background -- without this override it paints a pale
        // panel behind each row, leaving little contrast against white/
        // accent text. Transparent lets the dark card background (set on
        // list_ via theme::applyCardStyle) show through instead.
        lv_obj_set_style_bg_opa(rowLabel, LV_OPA_TRANSP, 0);
        lv_obj_set_style_text_color(rowLabel, entry.outgoing ? theme::accent() : lv_color_white(), 0);
    }
    lastRenderedCount_ = count;

    lv_obj_scroll_to_y(list_, LV_COORD_MAX, LV_ANIM_OFF);
}

void LoraMessagesScreen::refreshChannels() {
    std::vector<LoraMessageEntry> messagesCopy;
    {
        std::lock_guard<std::mutex> lock(model_.mutex);
        messagesCopy = model_.messages;
    }

    std::vector<ChannelSummary> summaries;
    for (const auto& name : knownChannelNames_) {
        ChannelSummary summary;
        summary.name = name;
        summaries.push_back(std::move(summary));
    }
    for (const auto& entry : messagesCopy) {
        ChannelSummary* match = nullptr;
        for (auto& summary : summaries) {
            if (summary.name == entry.channelName) {
                match = &summary;
                break;
            }
        }
        if (match == nullptr) {
            // A channel we're receiving on but that setKnownChannelNames()
            // hasn't been told about yet (shouldn't normally happen, since
            // ui_main.cpp refreshes the name list whenever this view opens,
            // but shown rather than silently dropped if it ever does).
            ChannelSummary summary;
            summary.name = entry.channelName;
            summaries.push_back(std::move(summary));
            match = &summaries.back();
        }
        if (!match->hasMessage || entry.timestamp >= match->timestamp) {
            match->hasMessage = true;
            match->preview = entry.outgoing ? (">> " + entry.text) : entry.text;
            match->timestamp = entry.timestamp;
        }
    }
    std::sort(summaries.begin(), summaries.end(), [](const ChannelSummary& a, const ChannelSummary& b) {
        if (a.hasMessage != b.hasMessage) return a.hasMessage;  // channels with messages first
        if (a.hasMessage) return a.timestamp > b.timestamp;     // most recent first
        return a.name < b.name;                                 // stable order for the rest
    });

    const std::int64_t now = static_cast<std::int64_t>(std::time(nullptr));
    std::ostringstream signatureStream;
    for (const auto& summary : summaries) {
        signatureStream << summary.name << ':' << summary.timestamp << ';';
    }
    const std::string signature = signatureStream.str();
    if (signature == lastRenderedChannelsSignature_) {
        return;
    }
    lastRenderedChannelsSignature_ = signature;

    lv_obj_clean(list_);
    if (summaries.empty()) {
        lv_obj_t* rowLabel = lv_list_add_text(list_, "No channels known yet");
        lv_obj_set_style_bg_opa(rowLabel, LV_OPA_TRANSP, 0);
        lv_obj_set_style_text_color(rowLabel, theme::dim(), 0);
        return;
    }
    for (const auto& summary : summaries) {
        const std::string row = formatChannelRow(summary, now);
        lv_obj_t* rowLabel = lv_list_add_text(list_, row.c_str());
        lv_obj_set_style_bg_opa(rowLabel, LV_OPA_TRANSP, 0);
        lv_obj_set_style_text_color(rowLabel, summary.hasMessage ? lv_color_white() : theme::dim(), 0);
    }
}

void LoraMessagesScreen::refreshNodes() {
    std::vector<LoraNodeEntry> nodes;
    {
        std::lock_guard<std::mutex> lock(model_.mutex);
        nodes = model_.nodes;
    }

    std::ostringstream signatureStream;
    for (const auto& node : nodes) {
        signatureStream << node.nodeId << ':' << node.lastHeardAt << ';';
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
