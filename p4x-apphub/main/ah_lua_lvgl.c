/* LVGL 9 bindings for Lua apps: global lv_* functions and LV_* constants,
 * mirroring the holocubic platform style.  All LVGL calls happen under the
 * esp_lvgl_port lock; widget events are queued to the app task. */

#include "ah_lua_int.h"

#include <stdio.h>
#include <string.h>

#include "esp_lvgl_port.h"
#include "lvgl.h"

LV_FONT_DECLARE(p4x_font_cn_16);
LV_FONT_DECLARE(p4x_font_cn_18);
LV_FONT_DECLARE(p4x_font_cn_24);

static char s_lv_app_id[32];

#define OBJ_ARG(L, n)                                                         \
    lv_obj_t *obj = (lv_obj_t *)lua_touserdata((L), (n));                     \
    if (obj == NULL) {                                                        \
        return luaL_error((L), "expected lv_obj (got %s)",                    \
                          luaL_typename((L), (n)));                           \
    }

static void push_obj(lua_State *L, lv_obj_t *obj)
{
    if (obj == NULL) {
        lua_pushnil(L);
    } else {
        lua_pushlightuserdata(L, obj);
    }
}

static lv_obj_t *opt_parent(lua_State *L, int idx)
{
    if (lua_isnoneornil(L, idx)) {
        return NULL;
    }
    return (lv_obj_t *)lua_touserdata(L, idx);
}

/* ------------------------------------------------------------------ fonts */

static const lv_font_t *font_by_id(int id)
{
    switch (id) {
    case 12:
        return &lv_font_montserrat_12;
    case 14:
        return &lv_font_montserrat_14;
    case 16:
        return &lv_font_montserrat_16;
    case 18:
        return &lv_font_montserrat_18;
    case 20:
        return &lv_font_montserrat_20;
    case 24:
        return &lv_font_montserrat_24;
    case 28:
        return &lv_font_montserrat_28;
    case 32:
        return &lv_font_montserrat_32;
    case 40:
        return &lv_font_montserrat_40;
    case 48:
        return &lv_font_montserrat_48;
    case 1016:
        return &p4x_font_cn_16;
    case 1018:
        return &p4x_font_cn_18;
    case 1024:
        return &p4x_font_cn_24;
    default:
        return &lv_font_montserrat_14;
    }
}

/* ------------------------------------------------------------ object ctor */

static int l_lv_obj_create(lua_State *L)
{
    lv_obj_t *parent = opt_parent(L, 1);
    if (lvgl_port_lock(0)) {
        lv_obj_t *obj = lv_obj_create(parent);
        lvgl_port_unlock();
        push_obj(L, obj);
    } else {
        lua_pushnil(L);
    }
    return 1;
}

#define DEFINE_CREATOR(fn_name, lv_fn)                                        \
    static int fn_name(lua_State *L)                                          \
    {                                                                         \
        lv_obj_t *parent = opt_parent(L, 1);                                  \
        if (lvgl_port_lock(0)) {                                              \
            lv_obj_t *obj = lv_fn(parent);                                    \
            lvgl_port_unlock();                                               \
            push_obj(L, obj);                                                 \
        } else {                                                              \
            lua_pushnil(L);                                                   \
        }                                                                     \
        return 1;                                                             \
    }

DEFINE_CREATOR(l_lv_button_create, lv_button_create)
DEFINE_CREATOR(l_lv_label_create, lv_label_create)
DEFINE_CREATOR(l_lv_image_create, lv_image_create)
DEFINE_CREATOR(l_lv_bar_create, lv_bar_create)
DEFINE_CREATOR(l_lv_arc_create, lv_arc_create)
DEFINE_CREATOR(l_lv_slider_create, lv_slider_create)
DEFINE_CREATOR(l_lv_spinner_create, lv_spinner_create)

static int l_lv_obj_del(lua_State *L)
{
    OBJ_ARG(L, 1);
    if (lvgl_port_lock(0)) {
        lv_obj_del(obj);
        lvgl_port_unlock();
    }
    return 0;
}

static int l_lv_obj_clean(lua_State *L)
{
    OBJ_ARG(L, 1);
    if (lvgl_port_lock(0)) {
        lv_obj_clean(obj);
        lvgl_port_unlock();
    }
    return 0;
}

static int l_lv_obj_set_pos(lua_State *L)
{
    OBJ_ARG(L, 1);
    int x = (int)luaL_checkinteger(L, 2);
    int y = (int)luaL_checkinteger(L, 3);
    if (lvgl_port_lock(0)) {
        lv_obj_set_pos(obj, x, y);
        lvgl_port_unlock();
    }
    return 0;
}

static int l_lv_obj_set_size(lua_State *L)
{
    OBJ_ARG(L, 1);
    int w = (int)luaL_checkinteger(L, 2);
    int h = (int)luaL_checkinteger(L, 3);
    if (lvgl_port_lock(0)) {
        lv_obj_set_size(obj, w, h);
        lvgl_port_unlock();
    }
    return 0;
}

