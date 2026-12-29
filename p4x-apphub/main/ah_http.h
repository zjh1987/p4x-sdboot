#pragma once

#include "esp_err.h"

/* Start the HTTP server (web IDE + REST API) on port 80. */
esp_err_t ah_http_start(void);
