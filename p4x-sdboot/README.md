# P4X SD Boot Manager

Source for the graphical multi-firmware boot manager for the M5Stack CoreP4X
(ESP32-P4, 16 MB flash). See the repository root
[`README.md`](../README.md) and [`docs/USAGE.md`](../docs/USAGE.md) for the
complete guide.

## How it works

- Flash `factory` holds this boot manager (1 MB partition; the image is about
  950 KB).
- Flash `ota_0` holds the active firmware (`0x9F0000` = 10,420,224 bytes).
- `bootloader_components/main/bootloader_start.c` replaces the second-stage
  bootloader. It boots `ota_0` only when the RTC/LP store register contains
  the one-shot magic `0x50345842`, clears the request, and otherwise boots
  `factory`.
- `main/fwlib.c` scans `/sdcard/firmware/*.bin`, validates ESP32-P4 app
  images including their appended SHA-256, saves the current image, writes
  the selected image into `ota_0`, verifies it, and writes the one-shot boot
  request.
- `main/bootmgr_ui.c` implements the 480x480 LVGL menu and touch input.
- `main/bootmgr_console.c` provides a 115200 baud USB-Serial-JTAG recovery
  console, sanitises the USB-Serial/JTAG interrupt state left by the official
  UIFlow MicroPython image after a reset, and implements the raw `upload`
  maintenance command.
- `main/bootmgr_sd.c` mounts the SPI SD card with automatic formatting
  disabled.

## Build

Requires ESP-IDF 5.5.4, target `esp32p4`. The component manager fetches LVGL
9.5, esp_lvgl_port 2.8, and esp_lcd_touch 1.2.1 on the first build.

```powershell
idf.py -B build -D IDF_TARGET=esp32p4 build
```

Outputs are under `build/`: `bootloader/bootloader.bin`,
`partition_table/partition-table.bin`, and `p4x_sdboot.bin`. Do not flash the
VCube project's own bootloader or partition table on a device using this
layout.

`partitions.csv` is the main table written at `0x9000`. The optional
`partitions_uiflow_aux.csv` is a second table written at `0x8000` for the
official UIFlow image; it points its `nvs` label at UIFlow's isolated
`0x1C0000` NVS partition. The optional `sys`, `uiflow_nvs` and `vfs` contents
are not part of this source repository. See
[`docs/OFFICIAL_SYSTEMS.md`](../docs/OFFICIAL_SYSTEMS.md).

The copied `components/m5_bsp_corep4x` is adapted to the IDF 5.5.4 DSI API and
retains its original SPDX headers. It came from the V-Cube public source tree,
which in turn took it from M5Stack's CoreP4X user demo.

## Serial console

Connect USB-C Data, open 115200 8N1, DTR/RTS off. Type `help` for commands:
`status`, `list`, `rescan`, `install <0-based index>`, `backup`, `boot`,
`reboot`, `upload <path> <size>`, plus debug helpers `tap <x> <y>` and `shot`.
The `upload` command is a raw 2048-byte block protocol used by
`tools/upload_bootmgr.py`.

Installation is an asynchronous task. The prompt returns immediately; use the
screen progress, `P4X-FWLIB: installed ...`, and the application boot log to
confirm completion.