static int l_lv_obj_set_width(lua_State *L)
{
    OBJ_ARG(L, 1);
    int w = (int)luaL_checkinteger(L, 2);
    if (lvgl_port_lock(0)) {
        lv_obj_set_width(obj, w);
        lvgl_port_unlock();
    }
    return 0;
}

static int l_lv_obj_set_height(lua_State *L)
{
    OBJ_ARG(L, 1);
    int h = (int)luaL_checkinteger(L, 2);
    if (lvgl_port_lock(0)) {
        lv_obj_set_height(obj, h);
        lvgl_port_unlock();
    }
    return 0;
}

static int l_lv_obj_align(lua_State *L)
{
    OBJ_ARG(L, 1);
    int align = (int)luaL_checkinteger(L, 2);
    int x = (int)luaL_optinteger(L, 3, 0);
    int y = (int)luaL_optinteger(L, 4, 0);
    if (lvgl_port_lock(0)) {
        lv_obj_align(obj, (lv_align_t)align, x, y);
        lvgl_port_unlock();
    }
    return 0;
}

static int l_lv_obj_center(lua_State *L)
{
    OBJ_ARG(L, 1);
    if (lvgl_port_lock(0)) {
        lv_obj_center(obj);
        lvgl_port_unlock();
    }
    return 0;
}

static int l_lv_obj_set_flex_flow(lua_State *L)
{
    OBJ_ARG(L, 1);
    int flow = (int)luaL_checkinteger(L, 2);
    if (lvgl_port_lock(0)) {
        lv_obj_set_flex_flow(obj, (lv_flex_flow_t)flow);
        lvgl_port_unlock();
    }
    return 0;
}

static int l_lv_obj_set_flex_align(lua_State *L)
{
    OBJ_ARG(L, 1);
    int main_a = (int)luaL_optinteger(L, 2, 0);
    int cross_a = (int)luaL_optinteger(L, 3, 0);
    int track_a = (int)luaL_optinteger(L, 4, 0);
    if (lvgl_port_lock(0)) {
        lv_obj_set_flex_align(obj, (lv_flex_align_t)main_a,
                              (lv_flex_align_t)cross_a,
                              (lv_flex_align_t)track_a);
        lvgl_port_unlock();
    }
    return 0;
}

static int l_lv_obj_add_flag(lua_State *L)
{
    OBJ_ARG(L, 1);
    int flag = (int)luaL_checkinteger(L, 2);
    if (lvgl_port_lock(0)) {
        lv_obj_add_flag(obj, (lv_obj_flag_t)flag);
        lvgl_port_unlock();
    }
    return 0;
}

static int l_lv_obj_remove_flag(lua_State *L)
{
    OBJ_ARG(L, 1);
    int flag = (int)luaL_checkinteger(L, 2);
    if (lvgl_port_lock(0)) {
        lv_obj_remove_flag(obj, (lv_obj_flag_t)flag);
        lvgl_port_unlock();
    }
    return 0;
}

static int l_lv_obj_add_state(lua_State *L)
{
    OBJ_ARG(L, 1);
    int state = (int)luaL_checkinteger(L, 2);
    if (lvgl_port_lock(0)) {
        lv_obj_add_state(obj, (lv_state_t)state);
        lvgl_port_unlock();
    }
    return 0;
}

static int l_lv_obj_remove_state(lua_State *L)
{
    OBJ_ARG(L, 1);
    int state = (int)luaL_checkinteger(L, 2);
    if (lvgl_port_lock(0)) {
        lv_obj_remove_state(obj, (lv_state_t)state);
        lvgl_port_unlock();
    }
    return 0;
}

static int l_lv_obj_set_scroll_dir(lua_State *L)
{
    OBJ_ARG(L, 1);
    int dir = (int)luaL_checkinteger(L, 2);
    if (lvgl_port_lock(0)) {
        lv_obj_set_scroll_dir(obj, (lv_dir_t)dir);
        lvgl_port_unlock();
    }
    return 0;
}

static int l_lv_obj_set_scrollbar_mode(lua_State *L)
{
    OBJ_ARG(L, 1);
    int mode = (int)luaL_checkinteger(L, 2);
    if (lvgl_port_lock(0)) {
        lv_obj_set_scrollbar_mode(obj, (lv_scrollbar_mode_t)mode);
        lvgl_port_unlock();
    }
    return 0;
}

static int l_lv_obj_set_style_opacity(lua_State *L)
{
    OBJ_ARG(L, 1);
    int opa = (int)luaL_checkinteger(L, 2);
    uint32_t sel = (uint32_t)luaL_optinteger(L, 3, 0);
    lv_style_value_t v = {.num = opa};
    if (lvgl_port_lock(0)) {
        lv_obj_set_local_style_prop(obj, LV_STYLE_OPA, v, sel);
        lvgl_port_unlock();
    }
    return 0;
}

/* Generic style setter table: lv_obj_set_style_<name>(obj, value, sel) */
typedef enum {
    STY_INT,
    STY_COLOR,
    STY_FONT,
} sty_type_t;

