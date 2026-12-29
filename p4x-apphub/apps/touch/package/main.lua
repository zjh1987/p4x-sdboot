-- 触摸交互演示：按钮点击计数、滑块与进度条
local root = lv_scr_act()
lv_obj_clean(root)
lv_obj_set_style_bg_color(root, 0x0F1218, 0)
lv_obj_set_style_bg_opa(root, 255, 0)

local btn = lv_button_create(root)
lv_obj_set_size(btn, 260, 84)
lv_obj_align(btn, LV_ALIGN_TOP_MID, 0, 40)
lv_obj_set_style_bg_color(btn, 0x24D6B5, 0)
lv_obj_set_style_bg_opa(btn, 255, 0)
lv_obj_set_style_radius(btn, 20, 0)
lv_obj_set_style_shadow_width(btn, 0, 0)

local count = 0
local lbl = lv_label_create(btn)
lv_label_set_text(lbl, "点我: 0")
lv_obj_set_style_text_color(lbl, 0x06201C, 0)
lv_obj_set_style_text_font(lbl, LV_FONT_P4X_24, 0)
lv_obj_center(lbl)

local bar = lv_bar_create(root)
lv_obj_set_size(bar, 320, 16)
lv_obj_align(bar, LV_ALIGN_CENTER, 0, 30)
lv_bar_set_range(bar, 0, 20)
lv_bar_set_value(bar, 0, LV_ANIM_OFF)

local slider = lv_slider_create(root)
lv_obj_set_size(slider, 320, 12)
lv_obj_align(slider, LV_ALIGN_CENTER, 0, 100)
lv_slider_set_range(slider, 0, 100)
lv_slider_set_value(slider, 50, LV_ANIM_OFF)

local val_lbl = lv_label_create(root)
lv_label_set_text(val_lbl, "滑块: 50")
lv_obj_set_style_text_color(val_lbl, 0x96A2B8, 0)
lv_obj_set_style_text_font(val_lbl, LV_FONT_P4X_16, 0)
lv_obj_align(val_lbl, LV_ALIGN_CENTER, 0, 140)

lv_obj_add_event_cb(btn, function(evt)
  if evt == LV_EVENT_CLICKED then
    count = count + 1
    lv_label_set_text(lbl, "点我: " .. count)
    lv_bar_set_value(bar, count % 21, LV_ANIM_OFF)
  end
end, LV_EVENT_CLICKED)

lv_obj_add_event_cb(slider, function(evt)
  if evt == LV_EVENT_VALUE_CHANGED then
    local v = lv_slider_get_value(slider)
    lv_label_set_text(val_lbl, "滑块: " .. v)
  end
end, LV_EVENT_VALUE_CHANGED)
