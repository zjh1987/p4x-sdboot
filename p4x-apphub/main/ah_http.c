#include "ah_http.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#include "ah_apps.h"
#include "ah_config.h"
#include "ah_log.h"
#include "ah_lua.h"
#include "ah_net.h"
#include "ah_screen.h"
#include "ah_sd.h"
#include "ah_ui.h"
#include "ah_zip.h"
#include "cJSON.h"
#include "esp_app_desc.h"
#include "esp_chip_info.h"
#include "esp_heap_caps.h"
#include "esp_http_server.h"
#include "esp_idf_version.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "AH-HTTP";

extern const char index_html_start[] asm("_binary_index_html_start");
extern const char index_html_end[] asm("_binary_index_html_end");
extern const char app_js_start[] asm("_binary_app_js_start");
extern const char app_js_end[] asm("_binary_app_js_end");
extern const char style_css_start[] asm("_binary_style_css_start");
extern const char style_css_end[] asm("_binary_style_css_end");

static httpd_handle_t s_server;
static esp_timer_handle_t s_reboot_timer;

/* ------------------------------------------------------------------ helpers */

static const char *status_text(int code)
{
    switch (code) {
    case 200:
        return "200 OK";
    case 201:
        return "201 Created";
    case 202:
        return "202 Accepted";
    case 204:
        return "204 No Content";
    case 400:
        return "400 Bad Request";
    case 404:
        return "404 Not Found";
    case 405:
        return "405 Method Not Allowed";
    case 409:
        return "409 Conflict";
    case 413:
        return "413 Payload Too Large";
    case 500:
        return "500 Internal Server Error";
    default:
        return "200 OK";
    }
}

static esp_err_t send_json(httpd_req_t *req, int code, cJSON *root)
{
    char *text = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    if (text == NULL) {
        return httpd_resp_send_500(req);
    }
    httpd_resp_set_status(req, status_text(code));
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    esp_err_t err = httpd_resp_sendstr(req, text);
    free(text);
    return err;
}

static esp_err_t send_ok(httpd_req_t *req, int code)
{
    cJSON *o = cJSON_CreateObject();
    cJSON_AddBoolToObject(o, "ok", true);
    return send_json(req, code, o);
}

static esp_err_t send_err(httpd_req_t *req, int code, const char *msg)
{
    cJSON *o = cJSON_CreateObject();
    cJSON_AddBoolToObject(o, "ok", false);
    cJSON_AddStringToObject(o, "error", msg != NULL ? msg : "error");
    return send_json(req, code, o);
}

static void copy_str(char *dst, size_t dst_len, const char *src)
{
    if (dst_len == 0) {
        return;
    }
    size_t n = strlen(src);
    if (n >= dst_len) {
        n = dst_len - 1;
    }
    memcpy(dst, src, n);
    dst[n] = '\0';
}

static int hex_val(char c)
{
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

static void url_decode(const char *in, char *out, size_t out_len)
{
    size_t o = 0;
    for (const char *p = in; *p && o + 1 < out_len; p++) {
        if (*p == '%' && hex_val(p[1]) >= 0 && hex_val(p[2]) >= 0) {
            out[o++] = (char)((hex_val(p[1]) << 4) | hex_val(p[2]));
            p += 2;
        } else if (*p == '+') {
            out[o++] = ' ';
        } else {
            out[o++] = *p;
        }
    }
    out[o] = '\0';
}

/* Read a URL-encoded query parameter into out (decoded). */
static bool q_get(httpd_req_t *req, const char *key, char *out, size_t out_len)
{
    if (out_len > 0) {
        out[0] = '\0';
    }
    char query[700];
    if (httpd_req_get_url_query_str(req, query, sizeof(query)) != ESP_OK) {
        return false;
    }
    char raw[500];
    if (httpd_query_key_value(query, key, raw, sizeof(raw)) != ESP_OK) {
        return false;
    }
    url_decode(raw, out, out_len);
    return true;
}

static int q_get_int(httpd_req_t *req, const char *key, int def)
{
    char tmp[24];
    if (!q_get(req, key, tmp, sizeof(tmp)) || tmp[0] == '\0') {
        return def;
    }
    return atoi(tmp);
}

static char *read_body(httpd_req_t *req, size_t *out_len, size_t max_len)
{
    if (out_len != NULL) {
        *out_len = 0;
    }
    size_t len = req->content_len;
    if (len > max_len) {
        return NULL;
    }
    char *buf = malloc(len + 1);
    if (buf == NULL) {
        return NULL;
    }
    size_t got = 0;
    while (got < len) {
        int r = httpd_req_recv(req, buf + got, len - got);
        if (r == HTTPD_SOCK_ERR_TIMEOUT) {
            continue;
        }
        if (r <= 0) {
            free(buf);
            return NULL;
        }
        got += (size_t)r;
    }
    buf[got] = '\0';
    if (out_len != NULL) {
        *out_len = got;
    }
    return buf;
}

static const char *mime_for(const char *path)
{
    const char *dot = strrchr(path, '.');
    if (dot == NULL) {
        return "application/octet-stream";
    }
    if (strcasecmp(dot, ".lua") == 0 || strcasecmp(dot, ".txt") == 0 ||
        strcasecmp(dot, ".log") == 0 || strcasecmp(dot, ".md") == 0 ||
        strcasecmp(dot, ".csv") == 0) {
        return "text/plain; charset=utf-8";
    }
    if (strcasecmp(dot, ".json") == 0) {
        return "application/json";
    }
    if (strcasecmp(dot, ".html") == 0 || strcasecmp(dot, ".htm") == 0) {
        return "text/html; charset=utf-8";
    }
    if (strcasecmp(dot, ".css") == 0) {
        return "text/css; charset=utf-8";
    }
    if (strcasecmp(dot, ".js") == 0) {
        return "application/javascript; charset=utf-8";
    }
    if (strcasecmp(dot, ".png") == 0) {
        return "image/png";
    }
    if (strcasecmp(dot, ".jpg") == 0 || strcasecmp(dot, ".jpeg") == 0) {
        return "image/jpeg";
    }
    if (strcasecmp(dot, ".gif") == 0) {
        return "image/gif";
    }
    if (strcasecmp(dot, ".bmp") == 0) {
        return "image/bmp";
    }
    if (strcasecmp(dot, ".svg") == 0) {
        return "image/svg+xml";
    }
    return "application/octet-stream";
}

static esp_err_t send_file(httpd_req_t *req, const char *path)
{
    FILE *f = fopen(path, "rb");
    if (f == NULL) {
        return send_err(req, 404, "file not found");
    }
    httpd_resp_set_type(req, mime_for(path));
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    char buf[4096];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0) {
        if (httpd_resp_send_chunk(req, buf, (ssize_t)n) != ESP_OK) {
            fclose(f);
            return ESP_FAIL;
        }
    }
    fclose(f);
    return httpd_resp_send_chunk(req, NULL, 0);
}

