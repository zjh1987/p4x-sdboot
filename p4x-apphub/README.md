# P4X AppHub

面向 **M5Stack CoreP4X（ESP32-P4，16 MB Flash / 32 MB PSRAM）** 的 SD 卡 Lua 应用平台固件：
设备通过**有线以太网**获取 IP 后，用电脑浏览器打开 `http://<设备IP>/` 即可新建、在线编辑、上传、运行和调试 Lua 应用，无需反复烧录固件。

本固件与 [p4x-sdboot](https://github.com/zjh1987/p4x-sdboot) 多系统启动器配套使用：安装到 `ota_0` 活动槽，在启动菜单里选择即可进入；设备复位后自动回到多系统菜单。应用布局与 [holocubic-apps](https://github.com/clocteck/holocubic-apps) 保持一致（`/sdcard/apps/<app-id>/app.info + main.lua`），方便迁移现成的 Lua 应用。

## 特性

- **开机即用**：480×480 LVGL 启动界面，直接显示设备地址 `http://<IP>/`、以太网状态、SD 卡容量和应用列表；点按应用卡片即可运行。
- **网页 IDE（设备本地提供，无需外网）**：
  - 概览：设备信息、屏幕实时预览（BMP 截图）、重启/重新扫描；
  - 应用：新建、运行、停止、删除、上传 ZIP 安装；
  - 代码 DevRun：在线编辑 `/sdcard/apps/devrun/main.lua`，一键保存并运行，内置模板与实时日志；
  - 文件：浏览 `/sdcard` 目录、在线编辑文本文件、上传/下载/重命名/删除/新建文件夹；
  - 日志：固件与应用日志实时查看。
- **Lua 5.4 应用运行时**：每个应用一个独立 `lua_State`，内置 `lv_*`（LVGL 9.5 绑定）、`app`、`tmr`、`key`、`file`、`sys`、`http`、`sjson`、`log`、`wifi` 等模块。
- **标准应用包格式**：`app.info` + `main.lua` + 可选图标/资源，支持 `.zip` 上传后自动识别并安装。
- **稳定的网络与存储**：有线以太网（IP101 PHY，DHCP，自动 NTP 对时）；SD 卡 FAT32，应用与文件全部存放在 SD 卡上，切换/重启不丢失。
- **与多系统启动器兼容**：使用与 p4x-sdboot 相同的分区偏移（`nvs@0xA000`、`ota_0@0x240000`），只占用 `ota_0`，不改写 NVS 和其他系统的数据分区。
- **HTTP API**：网页 IDE 的全部能力都通过 REST API 提供，附带命令行工具 `tools/p4x.py`，可接入脚本或 CI。

## 屏幕与使用流程

1. 上电或复位后，p4x-sdboot 进入 **P4X 多系统启动器**。
2. 在 SD 固件库中选择 **P4X AppHub**，点“安装并启动”（首次需要安装）。
3. AppHub 启动后，屏幕显示：
   - 设备地址（如 `http://192.168.31.196/`）
   - 以太网 / SD 卡状态
   - SD 卡上已有的应用卡片（点按运行）
4. 电脑浏览器打开屏幕上的地址即可进入网页 IDE。
5. 运行中的应用占满屏幕；点左下角 **返回** 按钮回到应用列表。若应用注册了 `key.on(key.HOME, ...)`，该按钮会先把 HOME 事件交给应用处理。
6. 点“重启”按钮或复位设备，会回到多系统启动菜单。

## 安装到设备

前提：设备已刷入 p4x-sdboot 的引导程序（`0x2000`）和分区表（`0x9000`），并能进入多系统菜单。

### 方式 A：通过 SD 固件库安装（推荐）

1. 把本仓库构建出的应用镜像 `p4x_apphub.bin` 复制到 SD 卡的 `/sdcard/firmware/` 目录（例如改名为 `p4x-apphub-1.0.0.bin`）。
2. 把 SD 卡插回设备并重启，在启动器里打开 **SD 固件库**，点 **重新扫描**。
3. 找到 `P4X AppHub`（版本 1.0.0），点 **安装并启动**。启动器会自动备份当前活动系统，再把 AppHub 写入 `ota_0` 并启动。

> 应用镜像大小约 3–4 MB，不超过活动槽 `0x9F0000`（10,420,224 字节）的限制。

### 方式 B：esptool 直接写入活动槽

设备处于下载模式（长按电源键）并连接电脑后：

```powershell
python -m esptool --chip esp32p4 --port COM4 --baud 921600 ^
  --before default_reset --after hard_reset write_flash ^
  --flash_mode dio --flash_freq 80m --flash_size 16MB ^
  0x240000 p4x_apphub.bin
```

只写 `ota_0`，不会影响引导程序、启动器（`factory`）和 NVS。

## 构建

环境：**ESP-IDF 5.5.4**，目标 `esp32p4`。首次构建会通过组件管理器下载 LVGL 9.5.0 与 `espressif/esp_lvgl_port` 2.8.0。

```powershell
cd p4x-apphub
idf.py -B build -D IDF_TARGET=esp32p4 build
```

构建产物：

- `build/p4x_apphub.bin` —— 应用镜像（用于 SD 固件库或写入 `0x240000`），约 3.6 MB

> 构建结束时会看到 `Warning: 1/2 app partitions are too small for binary p4x_apphub.bin`：
> 这是因为 p4x-sdboot 布局里的 `factory` 分区只有 1 MB（启动器自用），而 AppHub 约 3.6 MB。
> 本固件设计为安装到 `ota_0`（10,420,224 字节）运行，不影响安装与启动。

Lua 5.4.7 源码已内置于 `components/lua/lua-5.4.7/`；中文字体（Noto Sans SC 16/18/24 px，常用 3000 字）已生成为 `main/fonts/p4x_font_cn_*.c`。
仓库是源码仓库，不包含预编译固件：按上面步骤构建得到 `build/p4x_apphub.bin`（参考构建：3,757,840 字节，SHA-256 `93363ca9…81060e`），或从 GitHub Actions 工作流 `build-p4x-apphub.yml` 的构建产物 `p4x-apphub-firmware` 下载。

## 快速开始

### 1. 写第一个应用（网页 DevRun）

1. 浏览器打开设备地址，切到 **代码 DevRun**。
2. 在“插入模板”里选一个模板（例如“Hello 世界”），或直接写代码。
3. 点 **保存并运行**，设备立即运行这段代码；**概览 → 屏幕预览** 可以看到实时画面，右侧“实时日志”显示 `print` 输出。

### 2. 把应用保存为独立 App

- 在 **应用** 页填写应用 ID（如 `myclock`）和显示名称，点 **新建应用**；设备会创建 `/sdcard/apps/myclock/app.info` 与 `main.lua` 并自动打开编辑器。修改后点保存即可。
- 或者在 **应用** 页点 **上传 ZIP 安装应用**：压缩包里包含 `app.info` 与入口脚本（支持 `my_app/package/app.info` 或直接放在 zip 根目录）。
- 也可以使用命令行工具把本地目录部署到设备：

```powershell
python tools/p4x.py --host 192.168.31.196 deploy apps/hello --run
```

### 3. 示例应用

`apps/` 目录提供 5 个可直接部署的示例（每个都是 `apps/<id>/package/` 结构）：

| 应用 | 说明 |
|---|---|
| `hello` | 中文文字 + 每秒计数 |
| `clock` | 数字时钟与日期（NTP 自动对时，中国时区） |
| `sysinfo` | 网络、SD 卡、内存与运行时间 |
| `touch` | 按钮点击计数、进度条与滑块事件 |
| `httpdemo` | `http.get` 同步网络请求演示 |

## 命令行工具 `tools/p4x.py`

只依赖 Python 3 标准库，通过 HTTP 与设备通信：

```powershell
$env:P4X_HOST = "192.168.31.196"

python tools/p4x.py info                       # 设备信息
python tools/p4x.py apps                       # 应用列表
python tools/p4x.py launch hello               # 运行应用
python tools/p4x.py stop                       # 停止当前应用
python tools/p4x.py deploy apps/hello --run    # 部署本地应用目录并运行
python tools/p4x.py install-zip myapp.zip --overwrite --run
python tools/p4x.py run my_script.lua          # 写入 DevRun 并运行
python tools/p4x.py logs -f                    # 跟随日志
python tools/p4x.py ls /sd/apps                # 列目录
python tools/p4x.py put local.txt /sd/upload/local.txt
python tools/p4x.py get /sd/apps/hello/main.lua main.lua
python tools/p4x.py screen screen.bmp          # 保存屏幕截图 (BMP)
python tools/p4x.py reboot                     # 重启回多系统菜单
```

## 应用目录与格式

```text
/sdcard/apps/
  hello/
    app.info        # 必需：key = value 元信息
    main.lua        # 必需：入口脚本（由 entry 指定）
    main.png        # 可选：图标（网页与启动器显示）
    assets/...      # 可选：图片、数据等资源
  devrun/
    main.lua        # 网页 DevRun 的代码缓冲区
```

`app.info` 字段（与 holocubic 兼容）：

| 字段 | 说明 | 示例 |
|---|---|---|
| `name` | 显示名称（`name_zh_cn` 作为中文别名） | `name = Clock` |
| `entry` | 入口脚本，默认 `main.lua` | `entry = main.lua` |
| `icon` | 图标文件名，默认 `main.png` | `icon = main.png` |
| `version` | 版本号 | `version = 1.0.0` |
| `description` | 简短描述 | `description = Digital clock` |
| `kind` | `app` / `service`（保留字段） | `kind = app` |
| `category` | 分类：`game` / `weather` / `clock` / `media` / `tool` | `category = clock` |

## Lua 应用接口

完整的 API 参考见 [docs/APP_DEV.md](docs/APP_DEV.md)。最小示例：

```lua
local root = lv_scr_act()
lv_obj_clean(root)
lv_obj_set_style_bg_color(root, 0x0F1218, 0)
lv_obj_set_style_bg_opa(root, 255, 0)

local label = lv_label_create(root)
lv_label_set_text(label, "你好，P4X AppHub！")
lv_obj_set_style_text_color(label, 0xFFFFFF, 0)
lv_obj_set_style_text_font(label, LV_FONT_P4X_24, 0)
lv_obj_align(label, LV_ALIGN_CENTER, 0, 0)

local t = tmr.create()
t:alarm(1000, tmr.ALARM_AUTO, function()
  print("ip:", sys.getip(), "uptime:", math.floor(sys.millis() / 1000))
end)
```

可用模块概览：

| 模块 | 作用 |
|---|---|
| `lv_*` / `LV_*` | LVGL 9.5 界面绑定：对象、按钮、标签、图片、进度条、圆弧、滑块、样式、事件 |
| `app` | `exit()` `exiting()` `list()` `current()` `launch(id)` `rescan()` `route_base()` |
| `tmr` | `create()` → `alarm(ms, mode, fn)` / `stop()` / `unregister()`，`delay(ms)` |
| `key` | `on(code, fn)` / `off()`；`key.HOME`（左下角返回按钮） |
| `file` | `listdir` `stat` `exists` `getcontents` `putcontents` `open` `mkdir` `remove` `rmdir` `rename` `fsinfo` |
| `sys` | `version` `getip` `info` `time` `localtime` `millis` `delay` `setbrightness` `heap` `sdcard` `reboot` |
| `http` | `get` / `post` / `put` / `delete` / `request`（同步返回 `code, body, headers`；带回调则异步） |
| `sjson` | `encode(table)` / `decode(text)` |
| `wifi` | `wifi.sta.getip()` → `ip, netmask, gw`（有线以太网兼容层） |
| `log` | `info` / `warn` / `error`（写入网页日志） |
| `print` | 输出到设备日志与网页实时日志 |

## HTTP API

网页 IDE 使用的 REST API 全部开放，详见 [docs/WEB_API.md](docs/WEB_API.md)。例如：

```bash
curl http://192.168.31.196/api/system/info
curl http://192.168.31.196/api/apps
curl -X POST "http://192.168.31.196/api/apps/launch?id=hello"
curl -X POST --data-binary @main.lua "http://192.168.31.196/api/code/run"
```

同时提供与 holocubic 风格一致的兼容路径：`/api/system/fs/*`（`list`/`stat`/`file`/`upload`/`mkdir`/`rename`/`remove`/`rmdir`）与 `/devtools/api/*`。

## 与 holocubic-apps 的兼容性说明

- 应用目录、`app.info` 字段、`/sd/...` 路径别名、`file.listdir` 返回 `{name, size, is_dir}`、`tmr`/`key`/`app` 基本语义保持一致。
- CoreP4X 没有物理方向键，只有触摸屏：`key.HOME` 对应屏幕左下角的 **返回** 按钮；若应用未注册 HOME 处理函数，点按后直接退出应用。
- 网络只有**有线以太网**（CoreP4X 底座 RJ45，IP101 PHY），未启用 ESP32-C6 Wi-Fi；`wifi.sta.getip()` 返回以太网地址。
- 不提供：Lua `httpd.*` 动态路由、Host ABI `.so` 扩展、商店/云端服务、`imu`/`i2s`/`ble` 等外设模块；应用侧网络请求请使用 `http` 模块或固件自带的 HTTP API。
- 固件自身的网页 IDE 与接口直接由 C 实现，不依赖 Lua 服务进程，因此启动更快、更稳定。

## 目录结构

```text
p4x-apphub/
  CMakeLists.txt / sdkconfig.defaults / partitions.csv
  main/                 固件源码（UI、网络、HTTP API、Lua 运行时与绑定、ZIP、字体）
  components/
    m5_bsp_corep4x/     CoreP4X 板级支持（来自 p4x-sdboot，MIT）
    lua/                Lua 5.4.7 源码（MIT）
  web/                  嵌入式网页 IDE（index.html / app.js / style.css）
  apps/                 示例 Lua 应用
  tools/p4x.py          命令行部署工具
  docs/                 APP_DEV.md / WEB_API.md
```

仓库根目录的 `.github/workflows/build-p4x-apphub.yml` 会在推送时自动构建本模块并上传 `p4x-apphub-firmware` 产物。

## 注意事项与限制

- **仅限可信局域网**：HTTP 服务（80 端口）没有登录鉴权，同一局域网内的设备都可以读写 SD 卡文件、运行应用；不要在不可信网络上开放。
- SD 卡必须是 **FAT32/FAT** 文件系统，固件不会自动格式化。
- 分区布局沿用 p4x-sdboot：只写 `ota_0`，不触碰 `nvs`、`shot`、`storage` 及 UIFlow 数据分区。
- 应用运行在单独的 FreeRTOS 任务中，单个应用卡死或出错不会影响固件网页服务；Lua 指令计数钩子会在收到停止/切换请求时打断死循环。
- 通过 HTTP 上传的单个文本文件上限 2 MB（`/api/apps/file`）、代码 512 KB（DevRun）；文件上传（`/api/fs/upload`、`/api/apps/upload`）走流式写入，上限取决于 SD 卡空间。
- 设备重启（网页“重启”或复位）都会回到多系统启动菜单，这是 p4x-sdboot 引导程序的一次性启动设计。

## 验证状态

已完成（在本仓库构建环境中）：

- **固件构建**：ESP-IDF 5.5.4（`esp32p4`）编译通过，生成 `p4x_apphub.bin`（3,757,840 字节，SHA-256 `93363ca9203f58d1c2f238dd942d4475451bcb0b939d43d7b24ec56fd681060e`）。
- **镜像校验**：按 p4x-sdboot `fwlib` 的规则逐项检查通过 —— ESP 镜像魔数、芯片 ID `ESP32P4`、`hash_appended=1`、应用描述 `p4x_apphub / 1.0.0`、末尾 SHA-256 与内容一致、大小小于 `ota_0` 槽容量。
- **网页 IDE**：用模拟设备服务在 Chromium 中实测通过 —— 概览（地址、屏幕预览）、应用列表与运行、DevRun 保存并运行、文件浏览与在线编辑，控制台无 JS 错误。
- **命令行工具**：`tools/p4x.py` 的 `info / apps / deploy / logs / ls / screen` 对模拟服务测试通过。
- **示例应用与 DevRun 模板**：在 Lua 5.4 运行时中用模拟的 `lv_*` / `tmr` / `sys` / `http` 环境做语法与启动、定时器、事件回调冒烟测试，全部通过。

尚未在真实 CoreP4X 硬件上验证（本构建环境没有连接设备）：显示/触摸、IP101 以太网、SD 卡挂载、网页 IDE 真机访问等需要在设备上按本文档流程实测。以太网引脚与 PHY 配置沿用 V-Cube 已验证参数，显示/触摸/SD 沿用 p4x-sdboot 已验证代码，风险较低。

## 许可与致谢

本项目原创代码使用 [MIT License](LICENSE)。

- 板级支持 `components/m5_bsp_corep4x` 来自 [p4x-sdboot](https://github.com/zjh1987/p4x-sdboot) / [V-Cube firmware](https://github.com/VergiliousWong/vcube-firmware) / M5Stack UserDemo（MIT），以太网 RMII 引脚配置参考 V-Cube（MIT）。
- [Lua 5.4.7](https://www.lua.org/license.html)（MIT）。
- [LVGL 9.5](https://lvgl.io/)（MIT）、`espressif/esp_lvgl_port`、`espressif/esp_lcd_touch`（Apache-2.0）。
- 中文字体由 Noto Sans SC（SIL Open Font License 1.1）通过 `lv_font_conv` 生成；常用汉字表参考 holocubic-apps。

本项目不是 M5Stack 或 Espressif 的官方产品。
