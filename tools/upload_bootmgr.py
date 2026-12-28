"""Raw 2048-byte block upload to the P4X boot manager's console."""
import pathlib
import re
import serial
import sys
import time
import zlib


BLOCK = 2048


def read_exact(ser, n, timeout):
    data = bytearray()
    deadline = time.monotonic() + timeout
    while len(data) < n and time.monotonic() < deadline:
        b = ser.read(n - len(data))
        if b:
            data += b
    return bytes(data)


def main():
    if len(sys.argv) != 4:
        print(__doc__)
        return 2
    port, local_path, remote_path = sys.argv[1:4]
    payload = pathlib.Path(local_path).read_bytes()
    want_crc = zlib.crc32(payload) & 0xffffffff
    print(f"local {len(payload)} bytes CRC32 {want_crc:08x}", flush=True)

    ser = serial.Serial()
    ser.port = port
    ser.baudrate = 115200
    ser.timeout = 0.05
    ser.write_timeout = 10
    ser.dtr = False
    ser.rts = False
    ser.open()
    ser.dtr = False
    ser.rts = False
    try:
        time.sleep(0.3)
        ser.reset_input_buffer()
        # The console fires a command on CR; keep LF out of the raw stream.
        ser.write(f"upload {remote_path} {len(payload)}\r".encode("ascii"))
        ser.flush()
        reply = bytearray()
        deadline = time.monotonic() + 10
        while time.monotonic() < deadline:
            b = ser.read(4096)
            if b:
                reply += b
                if re.search(rb"READY\r?\n", reply):
                    break
        if not re.search(rb"READY\r?\n", reply):
            print("no READY:", bytes(reply[-1000:]))
            return 3
        print("READY received; streaming", flush=True)

        started = time.monotonic()
        sent = 0
        while sent < len(payload):
            chunk = payload[sent:sent + BLOCK]
            ser.write(chunk)
            ser.flush()
            ack = read_exact(ser, 1, 15)
            if ack != b"K":
                extra = ser.read(4096)
                print(f"bad ack at offset {sent}: {ack!r} extra={extra[:200]!r}")
                return 4
            sent += len(chunk)
            if sent % (256 * BLOCK) == 0:
                elapsed = max(0.001, time.monotonic() - started)
                print(f"{sent}/{len(payload)} bytes {sent / elapsed / 1024:.1f} KiB/s", flush=True)

        final = bytearray()
        deadline = time.monotonic() + 15
        while time.monotonic() < deadline and b"\n" not in final:
            b = ser.read(4096)
            if b:
                final += b
        text = bytes(final).decode("utf-8", "replace")
        m = re.search(r"UPLOAD_OK (\d+) ([0-9a-fA-F]+)", text)
        if not m:
            print("no UPLOAD_OK:", text[-1000:])
            return 5
        got_size = int(m.group(1))
        got_crc = int(m.group(2), 16)
        elapsed = time.monotonic() - started
        if got_size != len(payload) or got_crc != want_crc:
            print(f"verification mismatch: device {got_size}/{got_crc:08x}, "
                  f"host {len(payload)}/{want_crc:08x}")
            return 6
        print(f"UPLOAD_OK {got_size} bytes CRC32 {got_crc:08x} in {elapsed:.1f}s "
              f"({len(payload) / elapsed / 1024:.1f} KiB/s)")
        return 0
    finally:
        try:
            ser.close()
        except Exception:
            pass


if __name__ == "__main__":
    raise SystemExit(main())