static esp_err_t send_text(httpd_req_t *req, const char *text, const char *mime)
{
    httpd_resp_set_type(req, mime);
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_sendstr(req, text);
}

/* ------------------------------------------------------------- static web */

static esp_err_t h_index(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, index_html_start,
                           (ssize_t)(index_html_end - index_html_start));
}

static esp_err_t h_app_js(httpd_req_t *req)
{
    httpd_resp_set_type(req, "application/javascript; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, app_js_start, (ssize_t)(app_js_end - app_js_start));
}

static esp_err_t h_style_css(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/css; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, style_css_start,
                           (ssize_t)(style_css_end - style_css_start));
}

static esp_err_t h_favicon(httpd_req_t *req)
{
    httpd_resp_set_status(req, "204 No Content");
    return httpd_resp_send(req, NULL, 0);
}

static esp_err_t h_redirect_root(httpd_req_t *req)
{
    httpd_resp_set_status(req, "302 Found");
    httpd_resp_set_hdr(req, "Location", "/");
    return httpd_resp_send(req, NULL, 0);
}

/* -------------------------------------------------------------- system API */

static cJSON *app_to_json(const ah_app_t *a)
{
    cJSON *o = cJSON_CreateObject();
    cJSON_AddStringToObject(o, "id", a->id);
    cJSON_AddStringToObject(o, "name", a->name);
    cJSON_AddStringToObject(o, "version", a->version);
    cJSON_AddStringToObject(o, "description", a->description);
    cJSON_AddStringToObject(o, "entry", a->entry);
    cJSON_AddStringToObject(o, "icon", a->icon);
    cJSON_AddStringToObject(o, "kind", a->kind);
    cJSON_AddStringToObject(o, "category", a->category);
    cJSON_AddBoolToObject(o, "has_icon", a->has_icon);
    cJSON_AddNumberToObject(o, "size", a->size_bytes);
    cJSON_AddNumberToObject(o, "files", a->file_count);
    char dir[200];
    snprintf(dir, sizeof(dir), AH_APPS_DIR "/%s", a->id);
    cJSON_AddStringToObject(o, "dir", dir);
    return o;
}

