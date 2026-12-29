# P4X SD Boot Manager

面向 **M5Stack CoreP4X（ESP32-P4，16 MB Flash / 32 MB PSRAM）** 的图形化多固件启动器。启动器常驻 Flash，SD 卡作为固件库；在 480×480 触摸屏上显示启动菜单，可校验、备份、安装和切换多个 ESP32-P4 应用。

![主界面](docs/images/boot-menu-home.png)

![SD 固件库](docs/images/boot-menu-library.png)

## 特性

- 480×480 LVGL 图形启动菜单，支持触摸操作。
- 从 `/sdcard/firmware/*.bin` 读取标准 ESP-IDF 应用镜像。
- 显示镜像内嵌的项目名、版本、大小，并识别损坏或不可用的镜像。
- 安装前检查 ESP 应用镜像的芯片、应用描述、容量和末尾 SHA-256；安装后再次校验。
- 当前系统自动备份到 SD；相同内容不会重复备份；写入后的校验失败时尝试恢复旧系统。
- 自定义第二阶段引导：仅根据一次性的 RTC/LP 请求启动活动槽，复位后自动回到启动菜单。
- USB-Serial-JTAG 恢复控制台，可在触摸不可用时查看状态、扫描、备份、安装和启动；支持从 UIFlow 返回时清理残留的 USB 中断状态。
- 保留 VCube 的 `nvs`、`shot`、`storage`、`phy_init` 分区偏移，现有 VCube 设置和资源可以继续使用。
- 分区布局兼容官方 **UIFlow2.0 CoreP4X**（需要 `sys`/`vfs` 和独立 NVS）和 **CoreP4X User Demo**；这两个官方系统可作为 SD 固件库选项安装、启动和切换。
- 附带第二个轻量示例系统 **P4X Lab 1.0.0**，用于验证多系统切换。
- 附带 **P4X AppHub 1.0.0** 固件模块：SD 卡 Lua 应用平台 + 网页 IDE，设备通过有线以太网获取 IP 后，可在电脑浏览器里开发、上传、运行和调试应用（见下文“P4X AppHub 固件模块”）。

## 重要：SD 卡是固件库，不是可执行存储器

普通的 ESP-IDF 固件不能直接从 SD 卡执行；SD 卡不是可映射的 XIP 存储器。像 VCube 这样的常规应用必须从 Flash（或按专用 ABI 构建的 PSRAM 应用）运行。因此本项目采用：

| 区域 | 位置 | 大小 | 作用 |
|---|---|---:|---|
| 自定义引导 | Flash `0x2000` | 约 22 KB | 一次性选择活动槽，平时进入启动器 |
| 启动器工厂区 `factory` | Flash `0x40000` | `0x100000` = 1 MB | 菜单、SD 管理、安装/备份 |
| UIFlow `sys` | Flash `0x140000` | `0x80000` = 512 KB | 官方 UIFlow 系统资源（littlefs） |
| UIFlow 独立 NVS | Flash `0x1C0000` | `0x6000` = 24 KB | `uiflow_nvs`，与 VCube NVS 隔离 |
| 活动应用槽 `ota_0` | Flash `0x240000` | `0x9F0000` = 10,420,224 B | 同一时刻运行一个完整系统 |
| UIFlow `vfs` | Flash `0xC30000` | `0x1F0000` = 2,031,616 B | 官方 UIFlow 用户文件（littlefs） |
| 其他系统镜像 | SD `/sdcard/firmware/` | 随卡容量 | 固件库，切换时复制到活动槽 |
| `nvs`、`shot`、`storage` | 保持 VCube 原偏移 | 不变 | 共享数据和资源 |

**同一时刻只有一个系统在运行。** SD 上可以放很多系统，切换 10 MB 级固件通常需要约一分钟，期间会擦写活动槽。这不是“多个大系统同时留在 Flash”，也不是“从 SD 直接执行普通固件”。这样做的优点是：现有 VCube 不需要改写为特殊 ABI，SD 容量不再受 16 MB Flash 限制。

其他限制：

