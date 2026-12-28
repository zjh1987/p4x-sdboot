# 真机验证

测试平台：**M5Stack CoreP4X**，ESP32-P4 rev v3.2，16 MB Flash，32 MB PSRAM，32 GB microSD（FAT）。测试时使用 ESP-IDF 5.5.4、LVGL 9.5、esp_lvgl_port 2.8。

本页只记录通用测试结果；MAC、局域网 IP、本机路径和设备设置备份不发布到仓库。

## 已验证项目

| 测试 | 结果 |
|---|---|
| 自定义引导与分区表写入 | 写入后逐字节回读一致；设备进入启动管理器 |
| 启动菜单渲染 | 480×480 LVGL 界面和中文/英文文字正常渲染 |
| 触摸路径 | CST3530 驱动初始化成功；通过注入触摸事件完成按钮导航、进入固件库和安装操作 |
| 一次性启动请求 | 引导日志出现 `p4xboot: P4X one-shot request -> ota_0` |
| VCube 启动 | 日志出现 `V-Cube!  v1.0.0`，完整应用启动 |
| 菜单安装 P4X Lab | 日志出现 `installed p4x_lab_demo 1.0.0 (601312 bytes) into ota_0` 和 `P4X-LAB: P4X Lab started from ota_0` |
| 从系统复位 | 在 VCube 和 P4X Lab 中复位均回到启动管理器，不再次选择活动槽 |
| 反向切换 | 在控制台安装 VCube，日志出现 `installed vcube 1.0.0 (10276976 bytes) into ota_0`，随后正常启动 |
| 自动备份去重 | 安装另一个系统前保存旧系统；若镜像已在 SD 固件库中，不再创建重复的 `backup-*` 文件 |
| 完整哈希校验 | VCube 和 P4X Lab 备份在重读后具有与写入相同的 SHA-256 |
| 坏镜像拒绝 | 将应用镜像的末尾哈希替换后，安装前报 `SHA-256 does not match`；活动槽保持原系统 |
| SD 自动挂载 | 每次复位后在 40 MHz SPI 上重新识别并挂载 SD，不自动格式化 |
| VCube 兼容性 | 迁移后 VCube 的 NVS 设置、显示、触摸、SD 和有线以太网保持工作 |
| 官方 UIFlow 安装 | 从 SD 库安装 `micropython V2.5.6`（7,515,968 B）到 `ota_0`；随后可从 MicroPython REPL 访问 `/system` 和 `/flash` |
| UIFlow NVS 隔离 | UIFlow 启动前后读取 `0xA000` 的 VCube NVS 区域，SHA-256 相同；UIFlow 使用 `0x1C0000` 的独立分区 |
| 官方 User Demo 安装 | 从 SD 库安装 `m5corep4x_user_demo 2bd4c44`（8,839,248 B）；启动日志显示主界面、音频、SD、以太网初始化继续执行 |
| 官方系统切换 | `VCube → UIFlow → 启动器 → User Demo → 启动器 → VCube` 全程通过 SD 固件库的安装操作完成，库中 4 个有效镜像保留，自动备份去重 |
| UIFlow 返回启动器 | 从 UIFlow 复位后，启动器先屏蔽、排空并清除 USB-Serial/JTAG 的残留中断状态，再安装控制台驱动；未再出现中断看门狗复位 |
| raw SD 上传 | 启动器 `upload` 命令 + 2048 B block，UIFlow/User Demo 镜像的 CRC32 与主机一致；长文件测速约 320 KiB/s |

## 安装耗时（实测）

- P4X Lab 1.0.0（601,312 B）：约 4 秒完成安装与校验，然后重启。
- VCube 1.0.0（10,276,976 B）：约 60 秒完成备份、擦写、验证和重启。
- UIFlow2.0 CoreP4X v2.5.6-hotfix（7,515,968 B）：约 1 分钟量级完成安装并启动，具体受 SD/备份影响。
- CoreP4X User Demo v1.0.0（8,839,248 B）：约 1–1.5 分钟量级完成安装并启动。

耗时受 SD 卡、擦写范围和系统任务影响；屏幕有进度条，安装期间请勿断电。

## 典型日志片段

从启动器切换到 P4X Lab：

```text
P4X-FWLIB: library already has this image: backup-vcube-1.0.0-9dfdc60c.bin
P4X-FWLIB: installed p4x_lab_demo 1.0.0 (601312 bytes) into ota_0
P4X-UI: install ok; requesting one-shot boot
P4X-FWLIB: one-shot boot request: p4x_lab_demo 1.0.0
p4xboot: P4X one-shot request -> ota_0
P4X-LAB: P4X Lab started from ota_0
```

校验失败时拒绝安装：

```text
install started: index 1; the selected system will boot
P4X-FWLIB: pre-check invalid-sha-test.bin: SHA-256 does not match
P4X-UI: install failed: SHA-256 does not match
```

从 SD 库切换官方系统（已去除个人网络信息）：

```text
install started: index 2; the selected system will boot
P4X-FWLIB: library already has this image: backup-vcube-1.0.0-9dfdc60c.bin
P4X-FWLIB: installed micropython V2.5.6 (7515968 bytes) into ota_0
...
Startup with network type: WIFI
[Wi-Fi]: module unavailable: External WiFi Co-processor not detected, unable to use WiFi features.
```

```text
install started: index 1; the selected system will boot
P4X-FWLIB: installed m5corep4x_user_demo 2bd4c44 (8839248 bytes) into ota_0
...
m5_corep4_tool: Custom LVGL UI started; IMU chart task disabled
audio_playback: Audio playback completed successfully
esp_sd_tool: SD card initialized and mounted successfully
```

## 未覆盖范围

- 未对所有第三方 P4 应用、不同分区布局或 exFAT 卡进行兼容性测试。
- 未安装 User Demo 官方 3 MB `storage` 网页资源；只验证了板载 LVGL 界面和启动日志，未验证依赖该资源的网页功能。
- 本机没有 ESP32-C6 Wi-Fi 扩展，因此未测试 UIFlow 的 Wi-Fi/MQTT；也未逐项验证 UIFlow 的触控界面功能。
- 未验证比 UIFlow v2.5.6-hotfix、User Demo v1.0.0 更新的官方版本；新版本如果增加分区需求或应用超过 10,420,224 B，需要重新调整布局。
- 未测试签名固件/安全启动场景；启动器按本地工具使用镜像校验，不构成安全边界。
- 触摸功能通过注入事件和驱动初始化验证，未做不同手指、水渍、低温等物理面板测试。
- 长时间擦写寿命、固件级掉电注入（在擦写每个精确时刻断电）和恢复成功率未做量化；设计上启动器独立于活动槽。
