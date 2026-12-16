#pragma once

#include <cstddef>
#include <memory>
#include <string>

#include "Footer.h"
#include "MeshCoreMessagesModel.h"
#include "PagedHeader.h"
#include "StatusRow.h"
#include "lvgl.h"

namespace cardmesh::ui {

// Chat is the default; Nodes is a glanceable, read-only list of senders
// heard directly, paged with Left/Right (see ui_main.cpp), same
// chevron-header convention as SettingsScreen/LoraMessagesScreen (see
// PagedHeader.h) -- there's no Channels view here the way
// LoraMessagesScreen has one, since MeshCore currently only ever knows
// "Public" (see KnownMeshCoreChannel), so a channel overview would just be
// one row.
enum class MeshCoreViewMode { Chat, Nodes };

// View of direct MeshCore GRP_TXT traffic (see MeshCoreWorker). Composing
// is driven externally (ui_main.cpp), same pattern as
// LoraMessagesScreen/MeshMonitorMessagesScreen.
class MeshCoreMessagesScreen {
public:
    explicit MeshCoreMessagesScreen(MeshCoreMessagesModel& model);

    lv_obj_t* screenObj() const { return screen_; }

    void refresh();

    void setComposing(bool composing);
    void setComposeText(const std::string& text);

    // Updates the "Channel: X" label -- ui_main.cpp owns which channel is
    // currently selected for sending (see MeshCoreWorker::channelNames).
    void setChannelName(const std::string& name);

    MeshCoreViewMode viewMode() const { return viewMode_; }
    void setViewMode(MeshCoreViewMode mode);

    // Pages to the next/previous view, wrapping (Chat <-> Nodes) -- see
    // LoraMessagesScreen::nextView()/prevView for the identical convention.
    void nextView();
    void prevView();

private:
    void build();
    void refreshChat();
    void refreshNodes();

    MeshCoreMessagesModel& model_;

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

    MeshCoreViewMode viewMode_ = MeshCoreViewMode::Chat;
    std::string lastRenderedNodesSignature_;
};

}  // namespace cardmesh::ui