- 这里的分区布局固定为上述 16 MB 布局。只使用标准 NVS 或 `shot`/`storage` 的应用更兼容；依赖其他专用分区、不同偏移或第二个 OTA 槽的固件可能无法运行。
- 主分区表的 `nvs`（`0xA000`）由启动器、VCube 和 User Demo 共用；VCube 设置保留在这里。UIFlow 的 MicroPython 构建从 `0x8000` 读取辅助分区表，其 `nvs` 标签指向独立的 `uiflow_nvs`（`0x1C0000`）。
- User Demo 的官方整包还带一个 3 MB `storage` SPIFFS（网页前端资源）；本布局的 `storage@0xFA0000` 是 VCube 的 384 KB 分区，未被替换。User Demo 的板载 LVGL 界面可启动，但网页资源功能可能缺素材。
- SD 必须已经是 FAT 文件系统；启动管理器**不会自动格式化**，当前 FAT 配置未启用 exFAT。
- 启动器有控制台 `upload` 维护命令（`tools/upload_bootmgr.py`），但界面没有文件上传或删除按钮。新增/删除 `.bin` 也可以在电脑上操作 SD 卡，或用 V-Cube 的 U 盘模式。

## 仓库结构

```text
p4x-sdboot/              ESP-IDF 启动管理器工程
  bootloader_components/ 自定义第二阶段引导
  components/            CoreP4X 板级支持（IDF 5.5.4 适配）
  main/                  菜单、固件校验/安装、SD 挂载、控制台、字体
p4x-lab-demo/            第二个示例系统（显示/触摸/电池/运行时间）
p4x-apphub/              P4X AppHub 固件模块（SD 卡 Lua 应用平台 + 网页 IDE）
  main/                  固件源码（LVGL 启动界面、以太网、HTTP API、Lua 运行时与绑定、字体）
  components/            CoreP4X 板级支持与 Lua 5.4.7 源码
  web/ apps/ tools/      嵌入式网页 IDE、示例 Lua 应用、命令行部署工具
  docs/                  APP_DEV.md（Lua API）、WEB_API.md（REST API）
patches/                 V-Cube 1.0.0 构建所需的修改补丁
tools/                   串口上传固件与画面采集辅助脚本
docs/USAGE.md            完整使用说明
docs/ARCHITECTURE.md     启动、分区与安装流程
docs/OFFICIAL_SYSTEMS.md 官方 UIFlow / User Demo 的兼容布局与数据准备
docs/TESTING.md          真机验证记录（已脱敏）
LICENSES/                第三方许可证文本
```

## 构建

环境：**ESP-IDF 5.5.4**，目标 `esp32p4`。首次构建会通过组件管理器下载 LVGL 9.5、`espressif/esp_lvgl_port` 2.8 和 `espressif/esp_lcd_touch` 1.2.1。

```powershell
cd p4x-sdboot
idf.py -B build -D IDF_TARGET=esp32p4 build

cd ..\p4x-lab-demo
idf.py -B build -D IDF_TARGET=esp32p4 build

cd ..\p4x-apphub
idf.py -B build -D IDF_TARGET=esp32p4 build
```

构建产物：

- `p4x-sdboot/build/bootloader/bootloader.bin`
- `p4x-sdboot/build/partition_table/partition-table.bin`
- `p4x-sdboot/build/p4x_sdboot.bin`
- `p4x-lab-demo/build/p4x_lab_demo.bin`
- `p4x-apphub/build/p4x_apphub.bin`

仓库是源码仓库，不包含预编译固件。首次安装需要把引导、分区表、启动器以及一个可启动的应用程序（例如 VCube）写入设备。

### 构建用于初始活动槽的 VCube

以下命令从仓库根目录开始，复现已验证的 VCube 1.0.0 组合：

```powershell
git clone https://github.com/VergiliousWong/vcube-firmware.git vcube-firmware
cd vcube-firmware
git apply ..\patches\vcube-1.0.0.patch
cd vcube
idf.py -B build -D IDF_TARGET=esp32p4 build
```

只取它生成的**应用** `build/vcube.bin` 写入 `ota_0`。不要把这个工程的 bootloader 或原始单系统分区表写到已迁移的设备上；下面使用本仓库的引导和分区表。

### 首次写入（16 MB Flash，示例端口 COM4）

以下写入命令从仓库根目录运行，在 ESP-IDF 5.5 终端中把路径换成自己的构建产物：

