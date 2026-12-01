#!/usr/bin/env python3
"""Start a locally built HOTD4 Linux installation."""
import fcntl
import hashlib
import json
import os
from pathlib import Path
import resource
import struct
import subprocess
import sys
import tempfile


def read_settings(config):
    settings = {}
    for line in config.read_text(encoding="utf-8-sig").splitlines():
        key, sep, value = line.partition("#")[0].partition("=")
        if sep:
            settings[key.strip()] = value.strip()
    return settings


def main():
    root = Path(__file__).resolve().parent
    elf_dir = root / "game/disk0/elf"
    with (root / ".hotd4-linux.lock").open("a") as lock:
        try:
            fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except BlockingIOError:
            raise ValueError("Another HOTD4 build or game is using this installation.") from None
        record = json.loads((root / "linux-build.json").read_text())
        image = bytearray((elf_dir / "hod4M.elf").read_bytes())
        if hashlib.sha256(image).hexdigest() != record["prepared_sha256"]:
            raise ValueError("The installed arcade ELF differs from the verified build. Run the Linux builder again.")

        config = elf_dir / "lindbergh.ini"
        settings = read_settings(config)
        width = int(settings.get("width", "1280"))
        height = int(settings.get("height", "720"))
        if not (320 <= width <= 8192 and 240 <= height <= 4320):
            raise ValueError("Check width and height in " + str(config))
        # Match the render mode selected by the Windows arcade launcher.
        for field in range(0, 24, 8):
            struct.pack_into("<II", image, 0x3FF320 + 20 * 24 + field, width, height)
        struct.pack_into("<II", image, 0x480DB8, 20, width)
        env = os.environ | {
            "LINDBERGH_WIDTH": str(width),
            "LINDBERGH_HEIGHT": str(height),
            "LINDBERGH_WINDOW": f"{width}x{height}",
            "LINDBERGH_NVRAM": str(root / "lindbergh_nvram.bin"),
            "HOTD4_SETTINGS_DIR": str(root),
        }
        env.setdefault("LINDBERGH_GAMEPAD", settings.get("gamepad", "0"))
        soft, hard = resource.getrlimit(resource.RLIMIT_STACK)
        target = 256 * 1024**2
        if soft != resource.RLIM_INFINITY and soft < target:
            resource.setrlimit(resource.RLIMIT_STACK, (target if hard == resource.RLIM_INFINITY else min(target, hard), hard))
        with tempfile.TemporaryDirectory(prefix="hotd4-linux-") as directory:
            runtime_elf = Path(directory) / "hod4M.elf"
            runtime_elf.write_bytes(image)
            return subprocess.call([root / "hotd4", runtime_elf], cwd=elf_dir, env=env)


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (OSError, ValueError, KeyError) as error:
        sys.exit(f"HOTD4: {error}")
