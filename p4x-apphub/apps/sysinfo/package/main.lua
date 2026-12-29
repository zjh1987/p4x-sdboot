-- 系统信息面板：网络、SD 卡、内存与运行时间
local root = lv_scr_act()
lv_obj_clean(root)
lv_obj_set_style_bg_color(root, 0x0F1218, 0)
lv_obj_set_style_bg_opa(root, 255, 0)

local title = lv_label_create(root)
lv_label_set_text(title, "系统信息")
lv_obj_set_style_text_color(title, 0xFFFFFF, 0)
lv_obj_set_style_text_font(title, LV_FONT_P4X_24, 0)
lv_obj_set_pos(title, 22, 18)

local body = lv_label_create(root)
lv_obj_set_style_text_color(body, 0xC7D2E5, 0)
lv_obj_set_style_text_font(body, LV_FONT_MONTSERRAT_16, 0)
lv_obj_set_pos(body, 22, 68)

local function refresh()
  local info = sys.info()
  local _, psram = sys.heap()
  lv_label_set_text(body, string.format(
    "IP: %s\nMAC: %s\nFirmware: %s\nHeap: %d KB\nPSRAM free: %d KB\nSD: %s (%d MB free)\nUptime: %d s",
    info.ip ~= "" and info.ip or "-", info.mac, info.version,
    math.floor(info.heap_free / 1024),
    math.floor(psram / 1024),
    info.sd_mounted and "mounted" or "missing",
    info.sd_free_mb,
    math.floor(info.uptime_ms / 1000)))
end
refresh()

local t = tmr.create()
t:alarm(1000, tmr.ALARM_AUTO, refresh)
