#include "bootmgr_console.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bootmgr_sd.h"
#include "bootmgr_ui.h"
#include "driver/usb_serial_jtag.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_lvgl_port.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "fwlib.h"
#include "lvgl.h"
#include "esp_private/periph_ctrl.h"
#include "hal/usb_serial_jtag_ll.h"

static const char *TAG = "P4X-CONSOLE";

static void console_write(const char *text)
{
    fputs(text, stdout);
    fflush(stdout);
}

static uint32_t crc32_update(uint32_t crc, const uint8_t *data, size_t len)
{
    crc = ~crc;
    for (size_t i = 0; i < len; i++) {
        crc ^= data[i];
        for (int bit = 0; bit < 8; bit++) {
            crc = (crc & 1u) ? ((crc >> 1) ^ 0xEDB88320u) : (crc >> 1);
        }
    }
    return ~crc;
}

static bool serial_read_exact(uint8_t *buf, size_t len, uint32_t timeout_ms)
{
    size_t got = 0;
    TickType_t last = xTaskGetTickCount();
    while (got < len) {
        const int r = usb_serial_jtag_read_bytes(buf + got, (uint32_t)(len - got),
                                                 pdMS_TO_TICKS(50));
        if (r > 0) {
            got += (size_t)r;
            last = xTaskGetTickCount();
        } else if ((xTaskGetTickCount() - last) > pdMS_TO_TICKS(timeout_ms)) {
            return false;
        }
    }
    return true;
}

static bool serial_write_all(const uint8_t *buf, size_t len)
{
    size_t sent = 0;
    while (sent < len) {
        const int r = usb_serial_jtag_write_bytes(buf + sent, len - sent,
                                                  pdMS_TO_TICKS(500));
        if (r <= 0) {
            return false;
        }
        sent += (size_t)r;
    }
    return true;
}

/* Raw block upload used only by the local maintenance tool.  The host sends
 * one 2048-byte block after each 'K' acknowledgement.  All logging is muted
 * during the transfer so the serial stream contains only these bytes. */
static void do_upload(const char *path, uint32_t size)
{
    if (!bootmgr_sd_mounted()) {
        console_write("ERR sd not mounted\n");
        return;
    }
    if (strncmp(path, "/sdcard/", 8) != 0) {
        console_write("ERR path must be under /sdcard/\n");
        return;
    }
    if (bootmgr_ui_busy()) {
        console_write("ERR busy\n");
        return;
    }

    FILE *f = fopen(path, "wb");
    if (f == NULL) {
        printf("ERR open %s failed\n", path);
        fflush(stdout);
        return;
    }
    const uint32_t block = 2048;
    uint8_t *buf = malloc(block);
    if (buf == NULL) {
        fclose(f);
        console_write("ERR no memory\n");
        return;
    }

    esp_log_level_set("*", ESP_LOG_NONE);
    vTaskDelay(pdMS_TO_TICKS(80));
    console_write("READY\n");

    uint32_t remaining = size;
    uint32_t crc = 0;
    bool ok = true;
    while (remaining > 0) {
        const uint32_t want = remaining > block ? block : remaining;
        if (!serial_read_exact(buf, want, 15000)) {
            ok = false;
            break;
        }
        if (fwrite(buf, 1, want, f) != want) {
            ok = false;
            break;
        }
        crc = crc32_update(crc, buf, want);
        const uint8_t ack = 'K';
        if (!serial_write_all(&ack, 1)) {
            ok = false;
            break;
        }
        remaining -= want;
    }
    if (ok && fflush(f) != 0) {
        ok = false;
    }
    fclose(f);
    free(buf);

    if (ok) {
        printf("UPLOAD_OK %u %08x\n", (unsigned)size, (unsigned)crc);
        fflush(stdout);
    } else {
        remove(path);
        printf("ERR upload failed at %u bytes remaining\n", (unsigned)remaining);
        fflush(stdout);
    }
    esp_log_level_set("*", ESP_LOG_INFO);
}

static void print_status(void)
{
    const bootmgr_installed_t *inst = fwlib_installed();
    printf("version   : p4x-sdboot 1.0.0\n");
    printf("sd        : %s",
           bootmgr_sd_mounted() ? "mounted" : "not mounted");
    if (bootmgr_sd_mounted()) {
        printf(" (%u MB)", (unsigned)bootmgr_sd_capacity_mb());
    }
    printf("\n");
    printf("firmwares : %d in " FW_DIR "\n", fwlib_count());
    printf("slot      : ota_0, %u bytes\n", (unsigned)inst->partition_size);
    if (inst->valid) {
        printf("installed : %s %s (%u bytes)\n", inst->project, inst->version,
               (unsigned)inst->size);
        printf("sha256    : ");
        for (int i = 0; i < 32; i++) {
            printf("%02x", inst->sha256[i]);
        }
        printf("\n");
    } else {
        printf("installed : none\n");
    }
    printf("job       : %s\n", bootmgr_ui_busy() ? "busy" : "idle");
    fflush(stdout);
}