static esp_err_t h_info(httpd_req_t *req)
{
    ah_net_info_t net;
    ah_net_get_info(&net);
    cJSON *root = cJSON_CreateObject();
    cJSON_AddStringToObject(root, "name", AH_NAME);
    cJSON_AddStringToObject(root, "version", AH_VERSION);
    cJSON_AddStringToObject(root, "idf", esp_get_idf_version());
    cJSON_AddStringToObject(root, "lua", "5.4.7");
    cJSON_AddStringToObject(root, "chip", "ESP32-P4");
    cJSON_AddStringToObject(root, "mac", net.mac);
    cJSON_AddStringToObject(root, "ip", net.ip);
    cJSON_AddStringToObject(root, "netmask", net.netmask);
    cJSON_AddStringToObject(root, "gw", net.gw);
    cJSON_AddBoolToObject(root, "link_up", net.link_up);
    cJSON_AddNumberToObject(root, "speed_mbps", net.speed_mbps);
    char url[32] = "";
    if (net.ip[0] != '\0') {
        snprintf(url, sizeof(url), "http://%s/", net.ip);
    }
    cJSON_AddStringToObject(root, "url", url);

    cJSON *sd = cJSON_AddObjectToObject(root, "sd");
    cJSON_AddBoolToObject(sd, "mounted", ah_sd_mounted());
    cJSON_AddNumberToObject(sd, "total_mb", ah_sd_capacity_mb());
    cJSON_AddNumberToObject(sd, "free_mb",
                            (double)ah_sd_free_bytes() / (1024.0 * 1024.0));
    cJSON_AddStringToObject(sd, "apps_dir", AH_APPS_DIR);

    cJSON_AddNumberToObject(root, "heap_free", esp_get_free_heap_size());
    cJSON_AddNumberToObject(
        root, "psram_free", heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
    cJSON_AddNumberToObject(root, "uptime_ms",
                            (double)(esp_timer_get_time() / 1000));
    char cur[AH_MAX_ID];
    ah_lua_current(cur, sizeof(cur));
    cJSON_AddBoolToObject(root, "running", ah_lua_running());
    cJSON_AddStringToObject(root, "current", cur);
    cJSON_AddNumberToObject(root, "app_count", ah_apps_count());
    return send_json(req, 200, root);
}

static void reboot_timer_cb(void *arg)
{
    (void)arg;
    esp_restart();
}

static esp_err_t h_reboot(httpd_req_t *req)
{
    esp_err_t err = send_ok(req, 200);
    if (s_reboot_timer == NULL) {
        const esp_timer_create_args_t args = {
            .callback = reboot_timer_cb,
            .name = "ah_reboot",
        };
        if (esp_timer_create(&args, &s_reboot_timer) == ESP_OK) {
            esp_timer_start_once(s_reboot_timer, 400 * 1000);
        }
    }
    ah_log_printf('W', "reboot requested from web UI");
    return err;
}

static esp_err_t h_logs(httpd_req_t *req)
{
    ah_log_entry_t *entries = calloc(200, sizeof(ah_log_entry_t));
    if (entries == NULL) {
        return send_err(req, 500, "out of memory");
    }
    int limit = q_get_int(req, "limit", 200);
    if (limit < 1) {
        limit = 1;
    }
    if (limit > 200) {
        limit = 200;
    }
    uint32_t next = 0;
    int n = 0;
    char since_s[24];
    if (q_get(req, "since", since_s, sizeof(since_s)) && since_s[0] != '\0') {
        uint32_t since = (uint32_t)strtoul(since_s, NULL, 10);
        n = ah_log_since(since, entries, limit, &next);
    } else {
        n = ah_log_tail(entries, limit, &next);
    }
    cJSON *root = cJSON_CreateObject();
    cJSON_AddBoolToObject(root, "ok", true);
    cJSON_AddNumberToObject(root, "next", next);
    cJSON *lines = cJSON_AddArrayToObject(root, "lines");
    for (int i = 0; i < n; i++) {
        cJSON *o = cJSON_CreateObject();
        cJSON_AddNumberToObject(o, "seq", entries[i].seq);
        cJSON_AddNumberToObject(o, "ms", entries[i].uptime_ms);
        char lvl[2] = {entries[i].level, '\0'};
        cJSON_AddStringToObject(o, "level", lvl);
        cJSON_AddStringToObject(o, "text", entries[i].text);
        cJSON_AddItemToArray(lines, o);
    }
    free(entries);
    return send_json(req, 200, root);
}

static esp_err_t h_screen(httpd_req_t *req)
{
    uint8_t *bmp = NULL;
    size_t len = 0;
    if (ah_screen_capture_bmp(&bmp, &len) != ESP_OK || bmp == NULL) {
        return send_err(req, 500, "capture failed");
    }
    httpd_resp_set_type(req, "image/bmp");
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    esp_err_t err = httpd_resp_send(req, (const char *)bmp, (ssize_t)len);
    free(bmp);
    return err;
}

/* ---------------------------------------------------------------- apps API */

static esp_err_t h_apps_list(httpd_req_t *req)
{
    cJSON *root = cJSON_CreateObject();
    cJSON_AddBoolToObject(root, "ok", true);
    cJSON *apps = cJSON_AddArrayToObject(root, "apps");
    int n = ah_apps_count();
    for (int i = 0; i < n; i++) {
        ah_app_t app;
        if (ah_apps_get(i, &app)) {
            cJSON_AddItemToArray(apps, app_to_json(&app));
        }
    }
    char cur[AH_MAX_ID];
    ah_lua_current(cur, sizeof(cur));
    cJSON_AddStringToObject(root, "current", cur);
    cJSON_AddBoolToObject(root, "running", ah_lua_running());
    return send_json(req, 200, root);
}

static esp_err_t h_apps_rescan(httpd_req_t *req)
{
    int n = ah_apps_scan();
    ah_ui_refresh();
    cJSON *root = cJSON_CreateObject();
    cJSON_AddBoolToObject(root, "ok", true);
    cJSON_AddNumberToObject(root, "count", n);
    return send_json(req, 200, root);
}

static esp_err_t h_apps_launch(httpd_req_t *req)
{
    char id[AH_MAX_ID];
    if (!q_get(req, "id", id, sizeof(id)) || id[0] == '\0') {
        return send_err(req, 400, "missing id");
    }
    if (!ah_apps_find(id, NULL)) {
        return send_err(req, 404, "app not found");
    }
    if (!ah_lua_launch(id)) {
        return send_err(req, 500, "launch queue busy");
    }
    ah_log_printf('I', "web: launch %s", id);
    cJSON *root = cJSON_CreateObject();
    cJSON_AddBoolToObject(root, "ok", true);
    cJSON_AddStringToObject(root, "launching", id);
    return send_json(req, 202, root);
}

static esp_err_t h_apps_stop(httpd_req_t *req)
{
    ah_lua_stop();
    return send_ok(req, 200);
}

static esp_err_t h_apps_delete(httpd_req_t *req)
{
    char id[AH_MAX_ID];
    if (!q_get(req, "id", id, sizeof(id)) || !ah_apps_valid_id(id)) {
        return send_err(req, 400, "missing or invalid id");
    }
    char dir[300];
    snprintf(dir, sizeof(dir), AH_APPS_DIR "/%s", id);
    if (!ah_dir_exists(dir)) {
        return send_err(req, 404, "app not found");
    }
    char cur[AH_MAX_ID];
    ah_lua_current(cur, sizeof(cur));
    if (strcmp(cur, id) == 0) {
        ah_lua_stop();
        for (int i = 0; i < 40 && ah_lua_running(); i++) {
            vTaskDelay(pdMS_TO_TICKS(50));
        }
    }
    if (ah_rm_rf(dir) != ESP_OK) {
        return send_err(req, 500, "cannot delete app directory");
    }
    ah_apps_scan();
    ah_ui_refresh();
    ah_log_printf('I', "web: deleted app %s", id);
    return send_ok(req, 200);
}

static esp_err_t h_apps_create(httpd_req_t *req)
{
    char id[AH_MAX_ID];
    char name[64];
    if (!q_get(req, "id", id, sizeof(id)) || id[0] == '\0') {
        return send_err(req, 400, "missing id");
    }
    if (!q_get(req, "name", name, sizeof(name))) {
        name[0] = '\0';
    }
    char err[96];
    if (!ah_apps_create(id, name[0] ? name : id, err, sizeof(err))) {
        int code = strstr(err, "exists") != NULL ? 409 : 400;
        return send_err(req, code, err);
    }
    ah_apps_scan();
    ah_ui_refresh();
    ah_log_printf('I', "web: created app %s", id);
    cJSON *root = cJSON_CreateObject();
    cJSON_AddBoolToObject(root, "ok", true);
    cJSON_AddStringToObject(root, "id", id);
    return send_json(req, 201, root);
}

static bool app_file_path(httpd_req_t *req, char *out, size_t out_len,
                          bool *has_id)
{
    char id[AH_MAX_ID];
    char rel[240];
    if (!q_get(req, "id", id, sizeof(id)) || !ah_apps_valid_id(id)) {
        return false;
    }
    if (!q_get(req, "path", rel, sizeof(rel)) || rel[0] == '\0') {
        return false;
    }
    char base[200];
    snprintf(base, sizeof(base), AH_APPS_DIR "/%s", id);
    if (!ah_dir_exists(base)) {
        return false;
    }
    if (has_id != NULL) {
        *has_id = true;
    }
    return ah_path_join(base, rel, out, out_len);
}

static esp_err_t h_apps_file_get(httpd_req_t *req)
{
    char path[420];
    if (!app_file_path(req, path, sizeof(path), NULL)) {
        return send_err(req, 400, "bad id or path");
    }
    if (!ah_file_exists(path)) {
        return send_err(req, 404, "file not found");
    }
    return send_file(req, path);
}

static esp_err_t h_apps_file_put(httpd_req_t *req)
{
    char path[420];
    if (!app_file_path(req, path, sizeof(path), NULL)) {
        return send_err(req, 400, "bad id or path");
    }
    size_t len = 0;
    char *body = read_body(req, &len, 2 * 1024 * 1024);
    if (body == NULL) {
        return send_err(req, 413, "body too large or read failed");
    }
    esp_err_t werr = ah_file_write(path, body, len);
    free(body);
    if (werr != ESP_OK) {
        return send_err(req, 500, "write failed");
    }
    ah_apps_scan();
    ah_ui_refresh();
    cJSON *root = cJSON_CreateObject();
    cJSON_AddBoolToObject(root, "ok", true);
    cJSON_AddStringToObject(root, "path", path);
    cJSON_AddNumberToObject(root, "size", (double)len);
    return send_json(req, 200, root);
}

static esp_err_t h_apps_icon(httpd_req_t *req)
{
    char id[AH_MAX_ID];
    if (!q_get(req, "id", id, sizeof(id)) || !ah_apps_valid_id(id)) {
        return send_err(req, 400, "missing id");
    }
    ah_app_t app;
    if (!ah_apps_find(id, &app) || !app.has_icon) {
        return send_err(req, 404, "no icon");
    }
    char path[420];
    snprintf(path, sizeof(path), AH_APPS_DIR "/%s/%s", id, app.icon);
    if (!ah_file_exists(path)) {
        return send_err(req, 404, "no icon");
    }
    return send_file(req, path);
}

static esp_err_t h_apps_upload(httpd_req_t *req)
{
    char id[AH_MAX_ID];
    char rel[240];
    if (!q_get(req, "id", id, sizeof(id)) || !ah_apps_valid_id(id)) {
        return send_err(req, 400, "missing or invalid id");
    }
    if (!q_get(req, "path", rel, sizeof(rel)) || rel[0] == '\0') {
        return send_err(req, 400, "missing path");
    }
    char base[200];
    snprintf(base, sizeof(base), AH_APPS_DIR "/%s", id);
    char path[420];
    if (!ah_path_join(base, rel, path, sizeof(path))) {
        return send_err(req, 400, "bad path");
    }
    ah_mkdir_p(base);
    int offset = q_get_int(req, "offset", 0);
    char dir[420];
    snprintf(dir, sizeof(dir), "%s", path);
    char *slash = strrchr(dir, '/');
    if (slash != NULL && slash != dir) {
        *slash = '\0';
        ah_mkdir_p(dir);
    }
    FILE *f = (offset > 0) ? fopen(path, "r+b") : fopen(path, "wb");
    if (f == NULL) {
        return send_err(req, 500, "cannot open file for writing");
    }
    if (offset > 0) {
        fseek(f, offset, SEEK_SET);
    }
    char buf[4096];
    size_t got = 0;
    size_t total = req->content_len;
    while (got < total) {
        size_t want = total - got;
        if (want > sizeof(buf)) {
            want = sizeof(buf);
        }
        int r = httpd_req_recv(req, buf, want);
        if (r == HTTPD_SOCK_ERR_TIMEOUT) {
            continue;
        }
        if (r <= 0) {
            fclose(f);
            return ESP_FAIL;
        }
        if (fwrite(buf, 1, (size_t)r, f) != (size_t)r) {
            fclose(f);
            return send_err(req, 500, "write failed");
        }
        got += (size_t)r;
    }
    long size = ftell(f);
    fclose(f);
    ah_apps_scan();
    ah_ui_refresh();
    cJSON *root = cJSON_CreateObject();
    cJSON_AddBoolToObject(root, "ok", true);
    cJSON_AddStringToObject(root, "path", path);
    cJSON_AddNumberToObject(root, "size", (double)size);
    return send_json(req, 200, root);
}

static esp_err_t h_apps_install_zip(httpd_req_t *req)
{
    char zip_q[300];
    if (!q_get(req, "path", zip_q, sizeof(zip_q)) || zip_q[0] == '\0') {
        return send_err(req, 400, "missing path");
    }
    char zip_path[300];
    if (!ah_path_norm(zip_q, zip_path, sizeof(zip_path))) {
        return send_err(req, 400, "bad path");
    }
    if (!ah_file_exists(zip_path)) {
        return send_err(req, 404, "zip not found");
    }
    ah_zip_info_t info;
    if (ah_zip_probe(zip_path, &info) != ESP_OK || !info.has_app_info) {
        return send_err(req, 400, "zip has no app.info");
    }
    char id[AH_MAX_ID];
    if (!q_get(req, "id", id, sizeof(id)) || id[0] == '\0') {
        if (info.id_guess[0] != '\0') {
            copy_str(id, sizeof(id), info.id_guess);
        } else {
            /* Flat zip (app.info at the root): use the zip file name. */
            const char *base = strrchr(zip_path, '/');
            base = base != NULL ? base + 1 : zip_path;
            size_t k = 0;
            for (const char *p = base; *p != '\0' && *p != '.' &&
                                      k + 1 < sizeof(id); p++) {
                unsigned char c = (unsigned char)*p;
                if (isalnum(c) || c == '_' || c == '-') {
                    id[k++] = (char)c;
                }
            }
            id[k] = '\0';
            if (id[0] == '\0') {
                copy_str(id, sizeof(id), "app");
            }
        }
    }
    if (!ah_apps_valid_id(id)) {
        return send_err(req, 400, "invalid app id");
    }
    char dest[300];
    snprintf(dest, sizeof(dest), AH_APPS_DIR "/%s", id);
    int overwrite = q_get_int(req, "overwrite", 0);
    if (ah_dir_exists(dest)) {
        if (!overwrite) {
            return send_err(req, 409, "app exists (pass overwrite=1)");
        }
        ah_rm_rf(dest);
    }
    if (ah_mkdir_p(dest) != ESP_OK) {
        return send_err(req, 500, "cannot create app directory");
    }
    int files = 0;
    esp_err_t err = ah_zip_extract(zip_path, dest, info.prefix, &files);
    if (err != ESP_OK) {
        ah_rm_rf(dest);
        return send_err(req, 500, "extract failed (corrupt zip?)");
    }
    ah_apps_scan();
    ah_ui_refresh();
    ah_log_printf('I', "web: installed app %s from zip (%d files)", id, files);
    cJSON *root = cJSON_CreateObject();
    cJSON_AddBoolToObject(root, "ok", true);
    cJSON_AddStringToObject(root, "id", id);
    cJSON_AddStringToObject(root, "dir", dest);
    cJSON_AddNumberToObject(root, "files", files);
    return send_json(req, 201, root);
}

/* ------------------------------------------------------------ code (DevRun) */

static void devrun_path(char *out, size_t n)
{
    snprintf(out, n, AH_APPS_DIR "/" AH_DEV_RUN_ID "/main.lua");
}

static esp_err_t h_code_read(httpd_req_t *req)
{
    ah_apps_ensure_devrun();
    char path[200];
    devrun_path(path, sizeof(path));
    char *src = ah_file_read(path, NULL);
    if (src == NULL) {
        return send_text(req, "", "text/plain; charset=utf-8");
    }
    esp_err_t err = send_text(req, src, "text/plain; charset=utf-8");
    free(src);
    return err;
}

static esp_err_t code_save(httpd_req_t *req, size_t *out_len)
{
    ah_apps_ensure_devrun();
    char path[200];
    devrun_path(path, sizeof(path));
    size_t len = 0;
    char *body = read_body(req, &len, 512 * 1024);
    if (body == NULL) {
        return ESP_ERR_INVALID_SIZE;
    }
    esp_err_t err = ah_file_write(path, body, len);
    free(body);
    if (out_len != NULL) {
        *out_len = len;
    }
    return err;
}

static esp_err_t h_code_save(httpd_req_t *req)
{
    size_t len = 0;
    esp_err_t err = code_save(req, &len);
    if (err == ESP_ERR_INVALID_SIZE) {
        return send_err(req, 413, "code too large (max 512 KB)");
    }
    if (err != ESP_OK) {
        return send_err(req, 500, "write failed");
    }
    ah_apps_scan();
    ah_ui_refresh();
    cJSON *root = cJSON_CreateObject();
    cJSON_AddBoolToObject(root, "ok", true);
    cJSON_AddNumberToObject(root, "size", (double)len);
    return send_json(req, 200, root);
}

static esp_err_t h_code_run(httpd_req_t *req)
{
    size_t len = 0;
    esp_err_t err = code_save(req, &len);
    if (err == ESP_ERR_INVALID_SIZE) {
        return send_err(req, 413, "code too large (max 512 KB)");
    }
    if (err != ESP_OK) {
        return send_err(req, 500, "write failed");
    }
    ah_apps_scan();
    if (!ah_lua_launch(AH_DEV_RUN_ID)) {
        return send_err(req, 500, "launch queue busy");
    }
    ah_log_printf('I', "web: DevRun (%u bytes)", (unsigned)len);
    cJSON *root = cJSON_CreateObject();
    cJSON_AddBoolToObject(root, "ok", true);
    cJSON_AddStringToObject(root, "launching", AH_DEV_RUN_ID);
    return send_json(req, 202, root);
}

/* --------------------------------------------------------------- fs API */

typedef struct {
    char name[128];
    bool is_dir;
    uint32_t size;
} dir_entry_t;

static int cmp_entry(const void *a, const void *b)
{
    const dir_entry_t *x = (const dir_entry_t *)a;
    const dir_entry_t *y = (const dir_entry_t *)b;
    if (x->is_dir != y->is_dir) {
        return x->is_dir ? -1 : 1;
    }
    return strcasecmp(x->name, y->name);
}

static esp_err_t h_fs_list(httpd_req_t *req)
{
    char p[300], path[300];
    if (!q_get(req, "path", p, sizeof(p)) || p[0] == '\0') {
        snprintf(p, sizeof(p), "/sd/apps");
    }
    if (!ah_path_norm(p, path, sizeof(path))) {
        return send_err(req, 400, "bad path");
    }
    DIR *d = opendir(path);
    if (d == NULL) {
        return send_err(req, 404, "directory not found");
    }
    dir_entry_t *entries = calloc(128, sizeof(dir_entry_t));
    if (entries == NULL) {
        closedir(d);
        return send_err(req, 500, "out of memory");
    }
    int n = 0;
    struct dirent *de;
    while ((de = readdir(d)) != NULL && n < 128) {
        if (strcmp(de->d_name, ".") == 0 || strcmp(de->d_name, "..") == 0) {
            continue;
        }
        char child[600];
        snprintf(child, sizeof(child), "%s/%s", path, de->d_name);
        struct stat st;
        if (stat(child, &st) != 0) {
            continue;
        }
        copy_str(entries[n].name, sizeof(entries[n].name), de->d_name);
        entries[n].is_dir = S_ISDIR(st.st_mode);
        entries[n].size = (uint32_t)st.st_size;
        n++;
    }
    closedir(d);
    qsort(entries, (size_t)n, sizeof(dir_entry_t), cmp_entry);
    cJSON *root = cJSON_CreateObject();
    cJSON_AddBoolToObject(root, "ok", true);
    cJSON_AddStringToObject(root, "path", path);
    cJSON *arr = cJSON_AddArrayToObject(root, "entries");
    for (int i = 0; i < n; i++) {
        cJSON *o = cJSON_CreateObject();
        cJSON_AddStringToObject(o, "name", entries[i].name);
        cJSON_AddStringToObject(o, "type", entries[i].is_dir ? "dir" : "file");
        cJSON_AddNumberToObject(o, "size", entries[i].size);
        char full[600];
        snprintf(full, sizeof(full), "%s/%s", path, entries[i].name);
        cJSON_AddStringToObject(o, "path", full);
        cJSON_AddItemToArray(arr, o);
    }
    free(entries);
    return send_json(req, 200, root);
}

static esp_err_t h_fs_stat(httpd_req_t *req)
{
    char p[300], path[300];
    if (!q_get(req, "path", p, sizeof(p)) || !ah_path_norm(p, path, sizeof(path))) {
        return send_err(req, 400, "bad path");
    }
    struct stat st;
    if (stat(path, &st) != 0) {
        return send_err(req, 404, "not found");
    }
    const char *base = strrchr(path, '/');
    base = base ? base + 1 : path;
    cJSON *root = cJSON_CreateObject();
    cJSON_AddBoolToObject(root, "ok", true);
    cJSON_AddStringToObject(root, "name", base);
    cJSON_AddStringToObject(root, "path", path);
    cJSON_AddStringToObject(root, "type", S_ISDIR(st.st_mode) ? "dir" : "file");
    cJSON_AddNumberToObject(root, "size", (double)st.st_size);
    cJSON_AddNumberToObject(root, "mtime", (double)st.st_mtime);
    return send_json(req, 200, root);
}

static esp_err_t h_fs_read(httpd_req_t *req)
{
    char p[300], path[300];
    if (!q_get(req, "path", p, sizeof(p)) || !ah_path_norm(p, path, sizeof(path))) {
        return send_err(req, 400, "bad path");
    }
    if (!ah_file_exists(path)) {
        return send_err(req, 404, "file not found");
    }
    return send_file(req, path);
}

static esp_err_t h_fs_upload(httpd_req_t *req)
{
    char p[300], path[300];
    if (!q_get(req, "path", p, sizeof(p)) || !ah_path_norm(p, path, sizeof(path))) {
        return send_err(req, 400, "bad path");
    }
    if (strcmp(path, AH_SD_MOUNT) == 0 || strcmp(path, AH_APPS_DIR) == 0) {
        return send_err(req, 400, "bad path");
    }
    char dir[300];
    snprintf(dir, sizeof(dir), "%s", path);
    char *slash = strrchr(dir, '/');
    if (slash != NULL && slash != dir) {
        *slash = '\0';
        ah_mkdir_p(dir);
    }
    int offset = q_get_int(req, "offset", 0);
    FILE *f = (offset > 0) ? fopen(path, "r+b") : fopen(path, "wb");
    if (f == NULL) {
        return send_err(req, 500, "cannot open file for writing");
    }
    if (offset > 0) {
        fseek(f, offset, SEEK_SET);
    }
    char buf[4096];
    size_t got = 0;
    size_t total = req->content_len;
    while (got < total) {
        size_t want = total - got;
        if (want > sizeof(buf)) {
            want = sizeof(buf);
        }
        int r = httpd_req_recv(req, buf, want);
        if (r == HTTPD_SOCK_ERR_TIMEOUT) {
            continue;
        }
        if (r <= 0) {
            fclose(f);
            return ESP_FAIL;
        }
        if (fwrite(buf, 1, (size_t)r, f) != (size_t)r) {
            fclose(f);
            return send_err(req, 500, "write failed");
        }
        got += (size_t)r;
    }
    long size = ftell(f);
    fclose(f);
    cJSON *root = cJSON_CreateObject();
    cJSON_AddBoolToObject(root, "ok", true);
    cJSON_AddStringToObject(root, "path", path);
    cJSON_AddNumberToObject(root, "size", (double)size);
    return send_json(req, 200, root);
}

static esp_err_t h_fs_mkdir(httpd_req_t *req)
{
    char p[300], path[300];
    if (!q_get(req, "path", p, sizeof(p)) || !ah_path_norm(p, path, sizeof(path))) {
        return send_err(req, 400, "bad path");
    }
    if (ah_mkdir_p(path) != ESP_OK) {
        return send_err(req, 500, "mkdir failed");
    }
    return send_ok(req, 200);
}

static esp_err_t h_fs_rename(httpd_req_t *req)
{
    char a[300], b[300], from[300], to[300];
    if ((!q_get(req, "from", a, sizeof(a)) || a[0] == '\0') &&
        !q_get(req, "path", a, sizeof(a))) {
        return send_err(req, 400, "missing from");
    }
    if ((!q_get(req, "to", b, sizeof(b)) || b[0] == '\0') &&
        !q_get(req, "new_path", b, sizeof(b))) {
        return send_err(req, 400, "missing to");
    }
    if (!ah_path_norm(a, from, sizeof(from)) || !ah_path_norm(b, to, sizeof(to))) {
        return send_err(req, 400, "bad path");
    }
    if (strcmp(from, AH_SD_MOUNT) == 0 || strcmp(to, AH_SD_MOUNT) == 0 ||
        strcmp(from, AH_APPS_DIR) == 0 || strcmp(to, AH_APPS_DIR) == 0) {
        return send_err(req, 400, "refusing to move system directory");
    }
    if (rename(from, to) != 0) {
        return send_err(req, 500, "rename failed");
    }
    ah_apps_scan();
    ah_ui_refresh();
    return send_ok(req, 200);
}

static esp_err_t h_fs_remove(httpd_req_t *req)
{
    char p[300], path[300];
    if (!q_get(req, "path", p, sizeof(p)) || !ah_path_norm(p, path, sizeof(path))) {
        return send_err(req, 400, "bad path");
    }
    struct stat st;
    if (stat(path, &st) != 0) {
        return send_err(req, 404, "not found");
    }
    if (S_ISDIR(st.st_mode)) {
        return send_err(req, 400, "is a directory (use rmdir)");
    }
    if (remove(path) != 0) {
        return send_err(req, 500, "remove failed");
    }
    return send_ok(req, 200);
}

static esp_err_t h_fs_rmdir(httpd_req_t *req)
{
    char p[300], path[300];
    if (!q_get(req, "path", p, sizeof(p)) || !ah_path_norm(p, path, sizeof(path))) {
        return send_err(req, 400, "bad path");
    }
    if (strcmp(path, AH_SD_MOUNT) == 0 || strcmp(path, AH_APPS_DIR) == 0 ||
        strcmp(path, AH_UPLOAD_DIR) == 0) {
        return send_err(req, 400, "refusing to remove system directory");
    }
    if (!ah_dir_exists(path)) {
        return send_err(req, 404, "directory not found");
    }
    int recursive = q_get_int(req, "recursive", 0);
    esp_err_t err;
    if (recursive) {
        err = ah_rm_rf(path);
    } else {
        err = (rmdir(path) == 0) ? ESP_OK : ESP_FAIL;
    }
    if (err != ESP_OK) {
        return send_err(req, 500, recursive ? "remove failed"
                                            : "rmdir failed (directory not empty?)");
    }
    ah_apps_scan();
    ah_ui_refresh();
    return send_ok(req, 200);
}

/* ----------------------------------------------------------------- register */

typedef struct {
    const char *uri;
    httpd_method_t method;
    esp_err_t (*handler)(httpd_req_t *req);
} route_t;

static void register_route(const route_t *r)
{
    httpd_uri_t u = {
        .uri = r->uri,
        .method = r->method,
        .handler = r->handler,
        .user_ctx = NULL,
    };
    esp_err_t err = httpd_register_uri_handler(s_server, &u);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "register %s failed: %s", r->uri, esp_err_to_name(err));
    }
}

