# 架构与启动流程

## 分区布局

16 MB Flash 使用以下布局（`p4x-sdboot/partitions.csv`）：

| 名称 | 类型 | 地址 | 大小 | 说明 |
|---|---|---:|---:|---|
| `nvs` | data/nvs | `0xA000` | `0x35000` | 保留 VCube 设置；所有系统共享 |
| `phy_init` | data/phy | `0x3F000` | `0x1000` | RF 校准数据 |
| `factory` | app/factory | `0x40000` | `0x200000` | P4X SD Boot Manager |
| `ota_0` | app/ota_0 | `0x240000` | `0xBE0000` | 活动系统 |
| `shot` | data/0x40 | `0xE20000` | `0x180000` | 保留给 VCube |
| `storage` | data/spiffs | `0xFA0000` | `0x60000` | 保留给 VCube |

没有 `otadata`。普通 ESP-IDF 引导选择不使用；自定义引导主动决定是否启动 `ota_0`。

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

启动器自身位于 `factory`，安装过程不会擦除它，因此断电后仍可重新进入菜单。NVS 和 VCube 的数据分区也不在擦写范围内。

### 镜像限制

启动器不会改写应用镜像，也不检查应用自身的业务逻辑或分区需求。它只检查通用 ESP32-P4 应用格式、描述、大小和校验。因此依赖不同分区表的固件可能在启动后运行异常。

## 图形界面与并发

- 480×480，RGB565，MIPI-DSI，LVGL 9.5；屏幕使用 180° 旋转，PPA 处理旋屏。
- CST3530 触摸由 10 ms 轮询任务读取，经 `lv_indev` 交给 LVGL。
- 安装和备份在单独的 FreeRTOS 任务中执行，通过 LVGL 锁更新进度对话框。
- 作业令牌使用二值信号量；界面任务或控制台任务获取它，在工作线程结束后由“确认”对话框释放，因此允许跨任务交接而不违反 FreeRTOS 互斥量所有权。

## 安全边界

- 这是本机固件管理工具，不是安全启动实现。
- 未启用 secure boot、flash encryption 或防回滚。
- SHA-256 用于检测传输/存储损坏；镜像来自哪里、是否被信任由使用者判断。
- 外部可写 SD 卡上的固件不会被签名验证。只安装你信任的 `.bin`。
