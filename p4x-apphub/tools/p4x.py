#!/usr/bin/env python3
"""P4X AppHub command line tool.

Talks to the P4X AppHub firmware over HTTP (the IP shown on the device screen).

Examples:
    python tools/p4x.py --host 192.168.31.196 info
    python tools/p4x.py --host 192.168.31.196 apps
    python tools/p4x.py --host 192.168.31.196 deploy apps/hello --run
    python tools/p4x.py --host 192.168.31.196 install-zip hello.zip --overwrite --run
    python tools/p4x.py --host 192.168.31.196 run my_script.lua
    python tools/p4x.py --host 192.168.31.196 logs -f
    python tools/p4x.py --host 192.168.31.196 screen screen.bmp

Only the Python standard library is required.
"""

import argparse
import json
import os
import sys
import time
import urllib.error
import urllib.parse
import urllib.request

DEFAULT_HOST = os.environ.get("P4X_HOST", "")


class HubError(RuntimeError):
    pass


class Hub:
    def __init__(self, host, port=80):
        host = host.strip().rstrip("/")
        if host.startswith("http://") or host.startswith("https://"):
            self.base = host
        else:
            self.base = f"http://{host}:{port}" if port and port != 80 else f"http://{host}"

    def raw(self, method, path, body=None, headers=None, timeout=60):
        req = urllib.request.Request(self.base + path, data=body, method=method,
                                     headers=headers or {})
        try:
            with urllib.request.urlopen(req, timeout=timeout) as resp:
                return resp.status, resp.read()
        except urllib.error.HTTPError as err:
            return err.code, err.read()
        except urllib.error.URLError as err:
            raise HubError(f"无法连接 {self.base}: {err.reason}") from err

    def json(self, method, path, body=None, headers=None, timeout=60,
             ok_codes=(200, 201, 202)):
        status, data = self.raw(method, path, body, headers, timeout)
        try:
            obj = json.loads(data.decode("utf-8", "replace"))
        except Exception as exc:
            raise HubError(f"HTTP {status}: 非 JSON 响应 {data[:120]!r}") from exc
        if status not in ok_codes or not obj.get("ok", True):
            raise HubError(f"HTTP {status}: {obj.get('error', obj)}")
        return obj

    def get_json(self, path):
        return self.json("GET", path)

    def post_json(self, path, body=b"", headers=None):
        return self.json("POST", path, body=body, headers=headers)

    def put_file(self, path, data, content_type="application/octet-stream"):
        return self.json("PUT", path, body=data, headers={"Content-Type": content_type})


def q(value):
    return urllib.parse.quote(str(value), safe="")


def fmt_bytes(n):
    n = float(n or 0)
    for unit in ("B", "KB", "MB", "GB"):
        if n < 1024 or unit == "GB":
            return f"{n:.1f} {unit}" if unit != "B" else f"{int(n)} B"
        n /= 1024
    return f"{n:.1f} GB"


# ----------------------------------------------------------------- commands


def cmd_info(hub, args):
    info = hub.get_json("/api/system/info")
    sd = info.get("sd", {})
    print(f"设备      : {info.get('name')} {info.get('version')}")
    print(f"地址      : {info.get('url') or '（尚未获取 IP）'}")
    print(f"网络      : {'已连接 ' + str(info.get('speed_mbps')) + ' Mbps' if info.get('link_up') else '未连接'}"
          f"  IP {info.get('ip') or '-'}  网关 {info.get('gw') or '-'}  MAC {info.get('mac')}")
    print(f"SD 卡     : {'已挂载' if sd.get('mounted') else '未挂载'}"
          f"  可用 {fmt_bytes((sd.get('free_mb') or 0) * 1048576)} / {fmt_bytes((sd.get('total_mb') or 0) * 1048576)}")
    print(f"内存      : 内部空闲 {fmt_bytes(info.get('heap_free'))}  PSRAM 空闲 {fmt_bytes(info.get('psram_free'))}")
    print(f"运行时间  : {int((info.get('uptime_ms') or 0) / 1000)} 秒")
    cur = info.get("current") or ""
    print(f"当前应用  : {cur if info.get('running') else '（空闲）'}")
    print(f"应用数量  : {info.get('app_count')}")


