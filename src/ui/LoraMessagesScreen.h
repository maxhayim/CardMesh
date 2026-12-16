#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "Footer.h"
#include "LoraMessagesModel.h"
#include "PagedHeader.h"
#include "StatusRow.h"
#include "lvgl.h"

namespace cardmesh::ui {

// Which of this screen's three views is showing. Chat is the default
// (per-channel message log, same as always), paged with Left/Right (see
// ui_main.cpp), same chevron-header convention as SettingsScreen (see
// PagedHeader.h). Channels and Nodes are both real pickers (see
// moveChannelsCursor()/selectedChannelName() and moveNodesCursor()/
// selectedNodeId()) -- this hardware has no pointer/focus input (see
// Footer.h), so Up/Down moves a highlighted row instead and Enter picks
// it: on Channels that switches the send channel, on Nodes it starts
// composing a direct (1:1) message to that node (see ui_main.cpp's
// StartCompose handling and MeshtasticWorker::sendDirectText). Channel
// cycling via Chat's own Up/Down (the quick path that doesn't require
// opening Channels) stays as an alternative, not a replacement.
enum class LoraViewMode { Chat, Channels, Nodes };

// View of CardMesh's direct-LoRa message log (see MeshtasticWorker).
// Deliberately separate from MeshMonitor's own message list, by design --
// the two mesh paths are not merged.
//
// Composing is driven externally (ui_main.cpp owns the enter/cancel/submit
// keyboard logic, since that's shared with EvdevKeyboard's mode switch);
// this class only renders the compose line's current text.
class LoraMessagesScreen {
public:
    explicit LoraMessagesScreen(LoraMessagesModel& model);

    lv_obj_t* screenObj() const { return screen_; }

    // Call periodically from the LVGL timer/main loop; cheap no-op if
    // nothing has changed since the last call.
    void refresh();

    // Shows/hides the compose line and its help text. Only meaningful in
    // Chat view -- ui_main.cpp doesn't start composing from Channels/Nodes.
    void setComposing(bool composing);

    // Updates the compose line's displayed text (only meaningful while
    // setComposing(true) is active).
    void setComposeText(const std::string& text);

    // Updates the "Channel: X" label -- ui_main.cpp owns which channel is
    // currently selected for sending (see MeshtasticWorker::channelNames).
    void setChannelName(const std::string& name);

    // Every channel name this node currently knows (see MeshtasticWorker::
    // channelNames), for the Channels view -- so a channel with no messages
    // yet still gets a row instead of being invisible until its first one
    // arrives. Only needs calling again when the known channel set changes.
    void setKnownChannelNames(std::vector<std::string> names);

    LoraViewMode viewMode() const { return viewMode_; }
    void setViewMode(LoraViewMode mode);

    // Pages to the next/previous view, wrapping (Chat -> Channels -> Nodes
    // -> Chat) -- driven by ui_main.cpp's Left/Right while this screen is
    // active, same chevron-paging convention as SettingsScreen's
    // nextTab()/prevTab(). ui_main.cpp still owns feeding fresh channel
    // names into the Channels view (see setKnownChannelNames) since that
    // comes from MeshtasticWorker, which this class has no access to.
    void nextView();
    void prevView();

    // Moves the highlighted row in the Channels view by delta (wrapping),
    // driven by ui_main.cpp's Up/Down while Channels is showing -- this is
    // what turns the overview into an actual picker: Enter on the
    // highlighted row (see selectedChannelName(), used by ui_main.cpp's
    // StartCompose handling) switches the send channel and jumps back to
    // Chat, instead of channel selection only ever happening by cycling
    // blind in Chat view.
    void moveChannelsCursor(int delta);

    // The channel name currently highlighted in the Channels view, or an
    // empty string if Channels isn't showing or has no rows yet.
    std::string selectedChannelName() const;

    // Same convention as moveChannelsCursor(), for the Nodes view.
    void moveNodesCursor(int delta);

    // The node ID currently highlighted in the Nodes view, or 0 (never a
    // real node ID, see MeshtasticWorker's generateNodeNum()) if Nodes
    // isn't showing or has no rows yet.
    std::uint32_t selectedNodeId() const;

private:
    void build();
    void refreshChat();
    void refreshChannels();
    void refreshNodes();
    void applyChannelsCursorHighlight();
    void applyNodesCursorHighlight();

    LoraMessagesModel& model_;

    lv_obj_t* screen_ = nullptr;
    std::unique_ptr<PagedHeader> pagedHeader_;
    lv_obj_t* statusLabel_ = nullptr;
    lv_obj_t* channelLabel_ = nullptr;
    lv_obj_t* list_ = nullptr;
    lv_obj_t* composeLabel_ = nullptr;
    std::unique_ptr<StatusRow> statusRow_;
    std::unique_ptr<Footer> footer_;

    std::size_t lastRenderedCount_ = 0;
    std::string lastStatusMessage_;
    bool composing_ = false;

    LoraViewMode viewMode_ = LoraViewMode::Chat;
    std::vector<std::string> knownChannelNames_;
    // Signatures of the last rendered Channels/Nodes snapshot, so refresh()
    // only rebuilds the list when something actually changed -- unlike Chat
    // (append-only), both of these re-render their full contents every time
    // because existing rows can change in place (a channel's last message,
    // a node's last-heard time), not just grow.
    std::string lastRenderedChannelsSignature_;
    std::string lastRenderedNodesSignature_;

    // Parallel arrays, one entry per currently-displayed Channels row (see
    // refreshChannels()/applyChannelsCursorHighlight()) -- this hardware
    // has no pointer input, so the "cursor" is just an index moved by
    // moveChannelsCursor(), highlighted the same way SettingsScreen
    // highlights its own selected row (accentDim() fill, "> " prefix).
    std::size_t channelsCursor_ = 0;
    std::vector<lv_obj_t*> channelRowObjs_;
    std::vector<std::string> channelRowBaseText_;
    std::vector<bool> channelRowHasMessage_;
    std::vector<std::string> channelRowNames_;

    // Same pattern as the Channels arrays above, for the Nodes view.
    std::size_t nodesCursor_ = 0;
    std::vector<lv_obj_t*> nodeRowObjs_;
    std::vector<std::string> nodeRowBaseText_;
    std::vector<std::uint32_t> nodeRowIds_;
};

}  // namespace cardmesh::ui
