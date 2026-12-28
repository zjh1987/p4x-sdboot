# 架构与启动流程

## 分区布局

16 MB Flash 使用以下布局（`p4x-sdboot/partitions.csv`）：

| 名称 | 类型 | 地址 | 大小 | 说明 |
|---|---|---:|---:|---|
| `nvs` | data/nvs | `0xA000` | `0x35000` | 保留 VCube 设置；启动器/VCube/User Demo 使用主表 |
| `phy_init` | data/phy | `0x3F000` | `0x1000` | RF 校准数据 |
| `factory` | app/factory | `0x40000` | `0x100000` | P4X SD Boot Manager（当前镜像约 950 KB） |
| `sys` | data/0x81 | `0x140000` | `0x80000` | 可选：官方 UIFlow `sys` littlefs |
| `uiflow_nvs` | data/nvs | `0x1C0000` | `0x6000` | 可选：UIFlow 独立 NVS |
| `ota_0` | app/ota_0 | `0x240000` | `0x9F0000` | 活动系统（10,420,224 B） |
| `vfs` | data/0x81 | `0xC30000` | `0x1F0000` | 可选：官方 UIFlow `vfs` littlefs |
| `shot` | data/0x40 | `0xE20000` | `0x180000` | 保留给 VCube |
| `storage` | data/spiffs | `0xFA0000` | `0x60000` | 保留给 VCube |

没有 `otadata`。普通 ESP-IDF 引导选择不使用；自定义引导主动决定是否启动 `ota_0`。

`factory` 从原来的 2 MB 缩为 1 MB、`ota_0` 从 `0xBE0000` 缩为 `0x9F0000`，以便在不移动
`nvs`/`shot`/`storage` 偏移的前提下容纳 UIFlow 的 `sys`/`vfs` 和独立 NVS。当前 VCube
镜像（10,276,976 B）仍能放入 `ota_0`，但余量只有约 143 KB。

### 官方 UIFlow 的辅助分区表

UIFlow 的 MicroPython 构建从固定地址 `0x8000` 解析分区表，并把 `nvs` 当作默认 NVS。
因此 `p4x-sdboot/partitions_uiflow_aux.csv` 生成第二张表写在 `0x8000`：

- 仍然列出 `sys`、`ota_0`、`vfs` 等真实偏移；
- 把标签 `nvs` 指向 `0x1C0000`（UIFlow 自己的 24 KB NVS）；
- 不覆盖 `0x9000` 的主表。

启动器、VCube 和 User Demo 编译时的分区表偏移是 `0x9000`，所以它们仍使用 `0xA000`
的 VCube NVS。UIFlow 使用 `0x8000` 的辅助表，因此不会改写 VCube NVS。辅助表不是
ESP-IDF 构建的自动产物，需要按
[`docs/OFFICIAL_SYSTEMS.md`](OFFICIAL_SYSTEMS.md) 单独生成并写入。

## 自定义第二阶段引导

`p4x-sdboot/bootloader_components/main/bootloader_start.c` 取代了默认引导入口：

1. `bootloader_init()`；
2. 读取并校验分区表；
3. 读取 `LP_SYSTEM_REG_LP_STORE0_REG`：
   - 如果等于 `0x50345842`（`P4X_BOOT_REQ_MAGIC`），立即清零，并选择 `ota_0`；
   - 否则选择 `factory`；
4. 调用 `bootloader_utility_load_boot_image()`。该函数会验证镜像；活动槽无效时会按 ESP-IDF 原有逻辑回退到 `factory`。

一次性语义的关键是：请求在加载前就被清除，复位不会再次选择 `ota_0`，所以系统无法自行“常驻”在活动槽之外。P4X Lab 和 VCube 都无需任何代码配合。

引导程序体积约 22 KB，位于 `0x2000`，在 16 MB Flash 的标准 `0x2000` 偏移上。

## 固件库与安装

`p4x-sdboot/main/fwlib.c`：

### 扫描

- 仅扫描 `/sdcard/firmware` 下的 `.bin`。
- 读取前 4096 字节，解析 `esp_image_header_t` 和 `esp_app_desc_t`。
- 验证 magic、`ESP_CHIP_ID_ESP32P4`、`hash_appended`、项目名/版本和分区容量。
- 无效文件同样显示，但无法安装。

### 安装

1. 确保 SD 上的文件大小与扫描结果一致，并验证镜像末尾 32 字节的 SHA-256；
2. 重新确认当前活动槽中的有效镜像；
3. 若当前活动镜像不在固件库中，则备份到 `backup-<project>-<version>-<sha8>.bin`；如果已有相同完整 SHA-256 的库文件，直接复用；
4. 以 32 KB 块擦除并写入 `ota_0`；
5. 用 `esp_image_verify(ESP_IMAGE_VERIFY_SILENT, ...)` 验证活动槽；
6. 验证失败时从刚备份的镜像尝试恢复；
7. 成功后向 RTC 寄存器写 `0x50345842` 并 `esp_restart()`。

启动器自身位于 `factory`，安装过程不会擦除它，因此断电后仍可重新进入菜单。主表的 NVS、`shot`、`storage` 以及（如果存在）UIFlow 的 `sys`/`vfs`/`uiflow_nvs` 都不在擦写范围内。

### 镜像限制

启动器不会改写应用镜像，也不检查应用自身的业务逻辑或分区需求。它只检查通用 ESP32-P4 应用格式、描述、大小和校验。因此依赖不同分区表的固件可能在启动后运行异常。

## 图形界面与并发

- 480×480，RGB565，MIPI-DSI，LVGL 9.5；屏幕使用 180° 旋转，PPA 处理旋屏。
- CST3530 触摸由 10 ms 轮询任务读取，经 `lv_indev` 交给 LVGL。
- USB-Serial/JTAG 控制台在安装 IDF 驱动之前先屏蔽、排空并清除该外设的残留中断状态。官方 UIFlow 会使用同一 USB-Serial/JTAG 外设运行 MicroPython REPL；该状态若跨越软件复位残留，会让驱动安装期间触发中断看门狗。
- 安装和备份在单独的 FreeRTOS 任务中执行，通过 LVGL 锁更新进度对话框。
- 作业令牌使用二值信号量；界面任务或控制台任务获取它，在工作线程结束后由“确认”对话框释放，因此允许跨任务交接而不违反 FreeRTOS 互斥量所有权。

## 安全边界

- 这是本机固件管理工具，不是安全启动实现。
- 未启用 secure boot、flash encryption 或防回滚。
- SHA-256 用于检测传输/存储损坏；镜像来自哪里、是否被信任由使用者判断。
- 外部可写 SD 卡上的固件不会被签名验证。只安装你信任的 `.bin`。