def cmd_apps(hub, args):
    data = hub.get_json("/api/apps")
    apps = data.get("apps", [])
    if not apps:
        print("（SD 卡 /sdcard/apps 下没有应用）")
        return
    print(f"{'ID':<16} {'名称':<18} {'版本':<8} {'大小':>9}  状态")
    for a in apps:
        live = "运行中" if (data.get("running") and data.get("current") == a["id"]) else ""
        name = a.get("name", "")
        print(f"{a['id']:<16} {name:<18} {a.get('version', ''):<8} "
              f"{fmt_bytes(a.get('size')):>9}  {live}")


def cmd_launch(hub, args):
    r = hub.post_json(f"/api/apps/launch?id={q(args.id)}")
    print(f"已请求启动应用: {r.get('launching')}")


def cmd_stop(hub, args):
    hub.post_json("/api/apps/stop")
    print("已请求停止当前应用")


def cmd_rescan(hub, args):
    r = hub.post_json("/api/apps/rescan")
    print(f"重新扫描完成: {r.get('count')} 个应用")


def resolve_package(dirpath):
    dirpath = os.path.abspath(dirpath)
    pkg = os.path.join(dirpath, "package")
    if os.path.isfile(os.path.join(pkg, "app.info")):
        root = pkg
    elif os.path.isfile(os.path.join(dirpath, "app.info")):
        root = dirpath
    else:
        raise HubError(f"{dirpath} 中没有 app.info（应位于目录本身或 package/ 子目录）")
    app_id = os.path.basename(dirpath.rstrip("/\\"))
    if root == pkg and app_id == "package":
        app_id = os.path.basename(os.path.dirname(dirpath))
    return root, app_id


def cmd_deploy(hub, args):
    root, auto_id = resolve_package(args.dir)
    app_id = args.id or auto_id
    if not all(c.isalnum() or c in "_-" for c in app_id) or not app_id:
        raise HubError(f"应用 ID 不合法: {app_id!r}（只能包含字母、数字、_ 和 -，可用 --id 指定）")
    files = []
    for base, _dirs, names in os.walk(root):
        for name in sorted(names):
            if name.startswith("."):
                continue
            full = os.path.join(base, name)
            rel = os.path.relpath(full, root).replace(os.sep, "/")
            files.append((full, rel))
    if not files:
        raise HubError("目录为空")
    print(f"部署 {root} -> /sdcard/apps/{app_id}（{len(files)} 个文件）")
    for full, rel in files:
        with open(full, "rb") as f:
            data = f.read()
        hub.put_file(f"/api/apps/upload?id={q(app_id)}&path={q(rel)}", data)
        print(f"  ↑ {rel} ({fmt_bytes(len(data))})")
    r = hub.post_json("/api/apps/rescan")
    print(f"部署完成，设备现有 {r.get('count')} 个应用")
    if args.run:
        hub.post_json(f"/api/apps/launch?id={q(app_id)}")
        print(f"已请求运行应用: {app_id}")


def cmd_install_zip(hub, args):
    path = os.path.abspath(args.zip)
    if not os.path.isfile(path):
        raise HubError(f"找不到文件: {path}")
    name = os.path.basename(path)
    remote = f"/sd/upload/{name}"
    with open(path, "rb") as f:
        data = f.read()
    print(f"上传 {name} ({fmt_bytes(len(data))}) -> {remote}")
    hub.put_file(f"/api/fs/upload?path={q(remote)}", data)
    path_q = f"/api/apps/install-zip?path={q(remote)}"
    if args.id:
        path_q += f"&id={q(args.id)}"
    try:
        r = hub.post_json(path_q)
    except HubError as err:
        if "exists" in str(err) and args.overwrite:
            r = hub.post_json(path_q + "&overwrite=1")
        elif "exists" in str(err):
            raise HubError(f"{err}（加 --overwrite 覆盖安装）") from err
        else:
            raise
    print(f"已安装应用 {r.get('id')}（{r.get('files')} 个文件）-> {r.get('dir')}")
    if args.run:
        hub.post_json(f"/api/apps/launch?id={q(r.get('id'))}")
        print(f"已请求运行应用: {r.get('id')}")


