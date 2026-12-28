"""Upload a firmware .bin into VCube's SD card through its USB console.

This uses the sdput/sdappend commands that already exist in VCube 1.0.0.
It is intended for small files or as a no-card-reader fallback; large images
are much faster through a card reader or VCube's USB mass-storage mode.

Usage:
    python upload_firmware_to_sd.py COM4 p4x-lab-1.0.0.bin /sdcard/firmware/p4x-lab-1.0.0.bin
"""
import base64
import pathlib
import re
import sys
import time
import zlib

import serial


def main() -> int:
    if len(sys.argv) != 4:
        print(__doc__)
        return 2
    port, local_path, remote_path = sys.argv[1:4]
    payload = pathlib.Path(local_path).read_bytes()
    print(f"local file: {len(payload)} bytes, CRC32 {zlib.crc32(payload) & 0xffffffff:08x}")

    ser = serial.Serial()
    ser.port = port
    ser.baudrate = 115200
    ser.timeout = 0.05
    ser.write_timeout = 3
    ser.dtr = False
    ser.rts = False
    ser.open()
    ser.dtr = False
    ser.rts = False
    all_data = bytearray()

    def drain(seconds: float) -> None:
        end = time.monotonic() + seconds
        while time.monotonic() < end:
            block = ser.read(8192)
            if block:
                all_data.extend(block)

    def send(text: str) -> None:
        ser.write(("\r\n" + text + "\r\n").encode())
        ser.flush()

    def wait_re(pattern: bytes, timeout: float, pos: int = 0):
        end = time.monotonic() + timeout
        while time.monotonic() < end:
            block = ser.read(8192)
            if block:
                all_data.extend(block)
            match = re.search(pattern, bytes(all_data[pos:]), re.MULTILINE)
            if match:
                return match, len(all_data) - pos
        return None, len(all_data) - pos

    try:
        time.sleep(0.4)
        drain(0.5)
        pos = len(all_data)
        send("sd status")
        match, _ = wait_re(rb"sd present=1 mounted=1", 5.0, pos)
        if match is None:
            print("ERROR: VCube console did not report a mounted SD card")
            print(bytes(all_data[-2000:]).decode("utf-8", "replace"))
            return 3
        send("quiet 1")
        time.sleep(0.2)

        pos = len(all_data)
        send(f"sdput {remote_path} {len(payload)}")
        match, _ = wait_re(rb"READY|ERR[^\r\n]*", 8.0, pos)
        if match is None or match.group(0).startswith(b"ERR"):
            print("ERROR: sdput did not return READY")
            print(bytes(all_data[-2000:]).decode("utf-8", "replace"))
            return 4

        seq = 0
        started = time.monotonic()
        for offset in range(0, len(payload), 300):
            chunk = payload[offset:offset + 300]
            encoded = base64.b64encode(chunk).decode("ascii")
            while True:
                pos = len(all_data)
                send(f"sdappend {seq} {encoded}")
                match, _ = wait_re(rb"^([AENLW])(\d+)\s*$|^ERR[^\r\n]*", 15.0, pos)
                if match is None:
                    print(f"ERROR: no acknowledgement for chunk {seq}")
                    print(bytes(all_data[-2000:]).decode("utf-8", "replace"))
                    return 5
                text = match.group(0)
                if text.startswith(b"ERR"):
                    print(f"ERROR: device rejected chunk {seq}: {text!r}")
                    return 5
                letter = text[:1].decode()
                number = int(re.search(rb"(\d+)", text).group(1))
                if letter == "A":
                    if number == seq:
                        break
                    if number < seq:
                        continue
                    print(f"ERROR: unexpected ack A{number}, expected {seq}")
                    return 5
                if letter == "N" and number == seq:
                    print(f"device reported gap at {number}, resending")
                    continue
                if letter == "L" and number == seq:
                    print(f"device reported damaged line at {number}, resending")
                    continue
                if letter in ("E", "W"):
                    print(f"ERROR: chunk {seq} failed with {letter}{number}")
                    return 5
                print(f"ERROR: unexpected reply {text!r} for chunk {seq}")
                return 5
            seq += 1
            if seq % 200 == 0:
                elapsed = time.monotonic() - started
                print(f"uploaded {offset + len(chunk)}/{len(payload)} bytes ({elapsed:.1f}s)")

        pos = len(all_data)
        send("sdclose")
        match, _ = wait_re(rb"CLOSED (\d+)|ERR[^\r\n]*", 15.0, pos)
        if match is None or match.group(0).startswith(b"ERR"):
            print("ERROR: sdclose failed")
            return 6
        closed = int(match.group(1)) if match.group(1) else -1
        print(f"sdclose: {closed} bytes")
        if closed != len(payload):
            print("ERROR: byte count mismatch")
            return 6

        send("quiet 0")
        pos = len(all_data)
        send(f"sdsize {remote_path}")
        match, _ = wait_re(rb"SIZE " + re.escape(remote_path.encode()) + rb" (\d+)", 5.0, pos)
        if match is None or int(match.group(1)) != len(payload):
            print("ERROR: remote size verification failed")
            print(bytes(all_data[-2000:]).decode("utf-8", "replace"))
            return 7
        print(f"remote size: {match.group(1).decode()}")

        pos = len(all_data)
        send(f"sdcrc {remote_path}")
        match, _ = wait_re(rb"CRC " + re.escape(remote_path.encode()) + rb" ([0-9a-fA-F]+) (\d+)", 10.0, pos)
        if match is None:
            print("ERROR: remote CRC command failed")
            return 8
        got_crc = int(match.group(1), 16)
        got_len = int(match.group(2))
        want_crc = zlib.crc32(payload) & 0xffffffff
        print(f"remote CRC32: {got_crc:08x}, length {got_len}")
        if got_crc != want_crc or got_len != len(payload):
            print(f"ERROR: CRC/length mismatch (expected {want_crc:08x}/{len(payload)})")
            return 8
        print("UPLOAD_OK")
        return 0
    finally:
        try:
            ser.close()
        except Exception:
            pass


if __name__ == "__main__":
    raise SystemExit(main())
