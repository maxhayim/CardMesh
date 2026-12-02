#pragma once

#include <cstddef>
#include <memory>
#include <string>
#include <vector>

#include "Footer.h"
#include "LoraMessagesModel.h"
#include "lvgl.h"

namespace cardmesh::ui {

// Which of this screen's three views is showing. Chat is the default
// (per-channel message log, same as always); Channels and Nodes are
// glanceable overviews toggled with 'L'/'N' (see ui_main.cpp) -- neither
// is a picker (this hardware has no pointer/focus input, see Footer.h),
// so switching the active channel still only happens via Z/C in Chat view.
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

private:
    void build();
    void refreshChat();
    void refreshChannels();
    void refreshNodes();
    // Recolors the Chat/Nodes/Chans tab strip so the active one reads in
    // accent green and the others dim -- the only thing that needs to
    // change on a view switch, since the labels themselves are static.
    void updateTabHighlight();

    LoraMessagesModel& model_;

    lv_obj_t* screen_ = nullptr;
    lv_obj_t* tabBar_ = nullptr;
    lv_obj_t* tabChatLabel_ = nullptr;
    lv_obj_t* tabNodesLabel_ = nullptr;
    lv_obj_t* tabChannelsLabel_ = nullptr;
    lv_obj_t* statusLabel_ = nullptr;
    lv_obj_t* channelLabel_ = nullptr;
    lv_obj_t* list_ = nullptr;
    lv_obj_t* composeLabel_ = nullptr;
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
};

}  // namespace cardmesh::ui