def cmd_run(hub, args):
    with open(args.file, "rb") as f:
        code = f.read()
    r = hub.post_json("/api/code/run", body=code,
                      headers={"Content-Type": "text/plain; charset=utf-8"})
    print(f"已发送到 DevRun 并运行（{len(code)} 字节，{r.get('launching')}）")


def cmd_save(hub, args):
    with open(args.file, "rb") as f:
        code = f.read()
    r = hub.post_json("/api/code/save", body=code,
                      headers={"Content-Type": "text/plain; charset=utf-8"})
    print(f"已保存到 DevRun main.lua（{r.get('size')} 字节）")


def cmd_logs(hub, args):
    since = None
    lines = hub.get_json(f"/api/logs?limit={args.n}").get("lines", [])
    last = 0
    for line in lines:
        print(f"[{line.get('ms', 0) / 1000:8.2f}] {line.get('text', '')}")
        last = line.get("seq", last)
    if not args.follow:
        return
    since = last
    try:
        while True:
            time.sleep(0.8)
            try:
                r = hub.get_json(f"/api/logs?since={since}")
            except HubError:
                continue
            for line in r.get("lines", []):
                print(f"[{line.get('ms', 0) / 1000:8.2f}] {line.get('text', '')}", flush=True)
            since = r.get("next", since)
    except KeyboardInterrupt:
        pass


def cmd_ls(hub, args):
    path = args.path or "/sd/apps"
    r = hub.get_json(f"/api/fs/list?path={q(path)}")
    print(f"{r.get('path')}:")
    for e in r.get("entries", []):
        kind = "DIR " if e.get("type") == "dir" else "FILE"
        size = "" if e.get("type") == "dir" else fmt_bytes(e.get("size"))
        print(f"  {kind}  {e.get('name'):<32} {size:>10}")


def cmd_cat(hub, args):
    status, data = hub.raw("GET", f"/api/fs/read?path={q(args.path)}")
    if status != 200:
        raise HubError(f"HTTP {status}: {data[:120]!r}")
    sys.stdout.buffer.write(data)
    if not data.endswith(b"\n"):
        sys.stdout.buffer.write(b"\n")


def cmd_put(hub, args):
    with open(args.local, "rb") as f:
        data = f.read()
    r = hub.put_file(f"/api/fs/upload?path={q(args.remote)}", data)
    print(f"已上传 {args.local} -> {r.get('path')}（{r.get('size')} 字节）")


def cmd_get(hub, args):
    status, data = hub.raw("GET", f"/api/fs/read?path={q(args.remote)}")
    if status != 200:
        raise HubError(f"HTTP {status}: {data[:120]!r}")
    with open(args.local, "wb") as f:
        f.write(data)
    print(f"已下载 {args.remote} -> {args.local}（{len(data)} 字节）")


def cmd_mkdir(hub, args):
    hub.post_json(f"/api/fs/mkdir?path={q(args.path)}")
    print(f"已创建目录 {args.path}")


def cmd_rm(hub, args):
    hub.json("DELETE", f"/api/fs/remove?path={q(args.path)}")
    print(f"已删除文件 {args.path}")


def cmd_rmdir(hub, args):
    extra = "&recursive=1" if args.recursive else ""
    hub.json("DELETE", f"/api/fs/rmdir?path={q(args.path)}{extra}")
    print(f"已删除目录 {args.path}")


def cmd_screen(hub, args):
    status, data = hub.raw("GET", "/api/screen.bmp", timeout=30)
    if status != 200:
        raise HubError(f"HTTP {status}: {data[:120]!r}")
    with open(args.out, "wb") as f:
        f.write(data)
    print(f"已保存屏幕截图 {args.out}（{len(data)} 字节）")


def cmd_reboot(hub, args):
    hub.post_json("/api/system/reboot")
    print("设备正在重启，将回到多系统启动菜单")


