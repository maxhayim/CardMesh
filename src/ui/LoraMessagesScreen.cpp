#include "LoraMessagesScreen.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <ctime>
#include <sstream>

#include "Theme.h"

namespace cardmesh::ui {

namespace {

// 0xFFFFFFFF, mesh::PacketHeader::kBroadcast -- duplicated here rather than
// pulling in mesh/MeshPacketCodec.h just for one constant this UI-layer
// file otherwise has no reason to depend on.
constexpr std::uint32_t kBroadcastNode = 0xFFFFFFFFu;

std::string formatRow(const LoraMessageEntry& entry) {
    const bool isDirect = entry.toNode != kBroadcastNode;
    if (entry.outgoing) {
        if (isDirect) {
            char idBuf[12];
            std::snprintf(idBuf, sizeof(idBuf), "%08x", entry.toNode);
            return ">> DM !" + std::string(idBuf) + ": " + entry.text;
        }
        return ">> " + entry.text;
    }
    char idBuf[12];
    std::snprintf(idBuf, sizeof(idBuf), "%08x", entry.fromNode);
    // A direct message is only as private as the sending channel's shared
    // PSK (classic Meshtastic DM semantics, no separate per-recipient
    // encryption) -- so this node can decode one addressed to any other
    // node on a channel it knows, not just ones addressed to itself. Shown
    // transparently rather than filtered, same "no hidden state" approach
    // as everything else in this flat chat log.
    return "!" + std::string(idBuf) + (isDirect ? " (DM)" : "") + ": " + entry.text;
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
    char battBuf[8];
    // From that node's own Telemetry broadcast (see MeshtasticWorker::
    // handleDecodedPacket's kTelemetryApp branch) -- blank, not "0%", when
    // no telemetry has been heard from it yet.
    if (node.batteryPercent >= 0) {
        std::snprintf(battBuf, sizeof(battBuf), " %d%%", node.batteryPercent);
    } else {
        battBuf[0] = '\0';
    }
    char line[104];
    std::snprintf(line, sizeof(line), "!%s %s ago %.0fdBm%s%s", idBuf, formatAgo(now - node.lastHeardAt).c_str(),
                  static_cast<double>(node.rssi), node.hasPosition ? " [pos]" : "", battBuf);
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

// Browsing: Back('B'), channel cycle (now Up/Down -- PanUp/PanDown, freed
// up since Left/Right now pages Chat/Chans/Nodes via the chevron header,
// see PagedHeader.h/nextView()/prevView()), StartCompose(Enter), and a
// direct Settings shortcut ('S', landing on Settings' own Meshtastic tab,
// see ui_main.cpp's OpenSettings handling). Badges name actual keys, not
// "F1"-"F4" -- this hardware has no function-key row at all (see
// EvdevKeyboard.h), so those labels named a key a user could never press
// (GitHub issue: F1-F4 "don't seem to work").
constexpr std::array<FooterItem, kFooterItemCount> kBrowsingFooterItems = {{
    {"B", LV_SYMBOL_HOME, "Home"},
    {"F/X", nullptr, "Chan"},
    {"Z/C", nullptr, "Page"},
    {"Enter", nullptr, "Write"},
    {"S", LV_SYMBOL_SETTINGS, "Set"},
}};

// Composing: channel cycling and paging are disabled while typing (Z/C/F/X
// are message text, not shortcuts -- see EvdevKeyboard::pollText), so those
// slots go blank instead of showing a binding that's temporarily inactive.
// Cancel is Esc (EvdevKeyboard::pollText's cancelPressed), not a fictional
// "F1".
constexpr std::array<FooterItem, kFooterItemCount> kComposingFooterItems = {{
    {"Esc", nullptr, "Cancel"},
    {},
    {},
    {"Enter", nullptr, "Send"},
    {},
}};

// Channels is a real picker now (see moveChannelsCursor()/
// selectedChannelName()): F/X moves the highlighted row, Enter picks it
// and jumps back to Chat (see ui_main.cpp's StartCompose handling).
constexpr std::array<FooterItem, kFooterItemCount> kChannelsFooterItems = {{
    {"B", LV_SYMBOL_HOME, "Home"},
    {"F/X", nullptr, "Move"},
    {"Z/C", nullptr, "Page"},
    {"Enter", nullptr, "Pick"},
    {"S", LV_SYMBOL_SETTINGS, "Set"},
}};

// Nodes is a real picker too now (see moveNodesCursor()/selectedNodeId()):
// F/X moves the highlighted row, Enter starts composing a direct (1:1)
// message to that node (see ui_main.cpp's StartCompose handling and
// MeshtasticWorker::sendDirectText) -- unlike Channels, picking doesn't
// change any persistent state, so there's nothing to "confirm" beyond
// actually sending a message.
constexpr std::array<FooterItem, kFooterItemCount> kNodesFooterItems = {{
    {"B", LV_SYMBOL_HOME, "Home"},
    {"F/X", nullptr, "Move"},
    {"Z/C", nullptr, "Page"},
    {"Enter", nullptr, "DM"},
    {"S", LV_SYMBOL_SETTINGS, "Set"},
}};

}  // namespace

LoraMessagesScreen::LoraMessagesScreen(LoraMessagesModel& model) : model_(model) { build(); }

void LoraMessagesScreen::build() {
    screen_ = lv_obj_create(nullptr);
    lv_obj_t* screen = screen_;
    lv_obj_set_style_bg_color(screen, lv_color_black(), 0);
    lv_obj_set_style_pad_all(screen, 0, 0);

    // Chevron-paged header ("< Chat >"), same shared component and
    // convention as SettingsScreen (see PagedHeader.h) -- Chat/Nodes/Chans
    // page with Left/Right (see ui_main.cpp), replacing the old always-
    // visible "Chat | Nodes | Chans" tab strip.
    pagedHeader_ = std::make_unique<PagedHeader>(screen, 8, 4);
    pagedHeader_->setPageName("Chat");

    // Shared top-right status readout (see StatusRow.h) -- shares the
    // header's row, same as Dashboard/Home's title row, so channelLabel_
    // below gets bumped to its own second line to avoid colliding with it.
    statusRow_ = std::make_unique<StatusRow>(screen, 8, 4);

    channelLabel_ = lv_label_create(screen);
    lv_label_set_text(channelLabel_, "Channel: --");
    lv_obj_set_style_text_color(channelLabel_, theme::dim(), 0);
    // Fixed width + dot-truncation so a long preset/channel name (e.g.
    // "Channel: LongModerate") can never grow into and collide with the
    // tab strip on the left -- the two share this one top row.
    lv_obj_set_size(channelLabel_, 140, 18);  // LONG_DOT needs a fixed height, not just width, to truncate instead of wrapping
    lv_label_set_long_mode(channelLabel_, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(channelLabel_, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_align(channelLabel_, LV_ALIGN_TOP_RIGHT, -8, 20);

    theme::makeDivider(screen, 304, 8, 36);

    list_ = lv_list_create(screen);
    lv_obj_set_size(list_, 304, 70);
    lv_obj_align(list_, LV_ALIGN_TOP_LEFT, 8, 42);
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
            footer_->setItems(composing_ ? kComposingFooterItems : kBrowsingFooterItems);
            pagedHeader_->setPageName("Chat");
            break;
        case LoraViewMode::Channels:
            lastRenderedChannelsSignature_.clear();  // force a render even if unchanged since last visit
            footer_->setItems(kChannelsFooterItems);
            pagedHeader_->setPageName("Chans");
            break;
        case LoraViewMode::Nodes:
            lastRenderedNodesSignature_.clear();  // force a render even if unchanged since last visit
            footer_->setItems(kNodesFooterItems);
            pagedHeader_->setPageName("Nodes");
            break;
    }
}

void LoraMessagesScreen::nextView() {
    setViewMode(static_cast<LoraViewMode>((static_cast<int>(viewMode_) + 1) % 3));
}

void LoraMessagesScreen::prevView() {
    setViewMode(static_cast<LoraViewMode>((static_cast<int>(viewMode_) + 2) % 3));
}

void LoraMessagesScreen::refresh() {
    statusRow_->refresh();
    // Radio-ready/not-ready text (statusLabel_) is read from the model
    // regardless of which view is showing -- previously this only
    // happened inside refreshChat(), so opening straight into Channels or
    // Nodes left it stuck on "LORA: STARTING" forever even after the
    // radio became ready, until the user happened to visit Chat.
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
    std::vector<LoraMessageEntry> newEntries;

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

    // Track the cursor by the channel name it pointed at, not its numeric
    // index -- a channel receiving a new message can move it to the top of
    // the (most-recent-first) sort, and the highlight should follow it
    // rather than silently landing on whatever else ends up at the old
    // index.
    const std::string previouslySelected =
        (channelsCursor_ < channelRowNames_.size()) ? channelRowNames_[channelsCursor_] : std::string();

    lv_obj_clean(list_);
    channelRowObjs_.clear();
    channelRowBaseText_.clear();
    channelRowHasMessage_.clear();
    channelRowNames_.clear();

    if (summaries.empty()) {
        lv_obj_t* rowLabel = lv_list_add_text(list_, "No channels known yet");
        lv_obj_set_style_bg_opa(rowLabel, LV_OPA_TRANSP, 0);
        lv_obj_set_style_text_color(rowLabel, theme::dim(), 0);
        channelsCursor_ = 0;
        return;
    }
    for (const auto& summary : summaries) {
        const std::string baseText = formatChannelRow(summary, now);
        lv_obj_t* rowLabel = lv_list_add_text(list_, baseText.c_str());
        lv_obj_set_style_pad_hor(rowLabel, 4, 0);
        lv_obj_set_style_radius(rowLabel, 5, 0);  // same row-radius SettingsScreen uses for its own selected-row highlight
        channelRowObjs_.push_back(rowLabel);
        channelRowBaseText_.push_back(baseText);
        channelRowHasMessage_.push_back(summary.hasMessage);
        channelRowNames_.push_back(summary.name);
    }

    const auto it = std::find(channelRowNames_.begin(), channelRowNames_.end(), previouslySelected);
    channelsCursor_ =
        (it != channelRowNames_.end()) ? static_cast<std::size_t>(it - channelRowNames_.begin()) : 0;
    applyChannelsCursorHighlight();
}

void LoraMessagesScreen::applyChannelsCursorHighlight() {
    for (std::size_t i = 0; i < channelRowObjs_.size(); i++) {
        const bool isSelected = (i == channelsCursor_);
        const std::string text = (isSelected ? "> " : "  ") + channelRowBaseText_[i];
        lv_label_set_text(channelRowObjs_[i], text.c_str());
        lv_obj_set_style_text_color(
            channelRowObjs_[i], isSelected ? theme::accent() : (channelRowHasMessage_[i] ? lv_color_white() : theme::dim()), 0);
        lv_obj_set_style_bg_color(channelRowObjs_[i], theme::accentDim(), 0);
        lv_obj_set_style_bg_opa(channelRowObjs_[i], isSelected ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
    }
    if (!channelRowObjs_.empty()) {
        lv_obj_scroll_to_view(channelRowObjs_[channelsCursor_], LV_ANIM_OFF);
    }
}

void LoraMessagesScreen::moveChannelsCursor(int delta) {
    if (channelRowObjs_.empty()) {
        return;
    }
    const int count = static_cast<int>(channelRowObjs_.size());
    int next = (static_cast<int>(channelsCursor_) + delta) % count;
    if (next < 0) {
        next += count;
    }
    channelsCursor_ = static_cast<std::size_t>(next);
    applyChannelsCursorHighlight();
}

std::string LoraMessagesScreen::selectedChannelName() const {
    if (viewMode_ != LoraViewMode::Channels || channelsCursor_ >= channelRowNames_.size()) {
        return "";
    }
    return channelRowNames_[channelsCursor_];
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

    // Same cursor-follows-identity reasoning as refreshChannels() -- a
    // node's row can move (this list re-sorts by lastHeardAt, see
    // MeshtasticWorker::publishNodesSnapshot) when fresh traffic arrives,
    // and the highlight should stick to the node, not the numeric index.
    const std::uint32_t previouslySelected =
        (nodesCursor_ < nodeRowIds_.size()) ? nodeRowIds_[nodesCursor_] : 0;

    lv_obj_clean(list_);
    nodeRowObjs_.clear();
    nodeRowBaseText_.clear();
    nodeRowIds_.clear();

    if (nodes.empty()) {
        lv_obj_t* rowLabel = lv_list_add_text(list_, "No nodes heard yet");
        lv_obj_set_style_bg_opa(rowLabel, LV_OPA_TRANSP, 0);
        lv_obj_set_style_text_color(rowLabel, theme::dim(), 0);
        nodesCursor_ = 0;
        return;
    }
    const std::int64_t now = static_cast<std::int64_t>(std::time(nullptr));
    for (const auto& node : nodes) {
        const std::string baseText = formatNodeRow(node, now);
        lv_obj_t* rowLabel = lv_list_add_text(list_, baseText.c_str());
        lv_obj_set_style_pad_hor(rowLabel, 4, 0);
        lv_obj_set_style_radius(rowLabel, 5, 0);
        nodeRowObjs_.push_back(rowLabel);
        nodeRowBaseText_.push_back(baseText);
        nodeRowIds_.push_back(node.nodeId);
    }

    const auto it = std::find(nodeRowIds_.begin(), nodeRowIds_.end(), previouslySelected);
    nodesCursor_ = (it != nodeRowIds_.end()) ? static_cast<std::size_t>(it - nodeRowIds_.begin()) : 0;
    applyNodesCursorHighlight();
}

void LoraMessagesScreen::applyNodesCursorHighlight() {
    for (std::size_t i = 0; i < nodeRowObjs_.size(); i++) {
        const bool isSelected = (i == nodesCursor_);
        const std::string text = (isSelected ? "> " : "  ") + nodeRowBaseText_[i];
        lv_label_set_text(nodeRowObjs_[i], text.c_str());
        lv_obj_set_style_text_color(nodeRowObjs_[i], isSelected ? theme::accent() : lv_color_white(), 0);
        lv_obj_set_style_bg_color(nodeRowObjs_[i], theme::accentDim(), 0);
        lv_obj_set_style_bg_opa(nodeRowObjs_[i], isSelected ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
    }
    if (!nodeRowObjs_.empty()) {
        lv_obj_scroll_to_view(nodeRowObjs_[nodesCursor_], LV_ANIM_OFF);
    }
}

void LoraMessagesScreen::moveNodesCursor(int delta) {
    if (nodeRowObjs_.empty()) {
        return;
    }
    const int count = static_cast<int>(nodeRowObjs_.size());
    int next = (static_cast<int>(nodesCursor_) + delta) % count;
    if (next < 0) {
        next += count;
    }
    nodesCursor_ = static_cast<std::size_t>(next);
    applyNodesCursorHighlight();
}

std::uint32_t LoraMessagesScreen::selectedNodeId() const {
    if (viewMode_ != LoraViewMode::Nodes || nodesCursor_ >= nodeRowIds_.size()) {
        return 0;
    }
    return nodeRowIds_[nodesCursor_];
}

}  // namespace cardmesh::ui
