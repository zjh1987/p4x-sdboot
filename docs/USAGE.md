# 使用说明

## 1. 启动菜单

上电或复位后，设备首先进入 **P4X 多系统启动器**。它不会自动重新进入上一次的系统。

主界面显示：

- 当前安装在活动槽 `ota_0` 的系统名、版本和大小；
- SD 卡是否已挂载、容量和固件数量；
- **启动当前系统**、**打开固件库**、**备份当前系统**。

![主界面](images/boot-menu-home.png)

SD 固件库页面：

- 列出 `/sdcard/firmware/` 下的应用 `.bin`；
- 每个有效固件显示系统名、版本、文件名、大小和“安装并启动”按钮；
- 当前活动槽中的同一镜像会标记为“当前活动”；
- 无效镜像显示“不可用”和原因；
- 提供 **返回** 和 **重新扫描**。

![SD 固件库](images/boot-menu-library.png)

## 2. 放置固件文件

只扫描 SD 卡上的 `/sdcard/firmware/*.bin`。其他扩展名不会出现在固件库。

### 2.1 对应用镜像的要求

- 必须是为 **ESP32-P4** 构建的标准 ESP-IDF 应用镜像。
- 镜像必须带 ESP-IDF 末尾附加的 SHA-256（`hash_appended`，IDF 默认开启）。
- 大小不得超过 `0x9F0000`（10,420,224 字节）。
- 应用内部应有有效的 `esp_app_desc_t`；菜单显示的项目名和版本来自该结构。
- 不要使用合并的整片镜像、bootloader、分区表、`.elf` 或测试用的裸数据。
- 文件名建议只使用 ASCII 字母、数字、下划线、点和连字符。

### 2.2 最快的方法：电脑读卡器

把 SD 卡插入电脑，复制 `.bin` 到卡上的 `firmware` 文件夹，弹出卡并插回设备。重启或点“重新扫描”。

卡必须是 FAT 文件系统；本项目不会自动格式化 SD 卡。当前 FAT 配置未启用 exFAT。

### 2.3 已有 VCube 时的 U 盘模式

先在启动器里进入 VCube，再从 VCube 的 U 盘模式把 SD 卡暴露给电脑，复制文件到 `firmware` 文件夹后安全弹出。具体入口和所需 USB-C 接口以 VCube 的界面说明为准。

### 2.4 串口上传脚本（小文件 / 应急）

`tools/upload_firmware_to_sd.py` 利用 VCube 已有的 `sdput`/`sdappend` 控制台命令上传并校验文件：

```powershell
python tools\upload_firmware_to_sd.py COM4 .\my-app.bin /sdcard/firmware/my-app.bin
```

前提：

- 当前运行的是 VCube，并且已经进入桌面；
- SD 卡已经挂载；
- 串口为 115200，脚本所在 Python 环境已安装 `pyserial`（ESP-IDF 的 Python 环境自带）。

脚本会核对设备端文件大小和 CRC32。它使用逐块确认协议，速度约 5 KB/s；几 MB 以上的文件建议使用读卡器或 U 盘模式。

### 2.5 启动器控制台的 raw 上传（较快）

设备停在启动器时，可以连接 115200 的 USB-Serial-JTAG 控制台，使用维护命令
`upload <path> <size>`。主机脚本会发送 2048 字节的 block，收到一个 `K` 后再发下一块，
最后核对设备端 CRC32：

```powershell
python tools\upload_bootmgr.py COM4 .\my-app.bin /sdcard/firmware/my-app.bin
```

需要 `pyserial`。上传完成后执行 `rescan`。该协议不经过控制台的文本行解析，实测约
320 KiB/s；控制台会暂时关闭 ESP_LOG 输出。它只用于启动器处于菜单/空闲状态时，不能在
安装擦写进行中执行。

## 3. 安装和切换

在固件库中点击某个有效固件的 **安装并启动**：

1. 读取并检查文件头、芯片 ID、应用描述和大小；
2. 对镜像内容计算 SHA-256，并与镜像末尾的校验值比较；
3. 如果当前活动系统在 SD 库中还没有相同镜像，自动备份；
4. 擦除并写入 `ota_0`；
5. 使用 ESP-IDF 镜像校验再次检查；
6. 成功后写入一次性启动请求并重启进入新系统。

如果第 2 步失败，会在任何擦除之前终止。若写入后的校验失败，启动器会尝试用刚备份的旧镜像恢复。

**安装较大固件时约需一分钟**，屏幕会显示进度。期间不要断电，也不要以串口暂时没有新日志判断卡死。

在任意系统中按复位键、看门狗复位或重新上电后，都会回到启动器。

## 4. 自动备份

自动备份位于：

```text
/sdcard/firmware/backup-<project>-<version>-<sha256前8位>.bin
```

- 备份包含活动槽中实际有效的应用镜像。
- 如果 SD 库中已有相同完整 SHA-256 的镜像（即使文件名不同），不会重复生成备份。
- 主界面的 **备份当前系统** 可以手动触发同样的备份。
- 固件库页面会同时显示原镜像和备份；它们按内嵌版本显示，文件名用于区分。

