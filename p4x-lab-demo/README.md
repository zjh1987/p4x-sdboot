# P4X Lab 1.0.0

用于验证 P4X SD Boot Manager 多系统切换的轻量实验固件。

- 目标：ESP32-P4、16 MB Flash、32 MB PSRAM。
- 只使用板级显示/触摸/BSP，不使用 NVS、SD 或网络。
- 界面显示内嵌版本、活动槽 `ota_0`、运行时间、电池状态和触摸计数；
  点击彩色区域会切换主题颜色。
- 按复位键返回启动器（由自定义引导控制，不需要应用配合）。

## 构建

```powershell
idf.py -B build -D IDF_TARGET=esp32p4 build
```

构建产物 `build/p4x_lab_demo.bin` 是应用镜像，约 0.6 MB。不要直接整片烧录
这个工程；把应用 `.bin` 复制到 SD 的 `/sdcard/firmware/`，在 P4X SD Boot
Manager 的固件库中选“安装并启动”即可。该工程的分区表只是为了让构建系统
生成应用，实际运行时由启动器的分区表和自定义引导管理活动槽。
