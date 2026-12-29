# P4X AppHub HTTP API

设备在 `http://<设备IP>/` 提供网页 IDE 和以下 REST API（端口 80，无鉴权，仅用于可信局域网）。
所有 JSON 响应包含 `"ok": true/false`，失败时带 `"error"` 说明；查询参数需 URL 编码。

## 系统

| 方法 | 路径 | 说明 |
|---|---|---|
| `GET` | `/api/system/info` | 固件版本、IP/MAC/网关、SD 卡容量、内存、运行时间、当前应用 |
| `POST` | `/api/system/reboot` | 重启设备（回到多系统启动菜单） |
| `GET` | `/api/logs?since=<seq>&limit=<n>` | 日志；`since` 省略时返回最近 `limit` 条，`next` 为最新序号 |
| `GET` | `/api/screen.bmp` | 当前屏幕截图（24 位 BMP，480×480） |

`GET /api/system/info` 示例：

```json
{
  "name": "P4X AppHub", "version": "1.0.0", "idf": "v5.5.4", "lua": "5.4.7",
  "chip": "ESP32-P4", "mac": "80:F1:B2:DC:5D:A7",
  "ip": "192.168.31.196", "netmask": "255.255.255.0", "gw": "192.168.31.1",
  "link_up": true, "speed_mbps": 100, "url": "http://192.168.31.196/",
  "sd": {"mounted": true, "total_mb": 30436, "free_mb": 31150.5, "apps_dir": "/sdcard/apps"},
  "heap_free": 312000, "psram_free": 28000000, "uptime_ms": 123456,
  "running": true, "current": "devrun", "app_count": 5
}
```

## 应用

| 方法 | 路径 | 说明 |
|---|---|---|
| `GET` | `/api/apps` | 应用列表与当前运行状态 |
| `POST` | `/api/apps/rescan` | 重新扫描 `/sdcard/apps` |
| `POST` | `/api/apps/launch?id=<id>` | 运行应用，返回 `202` |
| `POST` | `/api/apps/stop` | 停止当前应用 |
| `DELETE` | `/api/apps?id=<id>` | 删除应用目录（先停止再删除） |
| `POST` | `/api/apps/create?id=<id>&name=<显示名>` | 创建应用骨架（`app.info` + `main.lua` 模板） |
| `GET` | `/api/apps/file?id=<id>&path=<相对路径>` | 读取应用内文件（原始内容） |
| `PUT` | `/api/apps/file?id=<id>&path=<相对路径>` | 写入文本文件（请求体为原始内容，上限 2 MB） |
| `PUT` | `/api/apps/upload?id=<id>&path=<相对路径>[&offset=<n>]` | 流式上传任意文件到应用目录 |
| `GET` | `/api/apps/icon?id=<id>` | 应用图标（PNG/JPEG 等原始字节） |
| `POST` | `/api/apps/install-zip?path=<zip路径>[&id=<id>][&overwrite=1]` | 解压 zip 安装为应用 |

`install-zip` 会先探测 zip 中的 `app.info`：自动去除前缀目录（如 `hello/package/`），未指定 `id` 时从路径推断应用 ID；路径不安全或没有 `app.info` 时拒绝。`path` 可以是 `/sd/upload/foo.zip` 或 `/sdcard/upload/foo.zip`。

示例：

```bash
# 创建应用
curl -X POST "http://192.168.31.196/api/apps/create?id=myapp&name=My%20App"

# 上传 main.lua
curl -X PUT --data-binary @main.lua \
  "http://192.168.31.196/api/apps/upload?id=myapp&path=main.lua"

# 上传 zip 并覆盖安装
curl -X PUT --data-binary @myapp.zip \
  "http://192.168.31.196/api/fs/upload?path=/sd/upload/myapp.zip"
curl -X POST "http://192.168.31.196/api/apps/install-zip?path=/sd/upload/myapp.zip&overwrite=1&id=myapp"

# 运行
curl -X POST "http://192.168.31.196/api/apps/launch?id=myapp"
```

## DevRun 代码编辑

| 方法 | 路径 | 说明 |
|---|---|---|
| `GET` | `/api/code/read` | 读取 `/sdcard/apps/devrun/main.lua`（纯文本） |
| `POST` | `/api/code/save` | 请求体为 Lua 代码（≤ 512 KB），保存到 DevRun |
| `POST` | `/api/code/run` | 保存请求体并运行 `devrun`，返回 `202` |

## 文件系统（`/sdcard`）

| 方法 | 路径 | 说明 |
|---|---|---|
| `GET` | `/api/fs/list?path=<目录>` | 目录列表：`entries[] = {name, type:"dir"|"file", size, path}` |
| `GET` | `/api/fs/stat?path=<路径>` | 文件/目录元信息 |
| `GET` | `/api/fs/read?path=<路径>` | 下载文件（流式） |
| `PUT` | `/api/fs/upload?path=<路径>[&offset=<n>]` | 流式上传/写入文件；`offset=0` 或省略时覆盖 |
| `POST` | `/api/fs/mkdir?path=<目录>` | 创建目录（递归） |
| `POST` | `/api/fs/rename?from=<旧>&to=<新>` | 重命名/移动 |
| `DELETE` | `/api/fs/remove?path=<文件>` | 删除文件 |
| `DELETE` | `/api/fs/rmdir?path=<目录>[&recursive=1]` | 删除目录（默认仅空目录） |

安全限制：路径必须位于 `/sdcard` 内，拒绝 `..`；`/sd/...` 会自动映射到 `/sdcard/...`；不允许删除 `/sdcard`、`/sdcard/apps`、`/sdcard/upload` 根目录。

## holocubic 兼容别名

以下路径映射到同一组处理函数，方便沿用现有脚本：

- `/api/system/fs/list`、`/stat`、`/file`、`/upload`、`/mkdir`、`/rename`、`/remove`、`/rmdir`
- `/devtools/api/list`、`/stat`、`/read`、`/mkdir`、`/rename`、`/remove`、`/rmdir`、`/upload`、`/apps`、`/apps/rescan`、`/code/read`、`/code/save`、`/code/run`
- 浏览器访问 `/devtools/`、`/codeeditor/` 会跳转到 `/`

`rename` 同时接受 `from`/`to` 与 `path`/`new_path` 两组参数。

## CORS

所有 API 响应带 `Access-Control-Allow-Origin: *`，可从局域网内其他网页调用。