esp_err_t ah_http_start(void)
{
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.max_uri_handlers = 80;
    config.stack_size = 20480;
    config.lru_purge_enable = true;
    config.recv_wait_timeout = 10;
    config.send_wait_timeout = 10;
    esp_err_t err = httpd_start(&s_server, &config);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "httpd_start: %s", esp_err_to_name(err));
        return err;
    }

    static const route_t routes[] = {
        /* web IDE */
        {"/", HTTP_GET, h_index},
        {"/index.html", HTTP_GET, h_index},
        {"/app.js", HTTP_GET, h_app_js},
        {"/style.css", HTTP_GET, h_style_css},
        {"/favicon.ico", HTTP_GET, h_favicon},
        {"/devtools", HTTP_GET, h_redirect_root},
        {"/devtools/", HTTP_GET, h_redirect_root},
        {"/codeeditor", HTTP_GET, h_redirect_root},
        {"/codeeditor/", HTTP_GET, h_redirect_root},
        /* system */
        {"/api/system/info", HTTP_GET, h_info},
        {"/api/system/reboot", HTTP_POST, h_reboot},
        {"/api/logs", HTTP_GET, h_logs},
        {"/api/screen.bmp", HTTP_GET, h_screen},
        {"/api/screen", HTTP_GET, h_screen},
        /* apps */
        {"/api/apps", HTTP_GET, h_apps_list},
        {"/api/apps", HTTP_DELETE, h_apps_delete},
        {"/api/apps/rescan", HTTP_POST, h_apps_rescan},
        {"/api/apps/launch", HTTP_POST, h_apps_launch},
        {"/api/apps/stop", HTTP_POST, h_apps_stop},
        {"/api/apps/create", HTTP_POST, h_apps_create},
        {"/api/apps/file", HTTP_GET, h_apps_file_get},
        {"/api/apps/file", HTTP_PUT, h_apps_file_put},
        {"/api/apps/icon", HTTP_GET, h_apps_icon},
        {"/api/apps/upload", HTTP_PUT, h_apps_upload},
        {"/api/apps/install-zip", HTTP_POST, h_apps_install_zip},
        /* code */
        {"/api/code/read", HTTP_GET, h_code_read},
        {"/api/code/save", HTTP_POST, h_code_save},
        {"/api/code/run", HTTP_POST, h_code_run},
        /* filesystem */
        {"/api/fs/list", HTTP_GET, h_fs_list},
        {"/api/fs/stat", HTTP_GET, h_fs_stat},
        {"/api/fs/read", HTTP_GET, h_fs_read},
        {"/api/fs/upload", HTTP_PUT, h_fs_upload},
        {"/api/fs/mkdir", HTTP_POST, h_fs_mkdir},
        {"/api/fs/rename", HTTP_POST, h_fs_rename},
        {"/api/fs/remove", HTTP_DELETE, h_fs_remove},
        {"/api/fs/rmdir", HTTP_DELETE, h_fs_rmdir},
        /* holocubic-compatible aliases */
        {"/api/system/fs/list", HTTP_GET, h_fs_list},
        {"/api/system/fs/stat", HTTP_GET, h_fs_stat},
        {"/api/system/fs/file", HTTP_GET, h_fs_read},
        {"/api/system/fs/upload", HTTP_PUT, h_fs_upload},
        {"/api/system/fs/mkdir", HTTP_POST, h_fs_mkdir},
        {"/api/system/fs/rename", HTTP_POST, h_fs_rename},
        {"/api/system/fs/remove", HTTP_DELETE, h_fs_remove},
        {"/api/system/fs/rmdir", HTTP_DELETE, h_fs_rmdir},
        {"/devtools/api/list", HTTP_GET, h_fs_list},
        {"/devtools/api/stat", HTTP_GET, h_fs_stat},
        {"/devtools/api/read", HTTP_GET, h_fs_read},
        {"/devtools/api/mkdir", HTTP_POST, h_fs_mkdir},
        {"/devtools/api/rename", HTTP_POST, h_fs_rename},
        {"/devtools/api/remove", HTTP_DELETE, h_fs_remove},
        {"/devtools/api/rmdir", HTTP_DELETE, h_fs_rmdir},
        {"/devtools/api/upload", HTTP_PUT, h_fs_upload},
        {"/devtools/api/apps", HTTP_GET, h_apps_list},
        {"/devtools/api/apps/rescan", HTTP_POST, h_apps_rescan},
        {"/devtools/api/code/read", HTTP_GET, h_code_read},
        {"/devtools/api/code/save", HTTP_POST, h_code_save},
        {"/devtools/api/code/run", HTTP_POST, h_code_run},
    };
    for (size_t i = 0; i < sizeof(routes) / sizeof(routes[0]); i++) {
        register_route(&routes[i]);
    }
    ESP_LOGI(TAG, "HTTP server started on port 80 (%u routes)",
             (unsigned)(sizeof(routes) / sizeof(routes[0])));
    ah_log_printf('I', "web IDE ready on port 80");
    return ESP_OK;
}