/* Pseudo properties that expand to several LVGL style properties. */
#define STY_PAD_ALL 1000
#define STY_PAD_HOR 1001
#define STY_PAD_VER 1002

typedef struct {
    const char *name;
    int prop;
    sty_type_t type;
} style_desc_t;

static const style_desc_t s_styles[] = {
    {"bg_color", LV_STYLE_BG_COLOR, STY_COLOR},
    {"bg_opa", LV_STYLE_BG_OPA, STY_INT},
    {"bg_grad_color", LV_STYLE_BG_GRAD_COLOR, STY_COLOR},
    {"bg_grad_dir", LV_STYLE_BG_GRAD_DIR, STY_INT},
    {"bg_main_stop", LV_STYLE_BG_MAIN_STOP, STY_INT},
    {"bg_grad_stop", LV_STYLE_BG_GRAD_STOP, STY_INT},
    {"radius", LV_STYLE_RADIUS, STY_INT},
    {"opa", LV_STYLE_OPA, STY_INT},
    {"border_width", LV_STYLE_BORDER_WIDTH, STY_INT},
    {"border_color", LV_STYLE_BORDER_COLOR, STY_COLOR},
    {"border_opa", LV_STYLE_BORDER_OPA, STY_INT},
    {"border_side", LV_STYLE_BORDER_SIDE, STY_INT},
    {"text_color", LV_STYLE_TEXT_COLOR, STY_COLOR},
    {"text_font", LV_STYLE_TEXT_FONT, STY_FONT},
    {"text_align", LV_STYLE_TEXT_ALIGN, STY_INT},
    {"text_opa", LV_STYLE_TEXT_OPA, STY_INT},
    {"text_letter_space", LV_STYLE_TEXT_LETTER_SPACE, STY_INT},
    {"text_line_space", LV_STYLE_TEXT_LINE_SPACE, STY_INT},
    {"pad_all", STY_PAD_ALL, STY_INT},
    {"pad_left", LV_STYLE_PAD_LEFT, STY_INT},
    {"pad_right", LV_STYLE_PAD_RIGHT, STY_INT},
    {"pad_top", LV_STYLE_PAD_TOP, STY_INT},
    {"pad_bottom", LV_STYLE_PAD_BOTTOM, STY_INT},
    {"pad_row", LV_STYLE_PAD_ROW, STY_INT},
    {"pad_column", LV_STYLE_PAD_COLUMN, STY_INT},
    {"pad_hor", STY_PAD_HOR, STY_INT},
    {"pad_ver", STY_PAD_VER, STY_INT},
    {"width", LV_STYLE_WIDTH, STY_INT},
    {"height", LV_STYLE_HEIGHT, STY_INT},
    {"x", LV_STYLE_X, STY_INT},
    {"y", LV_STYLE_Y, STY_INT},
    {"shadow_width", LV_STYLE_SHADOW_WIDTH, STY_INT},
    {"shadow_color", LV_STYLE_SHADOW_COLOR, STY_COLOR},
    {"shadow_opa", LV_STYLE_SHADOW_OPA, STY_INT},
    {"shadow_offset_x", LV_STYLE_SHADOW_OFFSET_X, STY_INT},
    {"shadow_offset_y", LV_STYLE_SHADOW_OFFSET_Y, STY_INT},
    {"outline_width", LV_STYLE_OUTLINE_WIDTH, STY_INT},
    {"outline_color", LV_STYLE_OUTLINE_COLOR, STY_COLOR},
    {"outline_opa", LV_STYLE_OUTLINE_OPA, STY_INT},
    {"outline_pad", LV_STYLE_OUTLINE_PAD, STY_INT},
    {"line_width", LV_STYLE_LINE_WIDTH, STY_INT},
    {"line_color", LV_STYLE_LINE_COLOR, STY_COLOR},
    {"arc_width", LV_STYLE_ARC_WIDTH, STY_INT},
    {"arc_color", LV_STYLE_ARC_COLOR, STY_COLOR},
    {"arc_opa", LV_STYLE_ARC_OPA, STY_INT},
    {"img_opa", LV_STYLE_IMAGE_OPA, STY_INT},
    {"transform_rotation", LV_STYLE_TRANSFORM_ROTATION, STY_INT},
    {"transform_scale_x", LV_STYLE_TRANSFORM_SCALE_X, STY_INT},
    {"transform_scale_y", LV_STYLE_TRANSFORM_SCALE_Y, STY_INT},
    {"clip_corner", LV_STYLE_CLIP_CORNER, STY_INT},
    {"anim_duration", LV_STYLE_ANIM_DURATION, STY_INT},
};

