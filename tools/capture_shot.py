"""Capture the P4X boot manager's 480x480 RGB565 framebuffer over COM."""
import pathlib
import re
import serial
import sys
import time


def main():
    out = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else "shot.rgb565")
    port = sys.argv[2] if len(sys.argv) > 2 else "COM4"
    p = serial.Serial()
    p.port = port
    p.baudrate = 115200
    p.timeout = 0.1
    p.write_timeout = 2
    p.dtr = False
    p.rts = False
    p.open()
    p.dtr = False
    p.rts = False
    pre = bytearray()
    p.write(b"\r\nshot\r\n")
    deadline = time.monotonic() + 30
    marker = None
    after = bytearray()
    while time.monotonic() < deadline:
        b = p.read(4096)
        if b:
            pre += b
            i = pre.find(b"SHOT_BEGIN ")
            if i >= 0:
                j = pre.find(b"\n", i)
                if j >= 0:
                    marker = pre[i:j].decode("ascii", "replace")
                    after = bytearray(pre[j + 1:])
                    break
    if marker is None:
        print("no SHOT_BEGIN marker")
        print(bytes(pre[-2000:]).decode("utf-8", "replace"))
        return 2
    m = re.match(r"SHOT_BEGIN (\d+) (\d+) (\d+)", marker)
    w, h, stride = map(int, m.groups())
    need = stride * h
    while len(after) < need:
        b = p.read(min(8192, need - len(after)))
        if not b:
            break
        after += b
    if len(after) != need:
        print("short pixel read", len(after), need)
        return 3
    out.write_bytes(bytes(after))
    post = bytearray()
    end = time.monotonic() + 10
    while time.monotonic() < end:
        b = p.read(4096)
        if b:
            post += b
        if b"SHOT_END" in post:
            break
    print(marker, "raw", len(after), "->", out)
    print("pre:", bytes(pre[:pre.find(b"SHOT_BEGIN ")]).decode("utf-8", "replace")[-800:])
    print("post:", bytes(post).decode("utf-8", "replace")[-300:])
    p.close()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