def build_parser():
    p = argparse.ArgumentParser(description="P4X AppHub 命令行工具")
    p.add_argument("--host", default=DEFAULT_HOST,
                   help="设备 IP 或地址（默认读取环境变量 P4X_HOST）")
    p.add_argument("--port", type=int, default=80, help="HTTP 端口（默认 80）")
    sub = p.add_subparsers(dest="cmd", required=True)

    sub.add_parser("info", help="显示设备信息").set_defaults(func=cmd_info)
    sub.add_parser("apps", help="列出 SD 卡上的应用").set_defaults(func=cmd_apps)
    sp = sub.add_parser("launch", help="运行指定应用"); sp.add_argument("id"); sp.set_defaults(func=cmd_launch)
    sub.add_parser("stop", help="停止当前应用").set_defaults(func=cmd_stop)
    sub.add_parser("rescan", help="重新扫描应用").set_defaults(func=cmd_rescan)

    sp = sub.add_parser("deploy", help="把本地应用目录部署到设备")
    sp.add_argument("dir", help="应用目录（包含 package/app.info 或直接包含 app.info）")
    sp.add_argument("--id", help="覆盖应用 ID（默认取目录名）")
    sp.add_argument("--run", action="store_true", help="部署后立即运行")
    sp.set_defaults(func=cmd_deploy)

    sp = sub.add_parser("install-zip", help="上传 zip 并安装为应用")
    sp.add_argument("zip")
    sp.add_argument("--id", help="覆盖应用 ID（默认从 zip 中 app.info 的路径推断）")
    sp.add_argument("--overwrite", action="store_true", help="应用已存在时覆盖")
    sp.add_argument("--run", action="store_true", help="安装后立即运行")
    sp.set_defaults(func=cmd_install_zip)

    sp = sub.add_parser("run", help="把 Lua 文件写入 DevRun 并运行")
    sp.add_argument("file"); sp.set_defaults(func=cmd_run)
    sp = sub.add_parser("save", help="把 Lua 文件写入 DevRun（不运行）")
    sp.add_argument("file"); sp.set_defaults(func=cmd_save)

    sp = sub.add_parser("logs", help="查看设备日志")
    sp.add_argument("-n", type=int, default=50, help="显示最近 N 行（默认 50）")
    sp.add_argument("-f", "--follow", action="store_true", help="持续跟随输出")
    sp.set_defaults(func=cmd_logs)

    sp = sub.add_parser("ls", help="列出设备目录")
    sp.add_argument("path", nargs="?", default="/sd/apps"); sp.set_defaults(func=cmd_ls)
    sp = sub.add_parser("cat", help="输出设备上的文本文件")
    sp.add_argument("path"); sp.set_defaults(func=cmd_cat)
    sp = sub.add_parser("put", help="上传文件到设备")
    sp.add_argument("local"); sp.add_argument("remote"); sp.set_defaults(func=cmd_put)
    sp = sub.add_parser("get", help="从设备下载文件")
    sp.add_argument("remote"); sp.add_argument("local"); sp.set_defaults(func=cmd_get)
    sp = sub.add_parser("mkdir", help="创建设备目录")
    sp.add_argument("path"); sp.set_defaults(func=cmd_mkdir)
    sp = sub.add_parser("rm", help="删除设备文件")
    sp.add_argument("path"); sp.set_defaults(func=cmd_rm)
    sp = sub.add_parser("rmdir", help="删除设备目录")
    sp.add_argument("path"); sp.add_argument("-r", "--recursive", action="store_true")
    sp.set_defaults(func=cmd_rmdir)
    sp = sub.add_parser("screen", help="保存设备屏幕截图 (BMP)")
    sp.add_argument("out"); sp.set_defaults(func=cmd_screen)
    sub.add_parser("reboot", help="重启设备（回到多系统菜单）").set_defaults(func=cmd_reboot)
    return p


def main():
    parser = build_parser()
    args = parser.parse_args()
    if not args.host:
        parser.error("请用 --host 指定设备 IP（或设置环境变量 P4X_HOST），例如 --host 192.168.31.196")
    hub = Hub(args.host, args.port)
    try:
        args.func(hub, args)
    except HubError as err:
        print(f"错误: {err}", file=sys.stderr)
        sys.exit(1)
    except KeyboardInterrupt:
        sys.exit(130)


if __name__ == "__main__":
    main()