static int apply_style(lua_State *L, const style_desc_t *d)
{
    OBJ_ARG(L, 1);
    uint32_t sel = (uint32_t)luaL_optinteger(L, 3, 0);
    lv_style_value_t v;
    memset(&v, 0, sizeof(v));
    if (d->type == STY_COLOR) {
        lua_Integer c = luaL_checkinteger(L, 2);
        v.color = lv_color_hex((uint32_t)c);
    } else if (d->type == STY_FONT) {
        int id = (int)luaL_checkinteger(L, 2);
        v.ptr = font_by_id(id);
    } else {
        v.num = (int32_t)luaL_checkinteger(L, 2);
    }
    if (lvgl_port_lock(0)) {
        if (d->prop == STY_PAD_ALL) {
            lv_obj_set_local_style_prop(obj, LV_STYLE_PAD_TOP, v, sel);
            lv_obj_set_local_style_prop(obj, LV_STYLE_PAD_BOTTOM, v, sel);
            lv_obj_set_local_style_prop(obj, LV_STYLE_PAD_LEFT, v, sel);
            lv_obj_set_local_style_prop(obj, LV_STYLE_PAD_RIGHT, v, sel);
        } else if (d->prop == STY_PAD_HOR) {
            lv_obj_set_local_style_prop(obj, LV_STYLE_PAD_LEFT, v, sel);
            lv_obj_set_local_style_prop(obj, LV_STYLE_PAD_RIGHT, v, sel);
        } else if (d->prop == STY_PAD_VER) {
            lv_obj_set_local_style_prop(obj, LV_STYLE_PAD_TOP, v, sel);
            lv_obj_set_local_style_prop(obj, LV_STYLE_PAD_BOTTOM, v, sel);
        } else {
            lv_obj_set_local_style_prop(obj, (lv_style_prop_t)d->prop, v, sel);
        }
        lvgl_port_unlock();
    }
    return 0;
}

static int style_trampoline(lua_State *L)
{
    /* upvalue 1: lightuserdata pointer to style_desc_t */
    const style_desc_t *d = (const style_desc_t *)lua_touserdata(
        L, lua_upvalueindex(1));
    return apply_style(L, d);
}

/* --------------------------------------------------------------- widgets */

static int l_lv_label_set_text(lua_State *L)
{
    OBJ_ARG(L, 1);
    size_t len = 0;
    const char *text = luaL_checklstring(L, 2, &len);
    if (lvgl_port_lock(0)) {
        lv_label_set_text(obj, text);
        lvgl_port_unlock();
    }
    return 0;
}

static int l_lv_label_set_long_mode(lua_State *L)
{
    OBJ_ARG(L, 1);
    int mode = (int)luaL_checkinteger(L, 2);
    if (lvgl_port_lock(0)) {
        lv_label_set_long_mode(obj, (lv_label_long_mode_t)mode);
        lvgl_port_unlock();
    }
    return 0;
}

static int l_lv_bar_set_value(lua_State *L)
{
    OBJ_ARG(L, 1);
    int value = (int)luaL_checkinteger(L, 2);
    int anim = (int)luaL_optinteger(L, 3, 0);
    if (lvgl_port_lock(0)) {
        lv_bar_set_value(obj, value, (lv_anim_enable_t)anim);
        lvgl_port_unlock();
    }
    return 0;
}

static int l_lv_bar_set_range(lua_State *L)
{
    OBJ_ARG(L, 1);
    int min = (int)luaL_checkinteger(L, 2);
    int max = (int)luaL_checkinteger(L, 3);
    if (lvgl_port_lock(0)) {
        lv_bar_set_range(obj, min, max);
        lvgl_port_unlock();
    }
    return 0;
}

static int l_lv_arc_set_value(lua_State *L)
{
    OBJ_ARG(L, 1);
    int value = (int)luaL_checkinteger(L, 2);
    if (lvgl_port_lock(0)) {
        lv_arc_set_value(obj, value);
        lvgl_port_unlock();
    }
    return 0;
}

static int l_lv_arc_set_range(lua_State *L)
{
    OBJ_ARG(L, 1);
    int min = (int)luaL_checkinteger(L, 2);
    int max = (int)luaL_checkinteger(L, 3);
    if (lvgl_port_lock(0)) {
        lv_arc_set_range(obj, min, max);
        lvgl_port_unlock();
    }
    return 0;
}

static int l_lv_arc_set_bg_angles(lua_State *L)
{
    OBJ_ARG(L, 1);
    int start = (int)luaL_checkinteger(L, 2);
    int end = (int)luaL_checkinteger(L, 3);
    if (lvgl_port_lock(0)) {
        lv_arc_set_bg_angles(obj, start, end);
        lvgl_port_unlock();
    }
    return 0;
}

static int l_lv_arc_set_angles(lua_State *L)
{
    OBJ_ARG(L, 1);
    int start = (int)luaL_checkinteger(L, 2);
    int end = (int)luaL_checkinteger(L, 3);
    if (lvgl_port_lock(0)) {
        lv_arc_set_angles(obj, start, end);
        lvgl_port_unlock();
    }
    return 0;
}

static int l_lv_arc_set_rotation(lua_State *L)
{
    OBJ_ARG(L, 1);
    int deg = (int)luaL_checkinteger(L, 2);
    if (lvgl_port_lock(0)) {
        lv_arc_set_rotation(obj, deg);
        lvgl_port_unlock();
    }
    return 0;
}

