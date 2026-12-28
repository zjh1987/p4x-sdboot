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
- USB-Serial-JTAG 恢复控制台，可在触摸不可用时查看状态、扫描、备份、安装和启动。
- 保留 VCube 的 `nvs`、`shot`、`storage`、`phy_init` 分区偏移，现有 VCube 设置和资源可以继续使用。
- 附带第二个轻量示例系统 **P4X Lab 1.0.0**，用于验证多系统切换。

## 重要：SD 卡是固件库，不是可执行存储器

普通的 ESP-IDF 固件不能直接从 SD 卡执行；SD 卡不是可映射的 XIP 存储器。像 VCube 这样的常规应用必须从 Flash（或按专用 ABI 构建的 PSRAM 应用）运行。因此本项目采用：

| 区域 | 位置 | 大小 | 作用 |
|---|---|---:|---|
| 自定义引导 | Flash `0x2000` | 约 22 KB | 一次性选择活动槽，平时进入启动器 |
| 启动器工厂区 `factory` | Flash `0x40000` | 2 MB | 菜单、SD 管理、安装/备份 |
| 活动应用槽 `ota_0` | Flash `0x240000` | `0xBE0000` = 12,451,840 B | 同一时刻运行一个完整系统 |
| 其他系统镜像 | SD `/sdcard/firmware/` | 随卡容量 | 固件库，切换时复制到活动槽 |
| `nvs`、`shot`、`storage` | 保持 VCube 原偏移 | 不变 | 共享数据和资源 |

**同一时刻只有一个 12 MB 级系统在运行。** SD 上可以放很多系统，切换 10 MB 级固件通常需要约一分钟，期间会擦写活动槽。这不是“多个大系统同时留在 Flash”，也不是“从 SD 直接执行普通固件”。这样做的优点是：现有 VCube 不需要改写为特殊 ABI，SD 容量不再受 16 MB Flash 限制。

其他限制：

- 这里的分区布局固定为上述 16 MB 布局。只使用标准 NVS 或 `shot`/`storage` 的应用更兼容；依赖其他专用分区、不同偏移或第二个 OTA 槽的固件可能无法运行。
- 所有系统共享同一个 NVS，应用应使用各自的 NVS namespace。
- SD 必须已经是 FAT 文件系统；启动管理器**不会自动格式化**，当前 FAT 配置未启用 exFAT。
- 启动器没有内置文件上传和删除按钮。新增/删除 `.bin` 请在电脑上操作 SD 卡，或用 V-Cube 的 U 盘模式。

## 仓库结构

```text
p4x-sdboot/              ESP-IDF 启动管理器工程
  bootloader_components/ 自定义第二阶段引导
  components/            CoreP4X 板级支持（IDF 5.5.4 适配）
  main/                  菜单、固件校验/安装、SD 挂载、控制台、字体
p4x-lab-demo/            第二个示例系统（显示/触摸/电池/运行时间）
patches/                 V-Cube 1.0.0 构建所需的修改补丁
tools/                   串口上传固件与画面采集辅助脚本
docs/USAGE.md            完整使用说明
docs/ARCHITECTURE.md     启动、分区与安装流程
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
```

构建产物：

- `p4x-sdboot/build/bootloader/bootloader.bin`
- `p4x-sdboot/build/partition_table/partition-table.bin`
- `p4x-sdboot/build/p4x_sdboot.bin`
- `p4x-lab-demo/build/p4x_lab_demo.bin`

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

## 添加与切换系统

1. 准备标准 ESP32-P4 应用 `.bin`（不是合并整包、bootloader、分区表或 `.elf`）。
2. 把它复制到 SD 卡的 `/sdcard/firmware/`，推荐使用电脑读卡器；也可以先启动 VCube 后用 U 盘模式，或参考 `tools/upload_firmware_to_sd.py`。
3. 回到启动器，打开 **SD 固件库**，点 **重新扫描**（启动时也会自动扫描）。
4. 点目标固件右侧的 **安装并启动**。启动器会校验镜像、自动备份当前活动系统，然后写入并重启进入新系统。
5. 在任意系统运行时按复位键/重新上电，就会回到启动器。

固件库要求：

- 必须是带 ESP-IDF 末尾 SHA-256 的 ESP32-P4 应用镜像（IDF 默认会附加）。
- 应用大小不超过 12,451,840 字节。
- 系统名和版本来自镜像内的 `esp_app_desc_t`，由工程的 `project(... VERSION ...)` 决定。
- 菜单显示为“不可用”的项不会被安装；可以先查看错误原因，再替换文件并重新扫描。

更完整的操作、串口命令、自动备份命名、故障排查和恢复步骤见 [docs/USAGE.md](docs/USAGE.md)。

## 验证状态

已在 M5Stack CoreP4X（ESP32-P4 rev v3.2、16 MB Flash、32 MB PSRAM、32 GB SD）上验证：

- 启动器界面、截图和注入触摸的菜单/安装按钮路径；
- 自定义引导的一次性切换和复位回菜单；
- 菜单安装 P4X Lab 并启动；
- 用控制台切换回 VCube，自动备份去重；
- 故意校验失败的固件被拒绝，未造成活动槽写入；
- VCube 的 NVS、显示、SD 和有线网络在迁移后保持可用。

详见 [docs/TESTING.md](docs/TESTING.md)。

## 许可与致谢

本项目原创代码使用 [MIT License](LICENSE)。板级支持的一部分来自 V-Cube 的公开源码，V-Cube 自身也是 MIT；M5Stack/Espressif 组件和其他第三方材料保留各自许可证。完整说明见 [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) 和 [LICENSES/](LICENSES/)。

感谢：

- [V-Cube firmware](https://github.com/VergiliousWong/vcube-firmware) 提供 CoreP4X 板级支持基础与 VCube 应用；
- [M5Stack CoreP4X UserDemo](https://github.com/m5stack/M5CoreP4X-UserDemo) 提供原始板级参考；
- [ESP-IDF](https://github.com/espressif/esp-idf)、[LVGL](https://github.com/lvgl/lvgl) 与 `esp_lvgl_port` 的开发者。

本项目不是 M5Stack 或 Espressif 的官方产品。
