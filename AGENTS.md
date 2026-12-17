# CardMesh: agent instructions

Guidance for any coding agent (Claude Code, Codex, OpenCode, or a human)
working on this repository. This supersedes the old "Notes for AI Coding
Assistants" section that used to live in `README.md`.

## What it is

A keyboard-first client for **MeshMonitor**, **Meshtastic**, and **MeshCore**,
built for the M5Stack CardputerZero (320×170 display, chiclet keyboard,
optional Cap-LoRa-1262 LoRa hat). C++17, LVGL, CMake.

## Where things are

- [`README.md`](README.md) — current, accurate project overview.
- [`CHANGELOG.md`](CHANGELOG.md) — what actually shipped, release by release. Treat this as the source of truth for project history, not `docs/SPEC.md`.
- [`docs/SPEC.md`](docs/SPEC.md) — the *original* design/planning document (pre-`v0.1.0`), written in aspirational "should" language. Useful for background and unimplemented future ideas; **not** a description of current behavior.
- [`docs/DEVICE_BUILD.md`](docs/DEVICE_BUILD.md) — what's been verified on real hardware vs. assumed/simulated.
- [`docs/HELTEC_V4_PARITY_MATRIX.md`](docs/HELTEC_V4_PARITY_MATRIX.md) — feature parity tracking against a real Heltec V4 running Meshtastic/MeshCore and their Android apps; the standing bar new features are measured against.
- [`CONTRIBUTING.md`](CONTRIBUTING.md) / [`SECURITY.md`](SECURITY.md) / [`CODE_OF_CONDUCT.md`](CODE_OF_CONDUCT.md) — community/process policies.

## Current layout

```text
src/
  main.cpp, ui_main.cpp   entry points (host CLI build and device UI build)
  api/                    MeshMonitorClient, HttpClient
  hardware/               real device status (battery, wifi, bluetooth, etc.)
  lora/                   SX1262 radio HAL (Cap-LoRa-1262 only)
  map/                    offline-capable OpenStreetMap tile cache/fetcher
  mesh/                   protocol-level helpers (LoRa regions, modem presets, device role/relay)
  models/                 typed models parsed from MeshMonitor JSON
  storage/                Settings, SQLite Database
  ui/                     LVGL screens + per-protocol workers (MeshtasticWorker,
                          MeshCoreWorker, NetworkWorker), MapModel, HomeScreen, etc.
  update/                 GitHub-Releases-based self-update
tests/                    host-only unit tests (ctest), one file per concern
tools/screenshot/         renders real UI code natively on the host for screenshots —
                          see its own build.py; not a mockup, see its main.cpp's header comment
docs/                     see "Where things are" above
```

This has grown considerably since the original plan in `docs/SPEC.md`'s
"Suggested Project Structure" — check the directories above, not that file,
for where to actually put new code.

## Architecture rules (still current)

- The UI never performs raw HTTP requests directly, and never parses raw
  MeshMonitor JSON inside a screen — that goes through `src/api/` and
  `src/models/`.
- Only one direct-radio protocol (Meshtastic or MeshCore) is active at a
  time; they share the single physical LoRa hat. MeshMonitor-relay mode
  needs no hat at all.
- Never fabricate a value the backend didn't provide (missing RSSI/SNR/
  battery/position, etc.) — leave it unset/optional rather than defaulting
  to `0` or blank.
- Background network/radio I/O runs off the UI thread; the LVGL UI thread
  must never block on it.
- Don't claim hardware support or test results that weren't actually
  verified — say plainly what's confirmed (see `docs/DEVICE_BUILD.md`) vs.
  assumed.

## Build & test

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

ARM64 device build (cross-compiled, needs a sysroot — see
`docs/DEVICE_BUILD.md`):

```bash
python3 scripts/build_arm64.py <path-to-sysroot>/root
```

Screenshot tool (renders real UI code on the host, used for README/AppStore
images):

```bash
python3 tools/screenshot/build.py
./tools/screenshot/build/screenshot <scenario> out.raw
python3 tools/screenshot/raw_to_png.py out.raw out.png
```

## Releases

Tagging and publishing a GitHub release, and submitting a build to the
CardputerZero Developer Center (`https://dev.cardputer.cc/`), both need the
repo owner's explicit go-ahead — don't do either on your own initiative.
