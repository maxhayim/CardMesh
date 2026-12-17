#!/usr/bin/env python3
"""Builds the screenshot tool natively (host macOS/Linux, no cross-compiler
needed) -- see docs/DEVICE_BUILD.md for why this tool exists.

Usage: python3 tools/screenshot/build.py
"""
import glob
import os
import subprocess

REPO_ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
TOOL_DIR = os.path.join(REPO_ROOT, "tools", "screenshot")
OUT_DIR = os.path.join(TOOL_DIR, "build")
OBJ_DIR = os.path.join(OUT_DIR, "obj")

INCLUDES = [
    TOOL_DIR,  # tools/screenshot/lv_conf.h must win over src/ui/lv_conf.h
    os.path.join(REPO_ROOT, "src"),
    os.path.join(REPO_ROOT, "src", "ui"),
    os.path.join(REPO_ROOT, "third_party"),
    os.path.join(REPO_ROOT, "third_party", "lvgl"),
]


def compile_unit(src, is_cpp, defines=None):
    rel = os.path.relpath(src, REPO_ROOT)
    obj = os.path.join(OBJ_DIR, rel.replace(os.sep, "_") + ".o")
    os.makedirs(os.path.dirname(obj), exist_ok=True)

    cmd = ["c++" if is_cpp else "cc", "-c", src, "-o", obj, "-O1"]
    for inc in INCLUDES:
        cmd += ["-I", inc]
    for define in defines or []:
        cmd += ["-D", define]
    cmd += ["-std=c++17"] if is_cpp else ["-std=gnu11", "-Wno-implicit-function-declaration"]

    print(("CXX " if is_cpp else "CC  ") + rel)
    subprocess.run(cmd, check=True)
    return obj


def main():
    os.makedirs(OUT_DIR, exist_ok=True)

    cpp_sources = [
        os.path.join(TOOL_DIR, "main.cpp"),
        os.path.join(REPO_ROOT, "src", "ui", "DashboardScreen.cpp"),
        os.path.join(REPO_ROOT, "src", "ui", "MapScreen.cpp"),
        os.path.join(REPO_ROOT, "src", "ui", "HomeScreen.cpp"),
        os.path.join(REPO_ROOT, "src", "ui", "Footer.cpp"),
        os.path.join(REPO_ROOT, "src", "ui", "PagedHeader.cpp"),
        os.path.join(REPO_ROOT, "src", "ui", "StatusRow.cpp"),
        os.path.join(REPO_ROOT, "src", "ui", "LoraMessagesScreen.cpp"),
        os.path.join(REPO_ROOT, "src", "ui", "MeshCoreMessagesScreen.cpp"),
        os.path.join(REPO_ROOT, "src", "ui", "MeshMonitorMessagesScreen.cpp"),
        os.path.join(REPO_ROOT, "src", "ui", "SettingsScreen.cpp"),
        os.path.join(REPO_ROOT, "src", "ui", "EmojiFont.cpp"),
        os.path.join(REPO_ROOT, "src", "hardware", "HardwareStatus.cpp"),
        os.path.join(REPO_ROOT, "src", "api", "HttpClient.cpp"),
        os.path.join(REPO_ROOT, "src", "map", "TileCache.cpp"),
        os.path.join(REPO_ROOT, "src", "map", "TileFetcher.cpp"),
        os.path.join(REPO_ROOT, "src", "mesh", "LoraRegions.cpp"),
        os.path.join(REPO_ROOT, "src", "mesh", "ModemPresets.cpp"),
        os.path.join(REPO_ROOT, "src", "mesh", "DeviceRole.cpp"),
    ]
    lvgl_sources = sorted(
        glob.glob(os.path.join(REPO_ROOT, "third_party", "lvgl", "src", "**", "*.c"), recursive=True)
    )

    # main.cpp defaults CARDMESH_LOGO_DIR (see HomeScreen.cpp::logoDir()) to
    # this repo's real logo assets if the env var isn't already set, so the
    # Home screen screenshot shows the real Meshtastic/MeshCore/MeshMonitor
    # logos instead of silently blank tiles (there's no install tree on the
    # host the way there is on-device, where logoDir() finds them fine).
    logo_dir = os.path.join(REPO_ROOT, "assets", "branding", "logos")
    main_defines = [f'CARDMESH_LOGO_DIR_DEFAULT="{logo_dir}"']

    objects = [compile_unit(cpp_sources[0], is_cpp=True, defines=main_defines)]
    objects += [compile_unit(s, is_cpp=True) for s in cpp_sources[1:]]
    objects += [compile_unit(s, is_cpp=False) for s in lvgl_sources]

    binary = os.path.join(OUT_DIR, "screenshot")
    subprocess.run(["c++", "-O1", "-o", binary, *objects, "-lcurl"], check=True)
    print(f"\nBuilt: {binary}")


if __name__ == "__main__":
    main()
