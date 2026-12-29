# Third-Party Notices

P4X AppHub is distributed under the MIT License (see `LICENSE`). It includes or
links against the following third-party components, each under its own license:

| Component | Location | License | Origin |
|---|---|---|---|
| `m5_bsp_corep4x` board support | `components/m5_bsp_corep4x/` | MIT | M5Stack CoreP4X UserDemo / V-Cube firmware / p4x-sdboot |
| Ethernet RMII pin map and IP101 setup | `main/ah_net.c` | MIT | Adapted from V-Cube firmware (`vc_net.c`) |
| Lua 5.4.7 | `components/lua/lua-5.4.7/` | MIT | https://www.lua.org/ |
| LVGL 9.5.0 | managed component | MIT | https://lvgl.io/ |
| `espressif/esp_lvgl_port` 2.8.0 | managed component | Apache-2.0 | Espressif Systems |
| `espressif/esp_lcd_touch` 1.2.1 | managed component | Apache-2.0 | Espressif Systems |
| Noto Sans SC (generated fonts) | `main/fonts/p4x_font_cn_*.c` | SIL Open Font License 1.1 | Google / Adobe |
| ESP-IDF 5.5.4 | SDK | Apache-2.0 | Espressif Systems |

The generated LVGL fonts (`p4x_font_cn_16.c`, `p4x_font_cn_18.c`,
`p4x_font_cn_24.c`) were produced with `lv_font_conv` from Noto Sans SC
Regular, covering ASCII, common punctuation/symbols and the 3000 most common
Simplified Chinese characters.

This project is not an official product of M5Stack or Espressif Systems.
