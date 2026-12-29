#pragma once

#include <stdint.h>

#define AH_LOG_LINE_MAX 192

typedef struct {
    uint32_t seq;
    uint32_t uptime_ms;
    char level; /* 'I', 'W', 'E' */
    char text[AH_LOG_LINE_MAX];
} ah_log_entry_t;

void ah_log_init(void);
void ah_log_printf(char level, const char *fmt, ...);
/* Copy up to `max` entries with seq > since_seq (oldest first).
 * Returns the number of entries copied; *out_next receives the last seq
 * copied, or since_seq when nothing was copied. */
int ah_log_since(uint32_t since_seq, ah_log_entry_t *out, int max,
                 uint32_t *out_next);
/* Copy the newest `max` entries (oldest first).  Returns count; *out_next is
 * the newest seq in the buffer. */
int ah_log_tail(ah_log_entry_t *out, int max, uint32_t *out_next);
uint32_t ah_log_latest_seq(void);
