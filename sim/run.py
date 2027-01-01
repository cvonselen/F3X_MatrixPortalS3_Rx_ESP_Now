#!/usr/bin/env python3
"""Build and run the real-time LED matrix simulator.

Usage: python sim/run.py [--port COM6] [--replay FILE] [--full-colour] [--scale N] ...
(all options are passed to sim/live.py; see --help there)

Compiles src/display.cpp, src/protocol_v2.cpp, src/pilots.cpp and Adafruit_GFX against the
shims in sim/shim into a shared library, then opens a pygame window driven by the packets the
device prints on its serial port. Sets up sim/.venv with pygame, pyserial and numpy, and with
ziglang (a bundled C compiler) when no g++/clang++ is installed.
"""
import glob
import os
import shutil
import subprocess
import sys

SIM = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(SIM)
BUILD = os.path.join(SIM, "build")
VENV = os.path.join(SIM, ".venv")
IS_WIN = os.name == "nt"
LIB = os.path.join(BUILD, "f3x_sim.dll" if IS_WIN else "f3x_sim.so")


def venv_python():
    py = os.path.join(VENV, "Scripts" if IS_WIN else "bin", "python.exe" if IS_WIN else "python")
    if not os.path.exists(py):
        print("Creating sim/.venv ...")
        subprocess.check_call([sys.executable, "-m", "venv", VENV])
    return py


def ensure_packages(py, need_zig):
    required = ["pygame", "serial", "numpy"] + (["ziglang"] if need_zig else [])
    probe = "import " + ", ".join(required)
    if subprocess.call([py, "-c", probe], stderr=subprocess.DEVNULL) == 0:
        return
    pip_names = {"serial": "pyserial"}
    names = [pip_names.get(r, r) for r in required]
    print("Installing", ", ".join(names), "into sim/.venv ...")
    subprocess.check_call([py, "-m", "pip", "install", "--quiet"] + names)


def find_native_compiler():
    for name in ("g++", "clang++"):
        path = shutil.which(name)
        if path:
            return path
    return None


def find_lib(name):
    hits = glob.glob(os.path.join(ROOT, ".pio", "libdeps", "*", name))
    if not hits:
        sys.exit(f"{name} not found in .pio/libdeps; run `pio pkg install` first.")
    return hits[0]


def sources():
    return [
        os.path.join(SIM, "sim_api.cpp"),
        os.path.join(ROOT, "src", "display.cpp"),
        os.path.join(ROOT, "src", "protocol_v2.cpp"),
        os.path.join(ROOT, "src", "pilots.cpp"),
    ]


def needs_build():
    if not os.path.exists(LIB):
        return True
    built = os.path.getmtime(LIB)
    watched = (
        sources()
        + glob.glob(os.path.join(SIM, "shim", "*.h"))
        + glob.glob(os.path.join(ROOT, "src", "*.h"))
        + glob.glob(os.path.join(ROOT, "fonts", "*.h"))
        + [os.path.abspath(__file__)]
    )
    return any(os.path.getmtime(p) > built for p in watched)


def build(py, native):
    if not needs_build():
        return
    gfx = find_lib("Adafruit GFX Library")
    json_src = os.path.join(find_lib("ArduinoJson"), "src")
    os.makedirs(BUILD, exist_ok=True)

    if native:
        compiler, extra = [native], ["-fPIC"]
    else:
        # zig is driven as a C compiler so libc++ need not be built
        compiler = [py, "-m", "ziglang", "cc"]
        extra = ["-DSIM_NO_STDLIB", "-fno-threadsafe-statics"]

    cmd = (
        compiler
        + extra
        + [
            "-shared", "-std=c++17", "-O1", "-fno-exceptions", "-fno-rtti",
            "-DARDUINO=100",
            "-DARDUINOJSON_ENABLE_STD_STREAM=0", "-DARDUINOJSON_ENABLE_STD_STRING=0",
            "-DARDUINOJSON_ENABLE_STRING_VIEW=0", "-DARDUINOJSON_ENABLE_ARDUINO_STRING=0",
            "-DARDUINOJSON_ENABLE_ARDUINO_STREAM=0", "-DARDUINOJSON_ENABLE_ARDUINO_PRINT=0",
            "-DARDUINOJSON_ENABLE_PROGMEM=0",
            "-I" + os.path.join(SIM, "shim"), "-I" + gfx, "-I" + json_src,
            "-x", "c++",
        ]
        + sources()
        + [os.path.join(gfx, "Adafruit_GFX.cpp"), "-o", LIB]
    )
    print("Building simulator library (the first build with zig can take several minutes) ...")
    subprocess.check_call(cmd)


def main():
    native = find_native_compiler()
    py = venv_python()
    ensure_packages(py, need_zig=native is None)
    build(py, native)
    sys.exit(subprocess.call([py, os.path.join(SIM, "live.py"), "--lib", LIB] + sys.argv[1:]))


if __name__ == "__main__":
    main()
