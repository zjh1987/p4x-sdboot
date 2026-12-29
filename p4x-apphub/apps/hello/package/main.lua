-- 你好世界：文字 + 每秒计数
local root = lv_scr_act()
lv_obj_clean(root)
lv_obj_set_style_bg_color(root, 0x0F1218, 0)
lv_obj_set_style_bg_opa(root, 255, 0)

local card = lv_obj_create(root)
lv_obj_set_size(card, 400, 260)
lv_obj_align(card, LV_ALIGN_CENTER, 0, -20)
lv_obj_set_style_bg_color(card, 0x1B2230, 0)
lv_obj_set_style_bg_opa(card, 255, 0)
lv_obj_set_style_radius(card, 20, 0)
lv_obj_set_style_border_width(card, 1, 0)
lv_obj_set_style_border_color(card, 0x303A50, 0)
lv_obj_remove_flag(card, LV_OBJ_FLAG_SCROLLABLE)

local title = lv_label_create(card)
lv_label_set_text(title, "你好，P4X AppHub！")
lv_obj_set_style_text_color(title, 0xFFFFFF, 0)
lv_obj_set_style_text_font(title, LV_FONT_P4X_24, 0)
lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 34)

local tick = 0
local sub = lv_label_create(card)
lv_label_set_text(sub, "已运行 0 秒")
lv_obj_set_style_text_color(sub, 0x24D6B5, 0)
lv_obj_set_style_text_font(sub, LV_FONT_P4X_18, 0)
lv_obj_align(sub, LV_ALIGN_CENTER, 0, 14)

local t = tmr.create()
t:alarm(1000, tmr.ALARM_AUTO, function()
  tick = tick + 1
  lv_label_set_text(sub, "已运行 " .. tick .. " 秒")
end)

local hint = lv_label_create(root)
lv_label_set_text(hint, "点击左下角“返回”回到应用列表")
lv_obj_set_style_text_color(hint, 0x96A2B8, 0)
lv_obj_set_style_text_font(hint, LV_FONT_P4X_16, 0)
lv_obj_align(hint, LV_ALIGN_BOTTOM_MID, 0, -24)
