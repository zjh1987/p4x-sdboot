#include "ah_log.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

#define AH_LOG_RING 200

static ah_log_entry_t s_ring[AH_LOG_RING];
static int s_head; /* next write index */
static int s_count;
static uint32_t s_seq;
static SemaphoreHandle_t s_lock;

void ah_log_init(void)
{
    if (s_lock == NULL) {
        s_lock = xSemaphoreCreateMutex();
    }
    s_head = 0;
    s_count = 0;
    s_seq = 0;
}

static void log_common(char level, const char *line)
{
    if (s_lock == NULL) {
        ah_log_init();
    }
    xSemaphoreTake(s_lock, portMAX_DELAY);
    ah_log_entry_t *e = &s_ring[s_head];
    e->seq = ++s_seq;
    e->uptime_ms = (uint32_t)(esp_timer_get_time() / 1000);
    e->level = level;
    snprintf(e->text, sizeof(e->text), "%s", line);
    s_head = (s_head + 1) % AH_LOG_RING;
    if (s_count < AH_LOG_RING) {
        s_count++;
    }
    xSemaphoreGive(s_lock);
}

void ah_log_printf(char level, const char *fmt, ...)
{
    char line[AH_LOG_LINE_MAX];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    log_common(level, line);
    if (level == 'E') {
        ESP_LOGE("APP", "%s", line);
    } else if (level == 'W') {
        ESP_LOGW("APP", "%s", line);
    }
}

uint32_t ah_log_latest_seq(void)
{
    if (s_lock == NULL) {
        return 0;
    }
    xSemaphoreTake(s_lock, portMAX_DELAY);
    uint32_t seq = s_seq;
    xSemaphoreGive(s_lock);
    return seq;
}

int ah_log_since(uint32_t since_seq, ah_log_entry_t *out, int max,
                 uint32_t *out_next)
{
    int n = 0;
    uint32_t next = since_seq;
    if (s_lock == NULL || out == NULL || max <= 0) {
        if (out_next != NULL) {
            *out_next = since_seq;
        }
        return 0;
    }
    xSemaphoreTake(s_lock, portMAX_DELAY);
    int oldest = (s_count < AH_LOG_RING) ? 0 : s_head;
    for (int i = 0; i < s_count && n < max; i++) {
        const ah_log_entry_t *e = &s_ring[(oldest + i) % AH_LOG_RING];
        if (e->seq > since_seq) {
            out[n++] = *e;
            next = e->seq;
        }
    }
    xSemaphoreGive(s_lock);
    if (out_next != NULL) {
        *out_next = next;
    }
    return n;
}

int ah_log_tail(ah_log_entry_t *out, int max, uint32_t *out_next)
{
    int n = 0;
    if (s_lock == NULL || out == NULL || max <= 0) {
        if (out_next != NULL) {
            *out_next = 0;
        }
        return 0;
    }
    xSemaphoreTake(s_lock, portMAX_DELAY);
    int oldest = (s_count < AH_LOG_RING) ? 0 : s_head;
    int start = (s_count > max) ? (s_count - max) : 0;
    for (int i = start; i < s_count && n < max; i++) {
        out[n++] = s_ring[(oldest + i) % AH_LOG_RING];
    }
    if (out_next != NULL) {
        *out_next = s_seq;
    }
    xSemaphoreGive(s_lock);
    return n;
}