static void print_list(void)
{
    const int count = fwlib_count();
    if (count == 0) {
        printf("no firmware files in " FW_DIR "\n");
        return;
    }
    for (int i = 0; i < count; i++) {
        const bootmgr_fw_t *fw = fwlib_get(i);
        if (fw == NULL) {
            continue;
        }
        if (fw->valid) {
            printf("%2d  %-24s %-12s %9u  %s\n", i, fw->project, fw->version,
                   (unsigned)fw->size, fw->file);
        } else {
            printf("%2d  INVALID  %-32s %9u  %s (%s)\n", i, fw->file,
                   (unsigned)fw->size, fwlib_error_str(fw->error), fw->file);
        }
    }
    fflush(stdout);
}

static void print_help(void)
{
    printf("commands:\n"
           "  help                 this help\n"
           "  status               boot manager / SD / installed image state\n"
           "  list                 list " FW_DIR " (.bin files)\n"
           "  rescan               remount SD and refresh the list\n"
           "  install <index>      validate, backup current, install into ota_0 and boot\n"
           "  backup               save the installed image to " FW_DIR "\n"
           "  boot                 boot the installed image once\n"
           "  reboot               reboot without a boot request (back to this menu)\n"
           "  tap <x> <y>          inject a tap (automation/debug, logical screen coords)\n"
           "  shot                 send the current screen as raw RGB565 over USB\n"
           "  upload <path> <size> raw block upload (maintenance, host waits for READY)\n"
           "The screen is the primary UI; these commands are for recovery/testing.\n");
    fflush(stdout);
}