static int l_lv_slider_set_value(lua_State *L)
{
    OBJ_ARG(L, 1);
    int value = (int)luaL_checkinteger(L, 2);
    int anim = (int)luaL_optinteger(L, 3, 0);
    if (lvgl_port_lock(0)) {
        lv_slider_set_value(obj, value, (lv_anim_enable_t)anim);
        lvgl_port_unlock();
    }
    return 0;
}

static int l_lv_slider_set_range(lua_State *L)
{
    OBJ_ARG(L, 1);
    int min = (int)luaL_checkinteger(L, 2);
    int max = (int)luaL_checkinteger(L, 3);
    if (lvgl_port_lock(0)) {
        lv_slider_set_range(obj, min, max);
        lvgl_port_unlock();
    }
    return 0;
}

static int l_lv_slider_get_value(lua_State *L)
{
    OBJ_ARG(L, 1);
    int v = 0;
    if (lvgl_port_lock(0)) {
        v = lv_slider_get_value(obj);
        lvgl_port_unlock();
    }
    lua_pushinteger(L, v);
    return 1;
}

static int l_lv_bar_get_value(lua_State *L)
{
    OBJ_ARG(L, 1);
    int v = 0;
    if (lvgl_port_lock(0)) {
        v = lv_bar_get_value(obj);
        lvgl_port_unlock();
    }
    lua_pushinteger(L, v);
    return 1;
}

static int l_lv_arc_get_value(lua_State *L)
{
    OBJ_ARG(L, 1);
    int v = 0;
    if (lvgl_port_lock(0)) {
        v = lv_arc_get_value(obj);
        lvgl_port_unlock();
    }
    lua_pushinteger(L, v);
    return 1;
}

static int l_lv_image_set_src(lua_State *L)
{
    OBJ_ARG(L, 1);
    const char *path = luaL_checkstring(L, 2);
    char fs_path[320];
    /* LVGL FS STDIO drive letter is 'S' (CONFIG_LV_FS_STDIO_LETTER=83). */
    if (path[0] == 'S' && path[1] == ':') {
        snprintf(fs_path, sizeof(fs_path), "%s", path);
    } else if (path[0] == '/') {
        snprintf(fs_path, sizeof(fs_path), "S:%s", path);
    } else {
        /* Relative to the app directory. */
        snprintf(fs_path, sizeof(fs_path), "S:/sdcard/apps/%s/%s",
                 s_lv_app_id, path);
    }
    if (lvgl_port_lock(0)) {
        lv_image_set_src(obj, fs_path);
        lvgl_port_unlock();
    }
    return 0;
}

/* ---------------------------------------------------------------- events */

static void lv_event_bridge(lv_event_t *e)
{
    int ref = (int)(intptr_t)lv_event_get_user_data(e);
    int code = (int)lv_event_get_code(e);
    ah_lua_post_event(AH_EVT_LV, ref, code, 0);
}

static int l_lv_obj_add_event_cb(lua_State *L)
{
    OBJ_ARG(L, 1);
    luaL_checktype(L, 2, LUA_TFUNCTION);
    int filter = (int)luaL_optinteger(L, 3, LV_EVENT_ALL);
    lua_pushvalue(L, 2);
    int ref = luaL_ref(L, LUA_REGISTRYINDEX);
    if (lvgl_port_lock(0)) {
        lv_obj_add_event_cb(obj, lv_event_bridge, (lv_event_code_t)filter,
                            (void *)(intptr_t)ref);
        lvgl_port_unlock();
    }
    return 0;
}

/* --------------------------------------------------------------- screens */

static int l_lv_scr_act(lua_State *L)
{
    if (lvgl_port_lock(0)) {
        lv_obj_t *scr = lv_screen_active();
        lvgl_port_unlock();
        push_obj(L, scr);
    } else {
        lua_pushnil(L);
    }
    return 1;
}

static int l_lv_screen_load(lua_State *L)
{
    OBJ_ARG(L, 1);
    if (lvgl_port_lock(0)) {
        lv_screen_load(obj);
        lvgl_port_unlock();
    }
    return 0;
}

static int l_lv_layer_top(lua_State *L)
{
    if (lvgl_port_lock(0)) {
        lv_obj_t *o = lv_layer_top();
        lvgl_port_unlock();
        push_obj(L, o);
    } else {
        lua_pushnil(L);
    }
    return 1;
}

static int l_lv_tick_get(lua_State *L)
{
    lua_pushinteger(L, (lua_Integer)lv_tick_get());
    return 1;
}

/* ------------------------------------------------------------- register */

static void set_int_global(lua_State *L, const char *name, lua_Integer v)
{
    lua_pushinteger(L, v);
    lua_setglobal(L, name);
}