## 5. 串口恢复控制台

启动器运行时，USB-C Data 口是 115200 8N1 的 USB-Serial-JTAG 串口（DTR/RTS 关闭）。输入 `help` 查看命令：

| 命令 | 作用 |
|---|---|
| `status` | 启动器、SD、活动槽和当前镜像 SHA-256 |
| `list` | 列出固件；**编号从 0 开始** |
| `rescan` | 重新挂载 SD 并刷新列表 |
| `install <编号>` | 校验、备份、安装并启动目标固件 |
| `backup` | 备份当前活动系统到 SD |
| `boot` | 一次性启动当前活动系统 |
| `reboot` | 清除启动请求并重启回启动器 |
| `tap <x> <y>` | 调试：注入一次逻辑屏幕触摸（480×480） |
| `shot` | 调试：输出当前屏幕的原始 RGB565 画面（stride 960） |
| `upload <路径> <字节数>` | 维护：raw 分块上传文件到 SD（需要主机端 `tools/upload_bootmgr.py`） |

`install` 是异步任务。命令会立即返回，`status` 可能显示 `job : busy`；应以屏幕进度、`P4X-FWLIB: installed ...` 和随后的应用启动日志为准。失败时屏幕会显示错误对话框，点“确认”后再重试。

## 6. 故障排查

### SD 卡未挂载

- 确认卡已插入，是 FAT/FAT32 文件系统，接触良好；
- 在固件库页点 **重新扫描** 或执行 `rescan`；
- 启动器不会格式化卡。如果卡是空的，请先在电脑上格式化为 FAT32。

### 固件出现在列表里，但显示“不可用”

根据提示检查：文件太小、不是 ESP 应用镜像、不是 ESP32-P4 镜像、缺少末尾 SHA-256、大小超过活动槽、应用描述无效。替换文件后重新扫描。

### 点击安装后停在错误对话框

常见原因：文件在传输后损坏、SD 卡被拔出、当前系统备份无法写入。屏幕会显示具体错误；确认后可以重新上传或换一个镜像。

### 选择安装后很久没有完成

10 MB 级固件的擦除和写入约需一分钟；只有出现明确的失败日志或错误对话框才表示失败。不要中途断电。

### 设备还能进启动器，但当前系统不能启动

在固件库中重新安装备份的系统镜像。最坏情况下可以用 esptool 重刷引导、分区表和启动器，再用 SD 安装系统。

### 写入时出现 “MD5 of file does not match data in flash”

如果擦除没有生效，先检查 Flash 状态寄存器（XMC 16 MB 芯片曾出现块保护位为 `0x1c` 的情况）：

```powershell
python -m esptool --chip esp32p4 --port COM4 --before no_reset --after no_reset read_flash_status --bytes 1
```

如果低字节为 `0x1c`，可以清除块保护（非易失写 SR1）：

```powershell
python -m esptool --chip esp32p4 --port COM4 --before no_reset --after no_reset write_flash_status --bytes 1 --non-volatile 0x00
```

然后再次读取状态确认低字节为 `0x00`。这是针对已确认块保护问题的恢复步骤；不要用全片擦除代替。

### 想完全恢复成单系统 VCube

需要自己的、迁移前的完整 Flash 备份：

```powershell
python -m esptool --chip esp32p4 --port COM4 --baud 921600 --before default_reset --after no_reset write_flash --flash_mode dio --flash_freq 80m --flash_size 16MB 0x0 <backup-full.bin>
```

该操作会覆盖当前分区布局和 NVS。本仓库不附带任何人的完整 Flash 备份或 NVS 数据。

## 7. 官方系统兼容性

当前布局和启动器已经验证官方 **UIFlow2.0 CoreP4X v2.5.6-hotfix** 与
**CoreP4X User Demo v1.0.0**。它们需要额外的数据分区/辅助分区表，
详见 [docs/OFFICIAL_SYSTEMS.md](OFFICIAL_SYSTEMS.md)。

## 8. 兼容性说明

- 一个活动槽，一次一个完整系统。
- 分区布局为 `factory` 1 MB + `ota_0` 0x9F0000，并保留 `nvs`、`phy_init`、`shot`、`storage`；可选的 `sys`、`uiflow_nvs`、`vfs` 供 UIFlow 使用。不同分区需求的应用可能无法工作。
- 主表 `nvs@0xA000` 由启动器、VCube 和 User Demo 共用；UIFlow 从 `0x8000` 的辅助表使用独立 `uiflow_nvs@0x1C0000`。
- User Demo 官方整包的 3 MB `storage` 网页资源没有安装；当前 `storage` 是 VCube 的 384 KB 分区。
- 没有 ESP32-C6 Wi-Fi 扩展时，UIFlow 可以启动，但 Wi-Fi/MQTT 不可用。
- 不自动格式化卡，不使用 exFAT。
- 启动器界面没有文件删除/上传按钮；控制台有 `upload` raw 上传命令，可通过电脑读卡器或控制台管理 SD 卡。
- 触摸输入使用与 VCube 相同的 CST3530 驱动；如果触摸不可用，仍可使用串口控制台。
