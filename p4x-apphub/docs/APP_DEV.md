# P4X AppHub Lua 应用开发指南

本文档说明 P4X AppHub 固件中 Lua 应用的目录结构、运行模型和全部可用 API。应用接口参考了 [holocubic-apps](https://github.com/clocteck/holocubic-apps) 的命名与语义，便于迁移。

## 1. 应用目录与元信息

```text
/sdcard/apps/<app-id>/
  app.info        # 必需，key = value 格式
  main.lua        # 必需，入口脚本（文件名由 app.info 的 entry 指定）
  main.png        # 可选，应用图标（网页应用卡片显示）
  assets/...      # 可选，图片、字体、数据等资源
```

`app.info` 示例：

```ini
name = Clock
name_zh_cn = 数字时钟
version = 1.0.0
kind = app
category = clock
entry = main.lua
icon = main.png
description = Digital clock and date
```

- `app-id` 只能包含字母、数字、`_`、`-`，不能以 `.` 或 `-` 开头，最长 31 个字符。
- 应用必须同时有 `app.info` 和入口脚本才会出现在列表里。
- 路径参数支持 `/sd/...` 与 `/sdcard/...` 两种写法（等价）。应用内资源建议使用绝对路径 `/sd/apps/<app-id>/...`，`lv_image_set_src` 的相对路径会自动按应用目录解析。

## 2. 运行模型与生命周期

1. 在启动器点应用卡片、网页点“运行”，或调用 `app.launch(id)` 时，固件为应用创建全新的 `lua_State`。
2. 固件先加载全部绑定模块，然后执行入口脚本（带 traceback 保护）。
3. 入口脚本通常负责创建界面、注册定时器/事件回调，然后返回。脚本返回后 VM 保持存活，应用任务循环负责：
   - 分发 LVGL 事件（`lv_obj_add_event_cb` 注册的回调）；
   - 分发按键事件（`key.on` 注册的回调，或默认退出）；
   - 触发 `tmr` 定时器；
   - 分发 `http` 异步回调；
   - 定期做 Lua 垃圾回收。
4. 应用退出方式：
   - 点屏幕左下角 **返回** 按钮：若注册了 HOME 处理函数则交给它处理（应调用 `app.exit()`）；否则直接退出；
   - 网页点“停止应用”、调用 `app.exit()`、或启动另一个应用；
   - 应用脚本运行出错（显示错误信息并回到启动器）。
5. 退出时 VM 被销毁、屏幕恢复为启动器。**不保证 `__gc` 之外的清理逻辑执行**，重要状态请及时写文件。

注意：

- 所有 Lua 代码（入口、定时器回调、事件回调）都在同一个应用任务中串行执行，不需要考虑 Lua 侧并发。
- LVGL 调用由绑定自动加锁，但**不要写死循环**。固件用指令计数钩子检测停止请求，`while true do end` 会卡住当前应用（可用“停止应用”打断）。
- `http` 同步请求、`sys.delay` 会阻塞应用任务（LVGL 界面与网页服务仍可响应），超时请自行控制。

## 3. 最小示例

```lua
local root = lv_scr_act()
lv_obj_clean(root)
lv_obj_set_style_bg_color(root, 0x0F1218, 0)
lv_obj_set_style_bg_opa(root, 255, 0)

local title = lv_label_create(root)
lv_label_set_text(title, "Hello, AppHub!")
lv_obj_set_style_text_color(title, 0xFFFFFF, 0)
lv_obj_set_style_text_font(title, LV_FONT_MONTSERRAT_24, 0)
lv_obj_align(title, LV_ALIGN_CENTER, 0, -20)

local tick = 0
local sub = lv_label_create(root)
lv_label_set_text(sub, "tick: 0")
lv_obj_set_style_text_color(sub, 0x24D6B5, 0)
lv_obj_set_style_text_font(sub, LV_FONT_MONTSERRAT_16, 0)
lv_obj_align(sub, LV_ALIGN_CENTER, 0, 24)

local t = tmr.create()
t:alarm(1000, tmr.ALARM_AUTO, function()
  tick = tick + 1
  lv_label_set_text(sub, "tick: " .. tick)
end)
```

屏幕逻辑分辨率固定为 **480 × 480**，背景色常用 `0x0F1218`，强调色 `0x24D6B5`。

## 4. 全局函数

- `print(...)`：把参数拼接后写入设备日志（网页“日志 / 实时日志”可见）。
- Lua 5.4 标准库：`base`、`table`、`string`、`math`、`utf8`、`coroutine` 已开启；**没有** `io`、`os`、`package`、`require`（文件操作请用 `file` 模块）。

## 5. LVGL 界面绑定

界面风格与 holocubic 相同：直接使用全局 `lv_*` 函数与 `LV_*` 常量。对象在 Lua 中是轻量指针，**删除后不要继续使用**。

### 5.1 对象与布局

| 函数 | 说明 |
|---|---|
| `lv_scr_act()` / `lv_screen_active()` | 当前屏幕根对象（应用启动时固件已创建一个新的空屏幕） |
| `lv_obj_create(parent\|nil)` | 创建基础对象；`parent` 为 `nil` 时创建新屏幕 |
| `lv_obj_del(obj)` / `lv_obj_clean(obj)` | 删除对象 / 清空子对象 |
| `lv_obj_set_pos(obj, x, y)` | 设置坐标 |
| `lv_obj_set_size(obj, w, h)` / `lv_obj_set_width` / `lv_obj_set_height` | 设置尺寸 |
| `lv_obj_align(obj, align, x_off, y_off)` | 相对父对象对齐（`LV_ALIGN_*`） |
| `lv_obj_center(obj)` | 父对象居中 |
| `lv_obj_set_flex_flow(obj, flow)` | 弹性布局：`LV_FLEX_FLOW_ROW` / `COLUMN` / `ROW_WRAP` / `COLUMN_WRAP` |
| `lv_obj_set_flex_align(obj, main, cross, track)` | 弹性对齐：`LV_FLEX_ALIGN_*` |
| `lv_obj_add_flag(obj, flag)` / `lv_obj_remove_flag(obj, flag)` | 对象标志：`LV_OBJ_FLAG_HIDDEN` / `CLICKABLE` / `SCROLLABLE` 等 |
| `lv_obj_add_state(obj, state)` / `lv_obj_remove_state(obj, state)` | 状态：`LV_STATE_DISABLED` / `PRESSED` / `CHECKED` 等 |
| `lv_obj_set_scroll_dir(obj, dir)` | 滚动方向：`LV_DIR_NONE/HOR/VER/ALL` |
| `lv_obj_set_scrollbar_mode(obj, mode)` | `LV_SCROLLBAR_MODE_OFF/ON/ACTIVE/AUTO` |
| `lv_screen_load(obj)` / `lv_scr_load(obj)` | 加载屏幕 |
| `lv_layer_top()` | 顶层图层 |
| `lv_tick_get()` | LVGL 毫秒计数 |

### 5.2 样式

样式函数统一签名：`lv_obj_set_style_<name>(obj, value, selector)`，`selector` 省略时为 `0`（`LV_PART_MAIN | LV_STATE_DEFAULT`）；可按需传入 `LV_PART_INDICATOR`、`LV_PART_KNOB`、`LV_STATE_PRESSED` 等组合（按位或）。

颜色值使用 24 位整数 `0xRRGGBB`；字体值使用 `LV_FONT_*` 常量。

| 样式名 | 值类型 | 说明 |
|---|---|---|
| `bg_color` / `bg_opa` | 颜色 / 0–255 | 背景色与不透明度 |
| `bg_grad_color` / `bg_grad_dir` / `bg_main_stop` / `bg_grad_stop` | 颜色 / 枚举 / 0–255 | 背景渐变 |
| `radius` | 像素 | 圆角 |
| `opa` | 0–255 | 整个对象的不透明度 |
| `border_width` / `border_color` / `border_opa` / `border_side` | 像素 / 颜色 / 0–255 / 枚举 | 边框 |
| `text_color` / `text_opa` / `text_font` / `text_align` / `text_letter_space` / `text_line_space` | 颜色 / 0–255 / 字体 / 枚举 / 像素 | 文本 |
| `pad_all` / `pad_left` / `pad_right` / `pad_top` / `pad_bottom` / `pad_row` / `pad_column` / `pad_hor` / `pad_ver` | 像素 | 内边距与间距（`pad_row`/`pad_column` 对应弹性布局的行列间距） |
| `width` / `height` / `x` / `y` | 像素 | 尺寸与位置 |
| `shadow_width` / `shadow_color` / `shadow_opa` / `shadow_offset_x` / `shadow_offset_y` | 像素 / 颜色 / 0–255 / 像素 | 阴影 |
| `outline_width` / `outline_color` / `outline_opa` / `outline_pad` | 像素 / 颜色 / 0–255 / 像素 | 外描边 |
| `line_width` / `line_color` | 像素 / 颜色 | 线条 |
| `arc_width` / `arc_color` / `arc_opa` | 像素 / 颜色 / 0–255 | 圆弧 |
| `img_opa` | 0–255 | 图片透明度 |
| `transform_rotation` / `transform_scale_x` / `transform_scale_y` | 0.1° / 256=100% | 变换（LVGL 9.5 单位） |
| `clip_corner` | 0/1 | 圆角裁剪 |
| `anim_duration` | 毫秒 | 状态切换动画时长 |

另有便捷函数 `lv_obj_set_style_opacity(obj, opa, sel)`。

字体常量（`lv_obj_set_style_text_font` 的取值）：

- `LV_FONT_MONTSERRAT_12/14/16/18/20/24/28/32/40/48`：英文/数字
- `LV_FONT_P4X_16` / `LV_FONT_P4X_18` / `LV_FONT_P4X_24`（别名 `LV_FONT_CN_*`）：Noto Sans SC，覆盖 ASCII、标点符号与常用 3000 汉字
- `LV_FONT_DEFAULT`（等同 14）

### 5.3 控件

| 控件 | 创建 | 专用函数 |
|---|---|---|
| 按钮 | `lv_button_create(parent)` | 无（用事件回调） |
| 标签 | `lv_label_create(parent)` | `lv_label_set_text(obj, text)`、`lv_label_set_long_mode(obj, mode)` |
| 图片 | `lv_image_create(parent)` / `lv_img_create` | `lv_image_set_src(obj, path)` / `lv_img_set_src`，支持 PNG/BMP，如 `/sd/apps/hello/main.png` 或相对路径 `main.png` |
| 进度条 | `lv_bar_create(parent)` | `lv_bar_set_range(obj, min, max)`、`lv_bar_set_value(obj, v, anim)`、`lv_bar_get_value(obj)` |
| 圆弧 | `lv_arc_create(parent)` | `lv_arc_set_range`、`lv_arc_set_value`、`lv_arc_get_value`、`lv_arc_set_bg_angles(obj, start, end)`、`lv_arc_set_angles`、`lv_arc_set_rotation` |
| 滑块 | `lv_slider_create(parent)` | `lv_slider_set_range`、`lv_slider_set_value(obj, v, anim)`、`lv_slider_get_value` |
| 加载圈 | `lv_spinner_create(parent)` | 无 |
| 基础容器 | `lv_obj_create(parent)` | 所有布局与样式函数 |

标签长文本模式：`LV_LABEL_LONG_MODE_WRAP`（自动换行）、`LV_LABEL_LONG_MODE_DOTS`（末尾省略号）、`LV_LABEL_LONG_MODE_SCROLL`、`LV_LABEL_LONG_MODE_SCROLL_CIRCULAR`、`LV_LABEL_LONG_MODE_CLIP`。

### 5.4 事件

```lua
lv_obj_add_event_cb(obj, function(event_code)
  if event_code == LV_EVENT_CLICKED then
    -- ...
  end
end, LV_EVENT_CLICKED)
```

- 第三个参数是事件过滤器（`LV_EVENT_CLICKED`、`LV_EVENT_VALUE_CHANGED`、`LV_EVENT_PRESSED`、`LV_EVENT_RELEASED`、`LV_EVENT_LONG_PRESSED` 等，或 `LV_EVENT_ALL`）。
- 回调参数为事件代码整数（与 `LV_EVENT_*` 常量比较）。
- 回调在应用任务中执行，可安全调用所有 Lua API。

### 5.5 对齐 / 状态 / 标志常量

- `LV_ALIGN_DEFAULT/TOP_LEFT/TOP_MID/TOP_RIGHT/BOTTOM_LEFT/BOTTOM_MID/BOTTOM_RIGHT/LEFT_MID/RIGHT_MID/CENTER/OUT_TOP_MID/OUT_BOTTOM_MID`
- `LV_TEXT_ALIGN_AUTO/LEFT/CENTER/RIGHT`
- `LV_STATE_DEFAULT/CHECKED/FOCUSED/DISABLED/PRESSED`
- `LV_PART_MAIN/INDICATOR/KNOB/ITEMS/SCROLLBAR`
- `LV_OPA_TRANSP/0/10/.../90/COVER`
- `LV_OBJ_FLAG_HIDDEN/CLICKABLE/SCROLLABLE/CHECKABLE/EVENT_BUBBLE/FLOATING`
- `LV_DIR_NONE/HOR/VER/ALL`
- `LV_SCROLLBAR_MODE_OFF/ON/ACTIVE/AUTO`
- `LV_BORDER_SIDE_NONE/BOTTOM/TOP/LEFT/RIGHT/FULL`
- `LV_GRAD_DIR_NONE/VER/HOR`
- `LV_ANIM_OFF/ON`

## 6. 模块参考

### 6.1 `app`

| API | 说明 |
|---|---|
| `app.exit()` | 请求退出当前应用（当前回调返回后生效） |
| `app.exiting()` | 是否已收到退出/停止请求 |
| `app.list()` | 返回应用数组 `{ {id, name, version, description, entry, kind, category, dir}, ... }` |
| `app.current()` | 当前应用信息表；失败返回 `nil` |
| `app.launch(id)` | 请求启动另一个应用，返回 `true` 或 `nil, err` |
| `app.rescan()` | 重新扫描 `/sdcard/apps`，返回应用数量 |
| `app.route_base()` | 返回 `"/apps/<app-id>"`（保留） |

### 6.2 `tmr`

| API | 说明 |
|---|---|
| `tmr.create()` | 创建定时器对象（最多 24 个同时使用） |
| `timer:alarm(ms, mode, fn)` | 启动定时器；`mode` 为 `tmr.ALARM_SINGLE`(0) 或 `tmr.ALARM_AUTO`(1)；回调参数为定时器对象 |
| `timer:stop()` | 暂停 |
| `timer:unregister()` | 停止并释放定时器 |
| `tmr.delay(ms)` | 阻塞延时（等同 `sys.delay`） |

```lua
local t = tmr.create()
t:alarm(500, tmr.ALARM_AUTO, function()
  print("tick", sys.millis())
end)
```

### 6.3 `key`

| API / 常量 | 说明 |
|---|---|
| `key.on(code, fn)` / `key.on(fn)` | 注册指定按键或全部按键的处理函数 `fn(code, evt)` |
| `key.off(code?)` / `key.off()` | 取消指定或全部按键监听 |
| `key.HOME` (0)、`LEFT`(1)、`RIGHT`(2)、`UP`(3)、`DOWN`(4) | 按键码；CoreP4X 上 `HOME` 对应屏幕左下角“返回”按钮 |
| `key.SHORT`(0)、`LONG_START`(1)、`LONG_REPEAT`(2)、`LONG_END`(3) | 事件类型 |

未注册 HOME 处理函数时，点“返回”按钮直接退出应用。注册后由应用决定是否 `app.exit()`：

```lua
key.on(key.HOME, function(code, evt)
  if code == key.HOME and evt == key.SHORT then
    app.exit()
  end
end)
```

### 6.4 `file`

路径参数支持 `/sd/...` 与 `/sdcard/...`；任何包含 `..` 或越出 SD 卡的路径都会被拒绝。

| API | 说明 |
|---|---|
| `file.listdir([path])` | 返回数组 `{ {name=..., size=..., is_dir=bool}, ... }`；默认列出当前应用目录 |
| `file.stat(path)` | 返回 `{name, size, is_dir}`；失败返回 `nil, err` |
| `file.exists(path)` | 返回布尔值 |
| `file.getcontents(path)` | 读取整个文件（≤ 8 MB），返回字符串；失败 `nil, err` |
| `file.putcontents(path, data)` | 写入整个文件（自动创建父目录），返回 `true`；失败 `nil, err` |
| `file.open(path, mode)` | 打开文件，返回句柄；`mode` 为 `"r"` `"w"` `"a"` `"r+"` `"w+"` `"a+"`（可带 `b`） |
| `file.mkdir(path)` | 递归创建目录 |
| `file.remove(path)` | 删除文件 |
| `file.rmdir(path)` | 递归删除目录（拒绝删除 `/sd`、`/sd/apps`） |
| `file.rename(old, new)` | 重命名/移动 |
| `file.fsinfo()` | 返回 `remain_bytes, used_bytes, total_bytes` |

文件句柄方法：`fd:read([n])`、`fd:readline()`、`fd:write(s)`、`fd:writeline(s)`、`fd:seek(whence, offset)`（`"set"`/`"cur"`/`"end"`）、`fd:flush()`、`fd:close()`。句柄在 GC 时自动关闭。

```lua
local fd = file.open("/sd/apps/hello/data.txt", "w+")
if fd then
  fd:writeline("hello")
  fd:seek("set", 0)
  print(fd:readline())
  fd:close()
end

for _, e in ipairs(file.listdir("/sd/apps") or {}) do
  print(e.name, e.size, e.is_dir)
end
```

### 6.5 `sys`

| API | 说明 |
|---|---|
| `sys.version()` | 固件版本字符串（如 `"1.0.0"`） |
| `sys.getip()` | 当前 IPv4 地址字符串；未联网返回 `nil` |
| `sys.info()` | 表：`version, ip, mac, link_up, sd_mounted, sd_total_mb, sd_free_mb, uptime_ms, heap_free, app` |
| `sys.time()` | Unix 时间戳（秒，NTP 同步后准确） |
| `sys.localtime()` | 表：`year, month, day, hour, min, sec, wday, yday`（中国时区 UTC+8） |
| `sys.millis()` | 开机以来毫秒数 |
| `sys.delay(ms)` | 阻塞延时（最长 60000 ms） |
| `sys.setbrightness(pct)` / `sys.getbrightness()` | 屏幕背光 0–100 |
| `sys.heap()` | 返回 `free_internal_bytes, free_psram_bytes` |
| `sys.sdcard()` | 表：`mounted, total_mb, free_mb` |
| `sys.reboot()` | 重启设备（回到多系统菜单） |

### 6.6 `http`（客户端）

支持 HTTP/HTTPS（使用 ESP-IDF 证书包）。同步调用返回 `code, body, headers`（失败返回 `nil, err`）；带回调时在应用任务中异步调用 `callback(code, body, headers)`（失败 `callback(nil, err)`）。

| API | 说明 |
|---|---|
| `http.get(url[, options][, callback])` | GET |
| `http.post(url, options, body[, callback])` | POST |
| `http.put(url, options, body[, callback])` | PUT |
| `http.delete(url, options[, body][, callback])` | DELETE |
| `http.request(url, method[, options][, body][, callback])` | 任意方法 |

`options` 表：`headers = { ["Content-Type"] = "application/json", ... }`、`timeout = 毫秒`（默认 10000）。响应体上限 512 KB。

```lua
local code, body, headers = http.get("http://example.com/")
print(code, body and #body)

http.get("http://example.com/", { timeout = 5000 }, function(code, body)
  print("async", code, body and #body)
end)
```

> 同步请求期间应用任务阻塞，界面仍可刷新与触摸，但该应用的事件回调会延后执行；耗时请求建议使用回调形式。

### 6.7 `sjson`

```lua
local text = sjson.encode({ name = "P4X", values = { 1, 2, 3 }, ok = true })
local t = sjson.decode('{"temp": 23.5, "items": [1,2]}')
print(t.temp, t.items[2])
```

- Lua 表键 1..n 连续整数 → JSON 数组；其他表 → JSON 对象。
- JSON `null` 解码为 `nil`；嵌套深度上限 32。

### 6.8 `log` 与 `print`

- `print(...)` → 日志级别 `I`，前缀 `[app-id]`。
- `log.info(...)` / `log.warn(...)` / `log.error(...)` → 对应级别。
- 所有输出同时出现在网页“日志”和“实时日志”面板，以及串口调试口。

### 6.9 `wifi`（兼容层）

CoreP4X 通过有线以太网联网，为兼容 holocubic 应用保留：

```lua
local ip, netmask, gateway = wifi.sta.getip()
```

等价于读取以太网地址；未联网返回 `nil`。

## 7. 调试建议

- 使用网页 **代码 DevRun** 快速迭代：改完点“保存并运行”，右侧看日志，概览页看屏幕预览。
- 图片不显示时：确认文件在应用目录内且是 PNG/BMP；用 `file.exists("/sd/apps/<id>/a.png")` 检查。
- 应用启动失败会在启动器底部显示错误，完整 traceback 在“日志”里。
- 应用卡住：网页点“停止应用”或启动另一个应用；固件会通过指令钩子打断死循环。
- 需要跨重启保存数据：写到 `/sd/apps/<id>/data.json`（`file.putcontents` / `sjson.encode`）。

## 8. 与 holocubic Lua API 的主要差异

| 项目 | holocubic | P4X AppHub |
|---|---|---|
| 按键 | 物理五向键 | 仅 `key.HOME`（屏幕左下角返回按钮） |
| 网络 | Wi-Fi（C6） | 有线以太网，`wifi.sta.getip()` 返回以太网地址 |
| `http` | 回调/连接对象 | 同步返回或回调（无连接对象） |
| `httpd` | 可用 | 不提供（用固件 REST API） |
| 图片解码 | PNG/GIF/JPG 等 | PNG、BMP |
| 动画 | `lv_anim_*` | 用 `tmr` 定时器 + 样式更新实现（无 `lv_anim_t`） |
| `.so` 扩展 / Host ABI | 支持 | 不支持 |
| `imu` / `i2s` / `ble` / `np` / `viper` | 支持 | 不提供 |
| `sys.setbrightness` | `sys.setbrightness(level)` | 同名可用（0–100） |
