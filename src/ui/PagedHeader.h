#pragma once

#include <string>

#include "lvgl.h"

namespace cardmesh::ui {

// Chevron-paged title ("< Name >"), the same visual element
// SettingsScreen's own header introduced (see its git history: replaced an
// lv_tabview button row that couldn't fit "MeshMonitor" in one segment) --
// generalized so any screen can show it with one consistent style.
//
// Purely a display widget: real paging logic (what Left/Right actually
// does, and whether this screen even has more than one page) stays with
// the owning screen or ui_main.cpp, same division of responsibility as
// Footer (setItems). Call setPageName() whenever the active page changes;
// a screen with only one page (e.g. MapScreen) just calls it once and
// shows static chevrons for visual consistency with every other screen,
// even though nothing is actually behind them to page to.
class PagedHeader {
public:
    PagedHeader(lv_obj_t* parent, int marginLeft, int topY);

    void setPageName(const std::string& name);

private:
    lv_obj_t* leftChevron_ = nullptr;
    lv_obj_t* nameLabel_ = nullptr;
    lv_obj_t* rightChevron_ = nullptr;
};

}  // namespace cardmesh::ui
