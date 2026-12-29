-- 网络请求演示：点击按钮用 http.get 获取网页状态
local root = lv_scr_act()
lv_obj_clean(root)
lv_obj_set_style_bg_color(root, 0x0F1218, 0)
lv_obj_set_style_bg_opa(root, 255, 0)

local ip_lbl = lv_label_create(root)
lv_label_set_text(ip_lbl, "IP: " .. (sys.getip() or "未连接"))
lv_obj_set_style_text_color(ip_lbl, 0xFFFFFF, 0)
lv_obj_set_style_text_font(ip_lbl, LV_FONT_MONTSERRAT_20, 0)
lv_obj_align(ip_lbl, LV_ALIGN_TOP_MID, 0, 26)

local btn = lv_button_create(root)
lv_obj_set_size(btn, 220, 60)
lv_obj_align(btn, LV_ALIGN_TOP_MID, 0, 76)
lv_obj_set_style_bg_color(btn, 0x24D6B5, 0)
lv_obj_set_style_bg_opa(btn, 255, 0)
lv_obj_set_style_radius(btn, 16, 0)
lv_obj_set_style_shadow_width(btn, 0, 0)
local btn_lbl = lv_label_create(btn)
lv_label_set_text(btn_lbl, "请求 example.com")
lv_obj_set_style_text_color(btn_lbl, 0x06201C, 0)
lv_obj_set_style_text_font(btn_lbl, LV_FONT_P4X_18, 0)
lv_obj_center(btn_lbl)

local result = lv_label_create(root)
lv_label_set_text(result, "点击按钮开始请求")
lv_obj_set_style_text_color(result, 0x96A2B8, 0)
lv_obj_set_style_text_font(result, LV_FONT_P4X_16, 0)
lv_obj_set_pos(result, 24, 170)
lv_obj_set_size(result, 432, 240)
lv_label_set_long_mode(result, LV_LABEL_LONG_MODE_WRAP)

lv_obj_add_event_cb(btn, function(evt)
  if evt == LV_EVENT_CLICKED then
    lv_label_set_text(result, "请求中...")
    local code, body = http.get("http://example.com/", { timeout = 8000 })
    if code then
      lv_label_set_text(result, "HTTP " .. code .. "\n" .. string.sub(body or "", 1, 180))
      print("http.get example.com ->", code, #(body or ""))
    else
      lv_label_set_text(result, "请求失败：" .. tostring(body))
      print("http.get failed:", tostring(body))
    end
  end
end, LV_EVENT_CLICKED)
