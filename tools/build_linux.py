#!/usr/bin/env python3
"""Build the native Linux Arcade executable from a verified HOTD4 dump."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile

from build import EXPECTED, ROOT, digest, find_dump, prepare_elf
from build_support import build_jobs, run


def replace_file(path, data):
    with tempfile.NamedTemporaryFile(dir=path.parent, delete=False) as stream:
        pending = Path(stream.name)
        try:
            stream.write(data)
            stream.close()
            pending.replace(path)
        finally:
            pending.unlink(missing_ok=True)


def generate(runtime, gen, image):
    directories = (runtime / "tools", runtime / "pcrecomp/tools")
    signature = hashlib.sha256(EXPECTED.encode())
    for path in sorted(p for directory in directories for p in directory.rglob("*.py")):
        signature.update(bytes.fromhex(digest(path)))
    signature = signature.hexdigest()
    marker = gen / "verified-input.txt"
    if marker.is_file() and marker.read_text() == signature and (gen / "recomp_imports.h").is_file():
        return
    gen.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="lift-", dir=gen.parent) as directory:
        work = Path(directory)
        prepared = work / "hod4M.elf"
        prepared.write_bytes(image)
        staged = work / "generated"
        run([sys.executable, "-m", "tools", "recomp", prepared, staged], cwd=runtime)
        if not (staged / "recomp_imports.h").is_file():
            raise ValueError("The recompiler did not generate the required import table.")
        (staged / marker.name).write_text(signature)
        if gen.exists():
            if not marker.is_file():
                raise ValueError(f"Unrecognised generated code directory: {gen}")
            gen.rename(work / "previous")
        staged.rename(gen)


def generate_gl(runtime, gen):
    with tempfile.TemporaryDirectory(prefix="gl-", dir=gen.parent) as directory:
        work = Path(directory)
        output = work / "recomp_gl_thunks.c"
        exports = work / "gl.exports"
        libgl = subprocess.check_output(["gcc", "-print-file-name=libGL.so"], text=True).strip()
        if not Path(libgl).is_file():
            raise ValueError("Install the OpenGL development library (libGL.so).")
        symbols = subprocess.check_output(["nm", "-D", "--defined-only", libgl], text=True)
        exports.write_text("\n".join(line.split()[-1].split("@")[0] for line in symbols.splitlines() if line.strip()))
        with output.open("w") as stream:
            run([sys.executable, runtime / "tools/gen_gl_thunks.py", "--exports", exports, gen / "recomp_imports.h",
                 "/usr/include/GL/gl.h", "/usr/include/GL/glext.h"], stdout=stream)
        code = output.read_text()
        code = code.replace('#include "arbprog.h"',
                            '#include "arbprog.h"\n' + (ROOT / "tools/gl-enhancements.h").read_text())
        overrides = json.loads((ROOT / "tools/gl-overrides.json").read_text())
        for name, body in overrides.items():
            code, count = re.subn(r"static void th_" + name + r"\(CPU \*c\)\n\{.*?\n\}",
                                  lambda _: body, code, count=1, flags=re.S)
            if count != 1:
                raise ValueError("OpenGL wrapper generation changed: " + name)
        thunks = gen / output.name
        if not thunks.is_file() or thunks.read_text() != code:
            replace_file(thunks, code.encode())


def install_data(out, dump, layout, image):
    target = out / "game/disk0"
    if not target.exists():
        target.parent.mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(prefix="data-", dir=target.parent) as directory:
            staged = Path(directory) / "disk0"
            (staged / "elf").mkdir(parents=True)
            for name in ("fs", "drv"):
                shutil.copytree(dump / layout[name], staged / name)
            staged.rename(target)
    if not all((target / name).is_dir() for name in ("elf", "fs", "drv")):
        raise ValueError("The installation's disk0 directory is incomplete. Use a fresh output directory.")
    replace_file(target / "elf/hod4M.elf", image)
    config = target / "elf/lindbergh.ini"
    if not config.exists():
        text = (ROOT / "ui/lindbergh.ini").read_text()
        text = re.sub(r"(?m)^(width|height|fullscreen|aa)\s*=.*$",
                      lambda match: match[1] + " = " +
                      {"width": "1280", "height": "720", "fullscreen": "0", "aa": "0"}[match[1]], text)
        text += "\n# Use SDL gamepad aiming and cabinet buttons\ngamepad = 0\n"
        replace_file(config, text.encode())


def main():
    if not sys.platform.startswith("linux") or os.uname().machine != "x86_64":
        raise ValueError("This builder targets x86-64 Linux.")
    import fcntl

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--dump", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--jobs", type=int, default=0)
    parser.add_argument("--validate-only", action="store_true")
    args = parser.parse_args()
    dump, layout = find_dump(args.dump)
    out = args.output.resolve()
    if any(out == path or out in path.parents or path in out.parents for path in (ROOT, dump)):
        raise ValueError("Choose an output directory outside this repository and the original dump.")
    image, source_hash = prepare_elf(dump / layout["elf"], dump / layout["hd_elf"])
    print(f"Verified HOTD4 Rev A dump: {dump}", flush=True)
    if args.validate_only:
        return

    for tool in ("gcc", "cmake", "ninja", "nm"):
        if not shutil.which(tool):
            raise ValueError(f"{tool} is required. See the Linux setup instructions.")
    out.mkdir(parents=True, exist_ok=True)
    with (out / ".hotd4-linux.lock").open("a") as lock:
        try:
            fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except BlockingIOError:
            raise ValueError("Another HOTD4 build or game is using this installation.") from None
        source = ROOT / "source"
        runtime = source / "lindberghrecomp"
        work = out / ".build"
        generated = work / "games"
        gen = generated / "hotd4/generated"
        generate(runtime, gen, image)
        generate_gl(runtime, gen)
        # A later release may be extracted to a different source folder.
        source_id = hashlib.sha256(os.fsencode(source)).hexdigest()[:12]
        build = work / f"cmake-{source_id}"
        run(["cmake", "-S", source, "-B", build, "-G", "Ninja", "-DCMAKE_BUILD_TYPE=Release",
             "-DCMAKE_C_COMPILER=gcc", "-DCMAKE_C_FLAGS_RELEASE=", "-DLINDBERGH_GAMES=hotd4",
             "-DLINDBERGH_OPENXR=OFF", "-DLINDBERGH_RENDERER=OPENGL",
             f"-DLINDBERGH_GENERATED_ROOT={generated}"])
        run(["cmake", "--build", build, "--target", "hotd4", "--parallel", build_jobs(args.jobs)])
        install_data(out, dump, layout, image)
        files = {out / "hotd4": build / "hotd4", out / "Play HOTD4": ROOT / "tools/play_linux.py"}
        for to, origin in files.items():
            replace_file(to, origin.read_bytes())
            to.chmod(0o755)
        replace_file(out / "linux-build.json", (json.dumps({
            "prepared_sha256": EXPECTED,
            "original_sha256": source_hash,
        }, indent=2) + "\n").encode())
    print(f"Build complete. Start: {out / 'Play HOTD4'}", flush=True)


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        sys.exit(f"HOTD4 setup: {error}")