static void send_shot(void)
{
    if (bootmgr_ui_busy()) {
        console_write("busy: wait for the current job\n");
        return;
    }
    if (!lvgl_port_lock(0)) {
        console_write("shot: LVGL not running\n");
        return;
    }
    /*
     * LVGL's own heap is small.  Build a snapshot draw buffer directly in
     * PSRAM instead of asking LVGL to allocate a 460 KB image from its pool.
     */
    const uint32_t w = 480;
    const uint32_t h = 480;
    const lv_color_format_t cf = LV_COLOR_FORMAT_RGB565;
    const uint32_t stride = lv_draw_buf_width_to_stride(w, cf);
    const uint32_t bytes = stride * h;
    if (bytes == 0) {
        lvgl_port_unlock();
        console_write("shot: bad stride\n");
        return;
    }
    void *mem = heap_caps_aligned_alloc(64, bytes + 64,
                                        MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (mem == NULL) {
        lvgl_port_unlock();
        console_write("shot: no PSRAM for snapshot\n");
        return;
    }
    lv_draw_buf_t db;
    lv_draw_buf_init(&db, w, h, cf, stride, mem, bytes + 64);
    const lv_result_t result = lv_snapshot_take_to_draw_buf(
        lv_screen_active(), cf, &db);
    lvgl_port_unlock();
    if (result != LV_RESULT_OK) {
        heap_caps_free(mem);
        console_write("shot: snapshot failed\n");
        return;
    }

    /* No ESP_LOG output while raw binary is on the wire. */
    esp_log_level_set("*", ESP_LOG_NONE);
    vTaskDelay(pdMS_TO_TICKS(30));
    printf("SHOT_BEGIN %u %u %u\n", (unsigned)w, (unsigned)h, (unsigned)stride);
    fflush(stdout);
    const uint8_t *p = db.data;
    size_t left = bytes;
    while (left > 0) {
        const size_t chunk = left > 4096 ? 4096 : left;
        const int n = usb_serial_jtag_write_bytes(p, chunk, pdMS_TO_TICKS(500));
        if (n <= 0) {
            break;
        }
        p += n;
        left -= (size_t)n;
    }
    printf("\nSHOT_END\n");
    fflush(stdout);
    esp_log_level_set("*", ESP_LOG_INFO);
    heap_caps_free(mem);
    console_write("shot: sent\n");
}

static void handle_line(char *line)
{
    char *save = NULL;
    char *argv[4] = {0};
    int argc = 0;
    for (char *tok = strtok_r(line, " \t", &save);
         tok != NULL && argc < 4;
         tok = strtok_r(NULL, " \t", &save)) {
        argv[argc++] = tok;
    }
    if (argc == 0) {
        return;
    }
    if (strcmp(argv[0], "help") == 0 || strcmp(argv[0], "?") == 0) {
        print_help();
    } else if (strcmp(argv[0], "status") == 0) {
        print_status();
    } else if (strcmp(argv[0], "list") == 0) {
        print_list();
    } else if (strcmp(argv[0], "rescan") == 0) {
        if (bootmgr_ui_busy()) {
            console_write("busy\n");
        } else {
            bootmgr_ui_refresh();
            print_status();
        }
    } else if (strcmp(argv[0], "install") == 0 && argc >= 2) {
        const int index = (int)strtol(argv[1], NULL, 10);
        if (bootmgr_ui_start_install(index)) {
            printf("install started: index %d; the selected system will boot\n", index);
            fflush(stdout);
        } else {
            printf("install rejected (busy or invalid index %d)\n", index);
            fflush(stdout);
        }
    } else if (strcmp(argv[0], "backup") == 0) {
        if (bootmgr_ui_start_backup()) {
            console_write("backup started\n");
        } else {
            console_write("backup rejected (busy, no installed app, or no SD)\n");
        }
    } else if (strcmp(argv[0], "boot") == 0) {
        if (bootmgr_ui_busy()) {
            console_write("busy\n");
        } else {
            const fw_err_t err = fwlib_boot_installed();
            printf("boot failed: %s\n", fwlib_error_str(err));
            fflush(stdout);
        }
    } else if (strcmp(argv[0], "reboot") == 0) {
        console_write("rebooting to the boot manager\n");
        vTaskDelay(pdMS_TO_TICKS(50));
        fwlib_reboot_to_menu();
    } else if (strcmp(argv[0], "tap") == 0 && argc >= 3) {
        const int x = (int)strtol(argv[1], NULL, 10);
        const int y = (int)strtol(argv[2], NULL, 10);
        bootmgr_ui_inject_tap(x, y);
        printf("tap injected at %d,%d\n", x, y);
        fflush(stdout);
    } else if (strcmp(argv[0], "shot") == 0) {
        send_shot();
    } else if (strcmp(argv[0], "upload") == 0 && argc >= 3) {
        const uint32_t size = (uint32_t)strtoul(argv[2], NULL, 10);
        do_upload(argv[1], size);
    } else {
        console_write("unknown command; type help\n");
    }
}

static void console_task(void *arg)
{
    (void)arg;
    char line[256];
    size_t n = 0;
    uint8_t buf[32];
    console_write("\np4x> ");
    for (;;) {
        const int r = usb_serial_jtag_read_bytes(buf, sizeof(buf),
                                                 pdMS_TO_TICKS(100));
        for (int i = 0; i < r; i++) {
            const char c = (char)buf[i];
            if (c == '\r' || c == '\n') {
                if (n > 0) {
                    line[n] = '\0';
                    console_write("\n");
                    handle_line(line);
                    n = 0;
                }
                console_write("p4x> ");
            } else if (c == '\b' || c == 127) {
                if (n > 0) {
                    n--;
                    console_write("\b \b");
                }
            } else if (c >= 32 && c < 127) {
                if (n < sizeof(line) - 1) {
                    line[n++] = c;
                    printf("%c", c);
                    fflush(stdout);
                }
            }
        }
    }
}

void bootmgr_console_start(void)
{
    /* The official UIFlow firmware runs MicroPython's own USB-Serial/JTAG
     * REPL.  After its run, some USB-Serial/JTAG interrupt-mask/status state
     * can survive a software reset and makes the interrupt watchdog fire
     * inside usb_serial_jtag_driver_install.  Mask, drain and clear the
     * peripheral before letting the IDF driver touch it. */
    int __DECLARE_RCC_ATOMIC_ENV __attribute__((unused));
    usb_serial_jtag_ll_enable_bus_clock(true);
    usb_serial_jtag_ll_disable_intr_mask(USB_SERIAL_JTAG_LL_INTR_MASK);
    uint8_t stale[64];
    while (usb_serial_jtag_ll_rxfifo_data_available()) {
        (void)usb_serial_jtag_ll_read_rxfifo(stale, sizeof(stale));
    }
    usb_serial_jtag_ll_clr_intsts_mask(USB_SERIAL_JTAG_LL_INTR_MASK);

    usb_serial_jtag_driver_config_t cfg = USB_SERIAL_JTAG_DRIVER_CONFIG_DEFAULT();
    cfg.rx_buffer_size = 16384;
    cfg.tx_buffer_size = 4096;
    esp_err_t err = usb_serial_jtag_driver_install(&cfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "usb serial driver: %s", esp_err_to_name(err));
        return;
    }
    if (xTaskCreate(console_task, "p4x_console", 10240, NULL, 3, NULL) != pdPASS) {
        ESP_LOGE(TAG, "console task allocation failed");
    }
}