```powershell
python -m esptool --chip esp32p4 --port COM4 --baud 921600 `
  --before default_reset --after no_reset write_flash `
  --flash_mode dio --flash_freq 80m --flash_size 16MB `
  0x2000   p4x-sdboot\build\bootloader\bootloader.bin `
  0x9000   p4x-sdboot\build\partition_table\partition-table.bin `
  0x40000  p4x-sdboot\build\p4x_sdboot.bin `
  0x240000 vcube-firmware\vcube\build\vcube.bin
```

写完按一下设备的复位/电源键，屏幕应进入 **P4X 多系统启动器**。如果使用其他应用代替 VCube，也必须把它的应用 `.bin` 写到 `0x240000` 的 `ota_0`。

以上是只用启动器和普通应用时的最小写入。要让官方 UIFlow 也成为可选系统，还需要按
[docs/OFFICIAL_SYSTEMS.md](docs/OFFICIAL_SYSTEMS.md) 在 `0x8000` 写辅助分区表，并在
`sys@0x140000`、`uiflow_nvs@0x1C0000`、`vfs@0xC30000` 写入 UIFlow 数据。只使用启动器、
VCube、P4X Lab 或 User Demo 时，这三个数据分区可以暂时留空。

## 添加与切换系统

1. 准备标准 ESP32-P4 应用 `.bin`（不是合并整包、bootloader、分区表或 `.elf`）。
2. 把它复制到 SD 卡的 `/sdcard/firmware/`，推荐使用电脑读卡器；也可以先启动 VCube 后用 U 盘模式，或使用启动器控制台的 `upload` 命令配合 `tools/upload_bootmgr.py`（实测约 320 KiB/s）。在 VCube 中也可以用 `tools/upload_firmware_to_sd.py`（较慢，约 5 KB/s）。
3. 回到启动器，打开 **SD 固件库**，点 **重新扫描**（启动时也会自动扫描）。
4. 点目标固件右侧的 **安装并启动**。启动器会校验镜像、自动备份当前活动系统，然后写入并重启进入新系统。
5. 在任意系统运行时按复位键/重新上电，就会回到启动器。

固件库要求：

- 必须是带 ESP-IDF 末尾 SHA-256 的 ESP32-P4 应用镜像（IDF 默认会附加）。
- 应用大小不超过 `0x9F0000`（10,420,224 字节）。
- 系统名和版本来自镜像内的 `esp_app_desc_t`，由工程的 `project(... VERSION ...)` 决定。
- 菜单显示为“不可用”的项不会被安装；可以先查看错误原因，再替换文件并重新扫描。

更完整的操作、串口命令、自动备份命名、故障排查和恢复步骤见 [docs/USAGE.md](docs/USAGE.md)。官方系统的兼容布局、数据准备和 M5Burner 手动烧录说明见 [docs/OFFICIAL_SYSTEMS.md](docs/OFFICIAL_SYSTEMS.md)。

## P4X AppHub 固件模块

`p4x-apphub/` 是一个可直接从 SD 固件库安装的系统镜像（约 3.6 MB，使用与启动器相同的 `partitions.csv`，只占用 `ota_0`）。它把 CoreP4X 变成一个**基于 IP 的 Lua 应用平台**：

- 启动后屏幕显示设备地址 `http://<IP>/`、以太网/SD 状态和 `/sdcard/apps/` 中的应用卡片（点按运行）。
- 电脑浏览器打开该地址即可使用内置网页 IDE：概览与屏幕实时预览、应用管理、DevRun 在线编辑并运行、文件管理、实时日志。
- 应用格式与 holocubic 兼容（`/sdcard/apps/<app-id>/app.info` + `main.lua`），支持 `lv_*`（LVGL 9.5）、`app`/`tmr`/`key`/`file`/`sys`/`http`/`sjson` 等 Lua API；支持上传 ZIP 安装应用。
- 附带命令行工具 `p4x-apphub/tools/p4x.py`（`deploy` / `run` / `logs` / `screen` 等），仅依赖 Python 标准库。

使用步骤：

1. 按“构建”一节生成 `p4x-apphub/build/p4x_apphub.bin`（或从 GitHub Actions 工作流 `build-p4x-apphub.yml` 的产物 `p4x-apphub-firmware` 下载）。
2. 把它复制到 SD 卡 `/sdcard/firmware/`，在启动器的 **SD 固件库** 中点 **安装并启动**。
3. 用网线连接设备，按屏幕显示的地址在浏览器打开网页 IDE，或执行：

