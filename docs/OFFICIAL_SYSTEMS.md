# 官方 CoreP4X 系统：UIFlow2.0 与 CoreP4X User Demo

启动器的 SD 固件库可以保存 M5Stack 在
[M5Burner CoreP4X 页面](https://burner.m5stack.com/device/core-p4x) 发布的官方系统。
本仓库不包含任何官方固件二进制；请从 M5Stack 的官方渠道获取并遵守其许可。

## 已测试版本

M5Burner 的 CoreP4X 页面开启 **仅看官方** 后有两个发布者均为 `m5stack` 的固件：

| M5Burner 名称 | 页面版本 | 应用镜像内嵌名称/版本 | 应用镜像大小 | 应用镜像 SHA-256 |
|---|---|---|---:|---|
| CoreP4X User Demo | v1.0.0 | `m5corep4x_user_demo` / `2bd4c44` | 8,839,248 B | `9640d4c8c931137113a3382ad0e10d5301d807df90468b50bb337c883902a07c` |
| UIFlow2.0 CoreP4X | v2.5.6-hotfix | `micropython` / `V2.5.6` | 7,515,968 B | `5c048c9b8e4b74cf893c4a15edaad122f680fe403e79d25c7da9c1e358aa1716` |

启动器界面的系统名和版本来自 ESP-IDF `esp_app_desc_t`，所以会显示
`m5corep4x_user_demo 2bd4c44` 和 `micropython V2.5.6`，与 M5Burner 卡片上的营销名称/版本不完全相同。

## 为什么要调整分区

原始的多系统分区只有 `factory`、`ota_0`、`nvs`、`shot`、`storage`，而官方 UIFlow 还依赖：

- 名为 `sys` 的 littlefs 分区（挂载为 `/system`，里面是字体、图标、音频等系统资源）；
- 名为 `vfs` 的 littlefs 分区（挂载为 `/flash`，里面是 `boot.py`、`apps`、`res` 等用户文件）；
- 一个能解析到这些分区的分区表。UIFlow 的 MicroPython 构建从固定地址 `0x8000`
  读取分区表，而本启动器使用 `0x9000`。

为了保留 VCube 原有的 `nvs`（`0xA000`）、`shot`（`0xE20000`）和 `storage`（`0xFA0000`），
当前布局 `p4x-sdboot/partitions.csv` 把启动器 `factory` 缩为 1 MB、活动槽 `ota_0` 缩为
`0x9F0000`，腾出的空间用于 UIFlow：

| 名称 | 地址 | 大小 | 内容 |
|---|---:|---:|---|
| `factory` | `0x40000` | `0x100000` | 启动器（当前约 950 KB） |
| `sys` | `0x140000` | `0x80000` | 官方 `sys` 文件重建到 512 KB 的 littlefs |
| `uiflow_nvs` | `0x1C0000` | `0x6000` | 官方 UIFlow NVS 的副本，独立于 VCube |
| `ota_0` | `0x240000` | `0x9F0000` | 当前活动系统 |
| `vfs` | `0xC30000` | `0x1F0000` | 官方 `vfs` 中全部文件重建到约 1.94 MB 的 littlefs |

主分区表仍在 `0x9000`，由启动器、VCube 和官方 User Demo 使用。另有一份
[`partitions_uiflow_aux.csv`](../p4x-sdboot/partitions_uiflow_aux.csv) 生成的分区表写在
`0x8000`，它的 `nvs` 标签指向 `0x1C0000` 的 UIFlow NVS，并列出 `sys`/`vfs`。
UIFlow 运行时会读写自己的 NVS，而不会修改 `0xA000` 的 VCube NVS。

> `sys` 和 `vfs` 的 subtype 数值是 `0x81`，与官方表的写法一致；但分区内容是 littlefs，
> 不是 FAT。UIFlow 按名称挂载时使用 littlefs 驱动。

## 从官方整包准备数据（不随仓库分发）

以下内容需要自己从 M5Burner 下载的官方整包提取或重建，仓库里没有这些二进制。

### 1. 应用镜像（放 SD 固件库）

官方下载的是从 `0x0` 开始排布的合并镜像。使用下面的方式提取应用槽部分，并用
`esptool image_info` 检查校验和；不要将整包复制到 SD 固件库。

```python
from pathlib import Path

# 官方整包文件名以实际下载为准
raw = Path("uiflow2.0-corep4x-v2.5.6-hotfix.raw").read_bytes()
Path("uiflow2.0-corep4x-v2.5.6-hotfix.bin").write_bytes(
    raw[0x10000:0x10000 + 7_515_968]
)

raw = Path("corep4x-user-demo-v1.0.0.raw").read_bytes()
Path("corep4x-user-demo-v1.0.0.bin").write_bytes(
    raw[0x20000:0x20000 + 8_839_248]
)
```

```powershell
python -m esptool --chip esp32p4 image_info uiflow2.0-corep4x-v2.5.6-hotfix.bin
python -m esptool --chip esp32p4 image_info corep4x-user-demo-v1.0.0.bin
```

两个提取结果应分别与上表的长度和 SHA-256 一致，且 `esptool` 显示
`Checksum ... (valid)` 和 `Validation Hash ... (valid)`。

也可以用仓库自带的脚本自动完成同样的提取（不需要 `esptool`，只读 Python 标准库 / 自动检查 ESP32-P4、SHA-256 和 `ota_0` 容量）：

```powershell
python tools\extract_app_image.py TiltBox-0.9.0.bin
# 默认输出 TiltBox-0.9.0-app.bin；再复制到 SD 卡 firmware 文件夹
python tools\extract_app_image.py TiltBox-0.9.0.bin -o TiltBox-0.9.0-app.bin
```

脚本会读取 `0x8000` / `0x9000` 的 ESP-IDF 分区表，找到第一个 app 分区（优先 `factory`），
裁出该应用镜像并验证镜像校验和与末尾 SHA-256。**它不会修改镜像或打包第三方数据分区**：
如果某个商店固件需要额外专用数据分区，或应用镜像超过 `0x9F0000`，脚本会报错/需要另行适配。
脚本也可以传入已经是应用镜像的 `.bin`（以 `0xE9` 开头）进行校验。

### 2. UIFlow `sys` / `vfs` / `uiflow_nvs`

官方 UIFlow 整包的布局为：`nvs@0x9000`、`phy_init@0xF000`、`factory@0x10000`、
`sys@0x820000`（1 MB）、`vfs@0x920000`（约 7 MB）。本项目的可用空间较小，所以：

- **sys**：官方是 256 个 4096 字节块、实际使用 45 块。把 `/system` 中所有目录和文件
  复制进一个新的 littlefs 镜像，配置 `block_size=4096`、`block_count=128`，输出
  `0x80000` 字节，写入 `sys@0x140000`。
- **vfs**：官方是 1759 块、实际使用 26 块。把 `/flash` 中所有 17 个文件复制进新的
  littlefs 镜像，配置 `block_size=4096`、`block_count=496`，输出 `0x1F0000` 字节，
  写入 `vfs@0xC30000`。
- **uiflow_nvs**：从官方整包 `0x9000` 取 `0x6000` 字节的官方 NVS 镜像，写入
  `0x1C0000`。

可以用 `littlefs-python` 在 PC 上完成 littlefs 文件迁移；`sys` 的 `subtype=0x81`、
`vfs` 的 `subtype=0x81` 设置见主表。不要直接截断官方 1 MB/7 MB 的镜像，因为
littlefs 超级块里记录了块数。

### 3. 两张分区表

用 ESP-IDF 自带的 `gen_esp32part.py`：

```powershell
python $env:IDF_PATH\components\partition_table\gen_esp32part.py --flash-size 16MB p4x-sdboot\partitions.csv main.bin
python $env:IDF_PATH\components\partition_table\gen_esp32part.py --flash-size 16MB p4x-sdboot\partitions_uiflow_aux.csv aux.bin
```

主表写 `0x9000`，辅助表写 `0x8000`。如果只使用启动器、VCube、P4X Lab 或 User Demo，
可以暂时不写 `sys`/`vfs`/`uiflow_nvs` 的内容；UIFlow 必须三者齐全。

## 手动下载和烧录官方系统

1. 用 Chrome/Edge 打开 M5Burner 的 CoreP4X 页面，打开 **仅看官方**。
2. 点开任一官方固件。在本项目验证时的中文公开页面上，详情弹窗只有 **烧录到设备**，
   没有单独的“下载到本地”按钮；网页通过带验证码的官方接口取回整包并交给 WebSerial。
3. 点“烧录到设备”后，连接 CoreP4X 的 **USB-C（Download / Debug / USB Device）** 口，
   在浏览器串口列表中选择设备，按页面提示烧录。C6 Wi-Fi 扩展不是烧录所必需的。

**重要：官方网页烧录的是整包，会覆盖本项目的自定义引导、分区表、启动器和活动槽。**
SD 卡上的固件库通常还在，但启动器会被覆盖，因而暂时无法从菜单选择系统。烧录前先做
整片备份；需要回到多系统时，重写项目对应的 16 MB 整片镜像后再进入启动器。

## 兼容性记录与限制

- UIFlow 能以官方应用镜像从 SD 安装并启动，挂载 `/system`（`sys`）和 `/flash`（`vfs`）。
  验证时没有 ESP32-C6 Wi-Fi/ESP-Hosted 扩展，UIFlow 会报 Wi-Fi 模块不可用；
  其 Wi-Fi/MQTT 功能不可用。UIFlow 使用独立 `uiflow_nvs`，不改写 VCube 的 NVS。
- CoreP4X User Demo 能以官方应用镜像从 SD 安装并启动；主界面任务、开机音频、SD 和
  以太网初始化日志均通过。**没有安装**其官方整包中额外 3 MB 的 `storage`（SPIFFS，
  内容为网页前端资源）。本布局的 `storage@0xFA0000` 只有 384 KB，保留给 VCube。
  若某个网页/素材功能依赖这 3 MB 资源，可能缺少文件；板载 LVGL 界面已验证可启动。
- 从 UIFlow 或 User Demo 复位后都能回到启动器；从 UIFlow 返回时，
  `main/bootmgr_console.c` 会先屏蔽、排空并清除 USB-Serial/JTAG 的残留中断状态，
  然后再安装控制台驱动。
- UIFlow 官方后续版本如果增加新的分区需求，或应用镜像超过 `ota_0` 的无压缩容量，
  需要重新调整布局。当前 `ota_0` 为 10,420,224 字节；验证过的 VCube 镜像为
  10,276,976 字节。
