#!/usr/bin/env python3
import os
import platform
import plistlib
import re
import shutil
import subprocess
import sys


def run(cmd):
    return subprocess.check_output(cmd, text=True)


def parse_size_to_bytes(size_str):
    match = re.match(r"^\s*([\d.]+)\s*([KMGTP]?)(i?B)?\s*$", size_str, re.I)
    if not match:
        return None
    value = float(match.group(1))
    unit = match.group(2).upper()
    scale = {"": 1, "K": 1024, "M": 1024**2, "G": 1024**3, "T": 1024**4, "P": 1024**5}
    return int(value * scale.get(unit, 1))


def select_from_list(devices):
    if not devices:
        return None
    if len(devices) == 1:
        return devices[0]["path"]
    print("Multiple candidate devices found:")
    for idx, dev in enumerate(devices, 1):
        print(f"{idx}) {dev['path']}  {dev.get('desc','')}".strip())
    while True:
        choice = input("Select device number: ").strip()
        if not choice:
            continue
        if choice.isdigit():
            idx = int(choice)
            if 1 <= idx <= len(devices):
                return devices[idx - 1]["path"]


def linux_candidates():
    if shutil.which("lsblk"):
        out = run(["lsblk", "-dn", "-o", "NAME,SIZE,RM,TYPE"])
        devices = []
        for line in out.splitlines():
            name, size, rm, typ = line.split()
            if typ != "disk" or rm != "1":
                continue
            size_bytes = parse_size_to_bytes(size)
            if size_bytes is not None and size_bytes <= 4 * 1024 * 1024:
                devices.append({"path": f"/dev/{name}", "desc": f"{size} removable"})
        return devices
    return []


def darwin_candidates():
    try:
        out = run(["diskutil", "list"])
    except Exception:
        return []
    devices = []
    for line in out.splitlines():
        if line.startswith("/dev/disk") and "external" in line:
            path = line.split()[0]
            try:
                info = plistlib.loads(
                    subprocess.check_output(["diskutil", "info", "-plist", path])
                )
            except Exception:
                continue
            size_bytes = info.get("TotalSize")
            if isinstance(size_bytes, int) and size_bytes <= 4 * 1024 * 1024:
                raw_path = path.replace("/dev/disk", "/dev/rdisk", 1)
                devices.append({
                    "path": raw_path,
                    "desc": f"{size_bytes} byte external raw disk",
                })
    return devices


def main():
    system = platform.system()
    candidates = []
    if system == "Linux":
        candidates = linux_candidates()
    elif system == "Darwin":
        candidates = darwin_candidates()

    path = select_from_list(candidates)
    if not path:
        sys.stderr.write("No candidate device found. Set FLASH_DEVICE manually.\n")
        sys.exit(1)
    sys.stdout.write(path)


if __name__ == "__main__":
    main()