```powershell
python p4x-apphub\tools\p4x.py --host 192.168.31.196 deploy p4x-apphub\apps\hello --run
```

应用、API 与部署细节见 [p4x-apphub/README.md](p4x-apphub/README.md)、[p4x-apphub/docs/APP_DEV.md](p4x-apphub/docs/APP_DEV.md) 和 [p4x-apphub/docs/WEB_API.md](p4x-apphub/docs/WEB_API.md)。应用运行中触摸屏幕左下角“返回”可回到应用列表；设备复位会回到本启动器。

## 验证状态

已在 M5Stack CoreP4X（ESP32-P4 rev v3.2、16 MB Flash、32 MB PSRAM、32 GB SD）上验证：

- 启动器界面、截图和注入触摸的菜单/安装按钮路径；
- 自定义引导的一次性切换和复位回菜单；
- 菜单安装 P4X Lab 并启动；
- 用控制台切换回 VCube，自动备份去重；
- 故意校验失败的固件被拒绝，未造成活动槽写入；
- VCube 的 NVS、显示、SD 和有线网络在迁移后保持可用。
- 从 SD 固件库安装并启动官方 **UIFlow2.0 CoreP4X v2.5.6-hotfix**：`/system` 与 `/flash` 挂载，使用独立 NVS，复位能回到启动器；
- 从 SD 固件库安装并启动官方 **CoreP4X User Demo v1.0.0**：主界面、开机音频、SD 和以太网初始化日志正常；
- 从 UIFlow 复位时启动器清理 USB-Serial/JTAG 残留中断状态，避免控制台初始化触发中断看门狗。

**P4X AppHub 1.0.0 固件模块**（尚未在真机上验证）：

- ESP-IDF 5.5.4 编译通过，生成 `p4x_apphub.bin`（3,757,840 字节，SHA-256 `93363ca9203f58d1c2f238dd942d4475451bcb0b939d43d7b24ec56fd681060e`）；
- 按 `fwlib` 规则校验通过：ESP 镜像魔数、芯片 ID `ESP32P4`、`hash_appended=1`、应用描述 `p4x_apphub / 1.0.0`、末尾 SHA-256 一致、大小小于 `ota_0` 槽容量；
- 网页 IDE（Chromium）、命令行工具与全部示例应用/模板在模拟设备服务和 Lua 5.4 模拟环境中测试通过；
- 真机上的显示/触摸、IP101 以太网、SD 卡挂载与网页访问需要在设备上按 `p4x-apphub/README.md` 流程实测（以太网引脚与 PHY 配置沿用 V-Cube 已验证参数，显示/触摸/SD 沿用 p4x-sdboot 已验证代码）。

详见 [docs/TESTING.md](docs/TESTING.md) 与 [p4x-apphub/README.md](p4x-apphub/README.md)。

## 许可与致谢

本项目原创代码使用 [MIT License](LICENSE)。板级支持的一部分来自 V-Cube 的公开源码，V-Cube 自身也是 MIT；M5Stack/Espressif 组件和其他第三方材料保留各自许可证。完整说明见 [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) 和 [LICENSES/](LICENSES/)。

感谢：

- [V-Cube firmware](https://github.com/VergiliousWong/vcube-firmware) 提供 CoreP4X 板级支持基础、以太网配置与 VCube 应用；
- [M5Stack CoreP4X UserDemo](https://github.com/m5stack/M5CoreP4X-UserDemo) 提供原始板级参考；
- [ESP-IDF](https://github.com/espressif/esp-idf)、[LVGL](https://github.com/lvgl/lvgl) 与 `esp_lvgl_port` 的开发者；
- [Lua](https://www.lua.org/)（P4X AppHub 内置 Lua 5.4.7，MIT）与 [Noto Sans SC](https://fonts.google.com/noto/specimen/Noto+Sans+SC)（P4X AppHub 中文字体，SIL OFL 1.1）；
- [holocubic-apps](https://github.com/clocteck/holocubic-apps) 提供 Lua 应用格式与接口设计参考。

本项目不是 M5Stack 或 Espressif 的官方产品。
