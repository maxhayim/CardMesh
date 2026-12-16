#pragma once

#include <memory>
#include <string>

#include "DashboardModel.h"
#include "Footer.h"
#include "PagedHeader.h"
#include "StatusRow.h"
#include "lvgl.h"

namespace cardmesh::ui {

// The MVP dashboard screen (see the README's "Dashboard" mock). Other
// screens (Channels, Chat, Nodes, Direct Messages, Sources) are not yet
// implemented — see docs/DEVICE_BUILD.md.
class DashboardScreen {
public:
    explicit DashboardScreen(DashboardModel& model);
    ~DashboardScreen();

    // This screen's own LVGL screen object -- pass to lv_screen_load() to
    // make it active. Not loaded automatically by the constructor, so it
    // can be built before it's first shown.
    lv_obj_t* screenObj() const { return screen_; }

    // Call periodically from the LVGL timer/main loop; cheap no-op if the
    // model hasn't changed since the last call.
    void refresh();

private:
    void build();

    DashboardModel& model_;

    lv_obj_t* screen_ = nullptr;

    // Renders emoji inline on sourceLabel_ (see EmojiFont.h), falling back
    // to the normal font for everything else -- LVGL's bundled Montserrat
    // font has no emoji glyphs.
    lv_font_t* sourceLabelFont_ = nullptr;

    std::unique_ptr<PagedHeader> pagedHeader_;
    lv_obj_t* statusDot_ = nullptr;
    lv_obj_t* sourceLabel_ = nullptr;
    std::unique_ptr<StatusRow> statusRow_;
    std::unique_ptr<Footer> footer_;
    lv_obj_t* nodesValue_ = nullptr;
    lv_obj_t* activeValue_ = nullptr;
    lv_obj_t* channelsValue_ = nullptr;
    lv_obj_t* unreadValue_ = nullptr;
    lv_obj_t* updateLabel_ = nullptr;

    bool lastConnected_ = false;
    int lastNodeCount_ = -1;
    int lastActiveCount_ = -1;
    int lastChannelCount_ = -1;
    int lastUnreadCount_ = -1;
    std::string lastSourceName_;
    std::string lastStatusMessage_;
    std::string lastUpdateStatusLine_;
};

}  // namespace cardmesh::ui
