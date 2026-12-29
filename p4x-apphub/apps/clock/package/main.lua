-- 数字时钟：设备获取 IP 后会自动 NTP 对时（中国时区）
local root = lv_scr_act()
lv_obj_clean(root)
lv_obj_set_style_bg_color(root, 0x000000, 0)
lv_obj_set_style_bg_opa(root, 255, 0)

local time_lbl = lv_label_create(root)
lv_label_set_text(time_lbl, "00:00:00")
lv_obj_set_style_text_color(time_lbl, 0x24D6B5, 0)
lv_obj_set_style_text_font(time_lbl, LV_FONT_MONTSERRAT_48, 0)
lv_obj_align(time_lbl, LV_ALIGN_CENTER, 0, -24)

local date_lbl = lv_label_create(root)
lv_label_set_text(date_lbl, "----/--/--")
lv_obj_set_style_text_color(date_lbl, 0x8E9BB2, 0)
lv_obj_set_style_text_font(date_lbl, LV_FONT_MONTSERRAT_20, 0)
lv_obj_align(date_lbl, LV_ALIGN_CENTER, 0, 40)

local t = tmr.create()
t:alarm(500, tmr.ALARM_AUTO, function()
  local lt = sys.localtime()
  if lt then
    lv_label_set_text(time_lbl, string.format("%02d:%02d:%02d", lt.hour, lt.min, lt.sec))
    lv_label_set_text(date_lbl, string.format("%04d-%02d-%02d", lt.year, lt.month, lt.day))
  end
end)
