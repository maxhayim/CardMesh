#include "PagedHeader.h"

#include "Theme.h"

namespace cardmesh::ui {

PagedHeader::PagedHeader(lv_obj_t* parent, int marginLeft, int topY) {
    lv_obj_t* bar = lv_obj_create(parent);
    lv_obj_set_size(bar, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_style_bg_opa(bar, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(bar, 0, 0);
    lv_obj_set_style_pad_all(bar, 0, 0);
    lv_obj_set_style_pad_column(bar, 4, 0);
    lv_obj_set_flex_flow(bar, LV_FLEX_FLOW_ROW);
    lv_obj_clear_flag(bar, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_align(bar, LV_ALIGN_TOP_LEFT, marginLeft, topY);

    leftChevron_ = lv_label_create(bar);
    lv_label_set_text(leftChevron_, LV_SYMBOL_LEFT);
    lv_obj_set_style_text_color(leftChevron_, theme::accent(), 0);

    nameLabel_ = lv_label_create(bar);
    lv_obj_set_style_text_color(nameLabel_, theme::accent(), 0);

    rightChevron_ = lv_label_create(bar);
    lv_label_set_text(rightChevron_, LV_SYMBOL_RIGHT);
    lv_obj_set_style_text_color(rightChevron_, theme::accent(), 0);
}

void PagedHeader::setPageName(const std::string& name) { lv_label_set_text(nameLabel_, name.c_str()); }

}  // namespace cardmesh::ui
