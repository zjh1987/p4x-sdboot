# Third-party components and licenses

The original code in this repository is released under the MIT License in
[`LICENSE`](LICENSE). Third-party files and build-time dependencies remain
under their own licenses. Full license texts are in [`LICENSES/`](LICENSES/).

| Component / material | Where used | License | Upstream |
|---|---|---|---|
| V-Cube firmware | `patches/vcube-1.0.0.patch`; `p4x-sdboot/components/m5_bsp_corep4x` is taken from its source tree | MIT | https://github.com/VergiliousWong/vcube-firmware |
| M5Stack CoreP4X board support | `p4x-sdboot/components/m5_bsp_corep4x` | MIT and Apache-2.0 per source-file SPDX header | https://github.com/m5stack/M5CoreP4X-UserDemo |
| ESP-IDF 5.5.4 and example bootloader API | Custom bootloader structure and build system | Apache-2.0 | https://github.com/espressif/esp-idf |
| LVGL 9.5 | `p4x-sdboot` and `p4x-lab-demo` UI | MIT | https://github.com/lvgl/lvgl |
| esp_lvgl_port 2.8 | Fetched by the ESP-IDF component manager at build time | Apache-2.0 | https://github.com/espressif/esp-bsp |
| esp_lcd_touch 1.2.1 | Fetched by the ESP-IDF component manager at build time; required by the BSP | Apache-2.0 | https://components.espressif.com/components/espressif/esp_lcd_touch |
| Noto Sans SC | Subset and converted to LVGL bitmap fonts in `p4x-sdboot/main/fonts` and `p4x-lab-demo/main/fonts` | SIL Open Font License 1.1 | https://fonts.google.com/noto/specimen/Noto+Sans+SC |

The generated LVGL font files are derived from `noto-sans-sc-16c.ttf` using
`lv_font_conv`; the OFL notice, including the reserved font name requirement,
is retained in `LICENSES/OFL-NotoSansSC.txt`.

ESP-IDF, LVGL, esp_lvgl_port, and esp_lcd_touch are not vendored in this
repository. They are downloaded by the ESP-IDF component manager according to
the manifests under each project's `main/idf_component.yml`. The license files
for the exact dependency versions used for the 1.0.0 test builds are copied
under `LICENSES/` for convenience.

The `m5_bsp_corep4x` files retain their original copyright and SPDX headers.
See `LICENSES/Apache-2.0.txt`, `LICENSES/M5Stack-MIT.txt`,
`LICENSES/V-Cube-MIT.txt`, `LICENSES/LVGL-MIT.txt`,
`LICENSES/esp_lvgl_port-Apache-2.0.txt`,
`LICENSES/esp_lcd_touch-Apache-2.0.txt`, and
`LICENSES/OFL-NotoSansSC.txt`.