void ah_lua_lvgl_register(lua_State *L, const char *app_id)
{
    snprintf(s_lv_app_id, sizeof(s_lv_app_id), "%s",
             app_id != NULL ? app_id : "");
    /* Functions */
    static const luaL_Reg funcs[] = {
        {"lv_obj_create", l_lv_obj_create},
        {"lv_button_create", l_lv_button_create},
        {"lv_label_create", l_lv_label_create},
        {"lv_image_create", l_lv_image_create},
        {"lv_img_create", l_lv_image_create},
        {"lv_bar_create", l_lv_bar_create},
        {"lv_arc_create", l_lv_arc_create},
        {"lv_slider_create", l_lv_slider_create},
        {"lv_spinner_create", l_lv_spinner_create},
        {"lv_obj_del", l_lv_obj_del},
        {"lv_obj_clean", l_lv_obj_clean},
        {"lv_obj_set_pos", l_lv_obj_set_pos},
        {"lv_obj_set_size", l_lv_obj_set_size},
        {"lv_obj_set_width", l_lv_obj_set_width},
        {"lv_obj_set_height", l_lv_obj_set_height},
        {"lv_obj_align", l_lv_obj_align},
        {"lv_obj_center", l_lv_obj_center},
        {"lv_obj_set_flex_flow", l_lv_obj_set_flex_flow},
        {"lv_obj_set_flex_align", l_lv_obj_set_flex_align},
        {"lv_obj_add_flag", l_lv_obj_add_flag},
        {"lv_obj_remove_flag", l_lv_obj_remove_flag},
        {"lv_obj_add_state", l_lv_obj_add_state},
        {"lv_obj_remove_state", l_lv_obj_remove_state},
        {"lv_obj_set_scroll_dir", l_lv_obj_set_scroll_dir},
        {"lv_obj_set_scrollbar_mode", l_lv_obj_set_scrollbar_mode},
        {"lv_obj_set_style_opacity", l_lv_obj_set_style_opacity},
        {"lv_label_set_text", l_lv_label_set_text},
        {"lv_label_set_long_mode", l_lv_label_set_long_mode},
        {"lv_bar_set_value", l_lv_bar_set_value},
        {"lv_bar_set_range", l_lv_bar_set_range},
        {"lv_arc_set_value", l_lv_arc_set_value},
        {"lv_arc_set_range", l_lv_arc_set_range},
        {"lv_arc_set_bg_angles", l_lv_arc_set_bg_angles},
        {"lv_arc_set_angles", l_lv_arc_set_angles},
        {"lv_arc_set_rotation", l_lv_arc_set_rotation},
        {"lv_slider_set_value", l_lv_slider_set_value},
        {"lv_slider_set_range", l_lv_slider_set_range},
        {"lv_slider_get_value", l_lv_slider_get_value},
        {"lv_bar_get_value", l_lv_bar_get_value},
        {"lv_arc_get_value", l_lv_arc_get_value},
        {"lv_obj_add_event_cb", l_lv_obj_add_event_cb},
        {"lv_scr_act", l_lv_scr_act},
        {"lv_screen_active", l_lv_scr_act},
        {"lv_screen_load", l_lv_screen_load},
        {"lv_scr_load", l_lv_screen_load},
        {"lv_layer_top", l_lv_layer_top},
        {"lv_tick_get", l_lv_tick_get},
        {NULL, NULL},
    };
    for (const luaL_Reg *r = funcs; r->name != NULL; r++) {
        lua_pushcfunction(L, r->func);
        lua_setglobal(L, r->name);
    }

    /* lv_image_set_src resolves relative paths against the app directory. */
    lua_pushcfunction(L, l_lv_image_set_src);
    lua_setglobal(L, "lv_image_set_src");
    lua_pushcfunction(L, l_lv_image_set_src);
    lua_setglobal(L, "lv_img_set_src");

    /* Generic style setters */
    for (size_t i = 0; i < sizeof(s_styles) / sizeof(s_styles[0]); i++) {
        char name[64];
        snprintf(name, sizeof(name), "lv_obj_set_style_%s", s_styles[i].name);
        lua_pushlightuserdata(L, (void *)&s_styles[i]);
        lua_pushcclosure(L, style_trampoline, 1);
        lua_setglobal(L, name);
    }

    /* Constants */
    set_int_global(L, "LV_PART_MAIN", LV_PART_MAIN);
    set_int_global(L, "LV_PART_INDICATOR", LV_PART_INDICATOR);
    set_int_global(L, "LV_PART_KNOB", LV_PART_KNOB);
    set_int_global(L, "LV_PART_ITEMS", LV_PART_ITEMS);
    set_int_global(L, "LV_PART_SCROLLBAR", LV_PART_SCROLLBAR);
    set_int_global(L, "LV_STATE_DEFAULT", LV_STATE_DEFAULT);
    set_int_global(L, "LV_STATE_CHECKED", LV_STATE_CHECKED);
    set_int_global(L, "LV_STATE_FOCUSED", LV_STATE_FOCUSED);
    set_int_global(L, "LV_STATE_DISABLED", LV_STATE_DISABLED);
    set_int_global(L, "LV_STATE_PRESSED", LV_STATE_PRESSED);

    set_int_global(L, "LV_OPA_TRANSP", LV_OPA_TRANSP);
    set_int_global(L, "LV_OPA_0", LV_OPA_0);
    set_int_global(L, "LV_OPA_10", LV_OPA_10);
    set_int_global(L, "LV_OPA_20", LV_OPA_20);
    set_int_global(L, "LV_OPA_30", LV_OPA_30);
    set_int_global(L, "LV_OPA_40", LV_OPA_40);
    set_int_global(L, "LV_OPA_50", LV_OPA_50);
    set_int_global(L, "LV_OPA_60", LV_OPA_60);
    set_int_global(L, "LV_OPA_70", LV_OPA_70);
    set_int_global(L, "LV_OPA_80", LV_OPA_80);
    set_int_global(L, "LV_OPA_90", LV_OPA_90);
    set_int_global(L, "LV_OPA_COVER", LV_OPA_COVER);

    set_int_global(L, "LV_ALIGN_DEFAULT", LV_ALIGN_DEFAULT);
    set_int_global(L, "LV_ALIGN_TOP_LEFT", LV_ALIGN_TOP_LEFT);
    set_int_global(L, "LV_ALIGN_TOP_MID", LV_ALIGN_TOP_MID);
    set_int_global(L, "LV_ALIGN_TOP_RIGHT", LV_ALIGN_TOP_RIGHT);
    set_int_global(L, "LV_ALIGN_BOTTOM_LEFT", LV_ALIGN_BOTTOM_LEFT);
    set_int_global(L, "LV_ALIGN_BOTTOM_MID", LV_ALIGN_BOTTOM_MID);
    set_int_global(L, "LV_ALIGN_BOTTOM_RIGHT", LV_ALIGN_BOTTOM_RIGHT);
    set_int_global(L, "LV_ALIGN_LEFT_MID", LV_ALIGN_LEFT_MID);
    set_int_global(L, "LV_ALIGN_RIGHT_MID", LV_ALIGN_RIGHT_MID);
    set_int_global(L, "LV_ALIGN_CENTER", LV_ALIGN_CENTER);
    set_int_global(L, "LV_ALIGN_OUT_TOP_MID", LV_ALIGN_OUT_TOP_MID);
    set_int_global(L, "LV_ALIGN_OUT_BOTTOM_MID", LV_ALIGN_OUT_BOTTOM_MID);

    set_int_global(L, "LV_TEXT_ALIGN_AUTO", LV_TEXT_ALIGN_AUTO);
    set_int_global(L, "LV_TEXT_ALIGN_LEFT", LV_TEXT_ALIGN_LEFT);
    set_int_global(L, "LV_TEXT_ALIGN_CENTER", LV_TEXT_ALIGN_CENTER);
    set_int_global(L, "LV_TEXT_ALIGN_RIGHT", LV_TEXT_ALIGN_RIGHT);

    set_int_global(L, "LV_LABEL_LONG_MODE_WRAP", LV_LABEL_LONG_MODE_WRAP);
    set_int_global(L, "LV_LABEL_LONG_MODE_DOTS", LV_LABEL_LONG_MODE_DOTS);
    set_int_global(L, "LV_LABEL_LONG_MODE_SCROLL",
                   LV_LABEL_LONG_MODE_SCROLL);
    set_int_global(L, "LV_LABEL_LONG_MODE_SCROLL_CIRCULAR",
                   LV_LABEL_LONG_MODE_SCROLL_CIRCULAR);
    set_int_global(L, "LV_LABEL_LONG_MODE_CLIP", LV_LABEL_LONG_MODE_CLIP);

    set_int_global(L, "LV_FLEX_FLOW_ROW", LV_FLEX_FLOW_ROW);
    set_int_global(L, "LV_FLEX_FLOW_COLUMN", LV_FLEX_FLOW_COLUMN);
    set_int_global(L, "LV_FLEX_FLOW_ROW_WRAP", LV_FLEX_FLOW_ROW_WRAP);
    set_int_global(L, "LV_FLEX_FLOW_COLUMN_WRAP",
                   LV_FLEX_FLOW_COLUMN_WRAP);
    set_int_global(L, "LV_FLEX_ALIGN_START", LV_FLEX_ALIGN_START);
    set_int_global(L, "LV_FLEX_ALIGN_END", LV_FLEX_ALIGN_END);
    set_int_global(L, "LV_FLEX_ALIGN_CENTER", LV_FLEX_ALIGN_CENTER);
    set_int_global(L, "LV_FLEX_ALIGN_SPACE_BETWEEN",
                   LV_FLEX_ALIGN_SPACE_BETWEEN);
    set_int_global(L, "LV_FLEX_ALIGN_SPACE_AROUND",
                   LV_FLEX_ALIGN_SPACE_AROUND);
    set_int_global(L, "LV_FLEX_ALIGN_SPACE_EVENLY",
                   LV_FLEX_ALIGN_SPACE_EVENLY);

    set_int_global(L, "LV_OBJ_FLAG_HIDDEN", LV_OBJ_FLAG_HIDDEN);
    set_int_global(L, "LV_OBJ_FLAG_CLICKABLE", LV_OBJ_FLAG_CLICKABLE);
    set_int_global(L, "LV_OBJ_FLAG_SCROLLABLE", LV_OBJ_FLAG_SCROLLABLE);
    set_int_global(L, "LV_OBJ_FLAG_CHECKABLE", LV_OBJ_FLAG_CHECKABLE);
    set_int_global(L, "LV_OBJ_FLAG_EVENT_BUBBLE", LV_OBJ_FLAG_EVENT_BUBBLE);
    set_int_global(L, "LV_OBJ_FLAG_FLOATING", LV_OBJ_FLAG_FLOATING);

    set_int_global(L, "LV_DIR_NONE", LV_DIR_NONE);
    set_int_global(L, "LV_DIR_HOR", LV_DIR_HOR);
    set_int_global(L, "LV_DIR_VER", LV_DIR_VER);
    set_int_global(L, "LV_DIR_ALL", LV_DIR_ALL);

    set_int_global(L, "LV_SCROLLBAR_MODE_OFF", LV_SCROLLBAR_MODE_OFF);
    set_int_global(L, "LV_SCROLLBAR_MODE_ON", LV_SCROLLBAR_MODE_ON);
    set_int_global(L, "LV_SCROLLBAR_MODE_ACTIVE", LV_SCROLLBAR_MODE_ACTIVE);
    set_int_global(L, "LV_SCROLLBAR_MODE_AUTO", LV_SCROLLBAR_MODE_AUTO);

    set_int_global(L, "LV_BORDER_SIDE_NONE", LV_BORDER_SIDE_NONE);
    set_int_global(L, "LV_BORDER_SIDE_BOTTOM", LV_BORDER_SIDE_BOTTOM);
    set_int_global(L, "LV_BORDER_SIDE_TOP", LV_BORDER_SIDE_TOP);
    set_int_global(L, "LV_BORDER_SIDE_LEFT", LV_BORDER_SIDE_LEFT);
    set_int_global(L, "LV_BORDER_SIDE_RIGHT", LV_BORDER_SIDE_RIGHT);
    set_int_global(L, "LV_BORDER_SIDE_FULL", LV_BORDER_SIDE_FULL);

    set_int_global(L, "LV_GRAD_DIR_NONE", LV_GRAD_DIR_NONE);
    set_int_global(L, "LV_GRAD_DIR_VER", LV_GRAD_DIR_VER);
    set_int_global(L, "LV_GRAD_DIR_HOR", LV_GRAD_DIR_HOR);

    set_int_global(L, "LV_ANIM_OFF", LV_ANIM_OFF);
    set_int_global(L, "LV_ANIM_ON", LV_ANIM_ON);

    set_int_global(L, "LV_EVENT_ALL", LV_EVENT_ALL);
    set_int_global(L, "LV_EVENT_PRESSED", LV_EVENT_PRESSED);
    set_int_global(L, "LV_EVENT_PRESSING", LV_EVENT_PRESSING);
    set_int_global(L, "LV_EVENT_PRESS_LOST", LV_EVENT_PRESS_LOST);
    set_int_global(L, "LV_EVENT_SHORT_CLICKED", LV_EVENT_SHORT_CLICKED);
    set_int_global(L, "LV_EVENT_LONG_PRESSED", LV_EVENT_LONG_PRESSED);
    set_int_global(L, "LV_EVENT_LONG_PRESSED_REPEAT",
                   LV_EVENT_LONG_PRESSED_REPEAT);
    set_int_global(L, "LV_EVENT_CLICKED", LV_EVENT_CLICKED);
    set_int_global(L, "LV_EVENT_RELEASED", LV_EVENT_RELEASED);
    set_int_global(L, "LV_EVENT_VALUE_CHANGED", LV_EVENT_VALUE_CHANGED);
    set_int_global(L, "LV_EVENT_READY", LV_EVENT_READY);
    set_int_global(L, "LV_EVENT_CANCEL", LV_EVENT_CANCEL);

    /* Font ids */
    set_int_global(L, "LV_FONT_MONTSERRAT_12", 12);
    set_int_global(L, "LV_FONT_MONTSERRAT_14", 14);
    set_int_global(L, "LV_FONT_MONTSERRAT_16", 16);
    set_int_global(L, "LV_FONT_MONTSERRAT_18", 18);
    set_int_global(L, "LV_FONT_MONTSERRAT_20", 20);
    set_int_global(L, "LV_FONT_MONTSERRAT_24", 24);
    set_int_global(L, "LV_FONT_MONTSERRAT_28", 28);
    set_int_global(L, "LV_FONT_MONTSERRAT_32", 32);
    set_int_global(L, "LV_FONT_MONTSERRAT_40", 40);
    set_int_global(L, "LV_FONT_MONTSERRAT_48", 48);
    set_int_global(L, "LV_FONT_P4X_16", 1016);
    set_int_global(L, "LV_FONT_P4X_18", 1018);
    set_int_global(L, "LV_FONT_P4X_24", 1024);
    set_int_global(L, "LV_FONT_CN_16", 1016);
    set_int_global(L, "LV_FONT_CN_18", 1018);
    set_int_global(L, "LV_FONT_CN_24", 1024);
    set_int_global(L, "LV_FONT_DEFAULT", 14);
}
