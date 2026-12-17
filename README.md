> [!WARNING]
> **CardMesh is under active development** and not yet stable, features and config may still change. Give the repo a **Star** and **Watch** it to get notified when a new release lands.

<p align="center">
  <img src="assets/branding/logo.png" alt="CardMesh" width="620">
</p>

<h1 align="center">CardMesh</h1>

<p align="center">
  <strong>Your pocket console for the mesh.</strong>
</p>

<p align="center">
  <a href="https://github.com/maxhayim/CardMesh">
    <img src="https://img.shields.io/badge/GitHub-maxhayim%2FCardMesh-181717?logo=github&logoColor=white" alt="GitHub Repository">
  </a>
</p>

<p align="center">
  <strong>🥇 The first client built for the M5Stack CardputerZero targeting all three major mesh ecosystems — MeshMonitor, Meshtastic, and MeshCore.</strong>
</p>

**CardMesh** is a keyboard-first pocket client for **MeshMonitor**, **Meshtastic**, and **MeshCore**, built for the M5Stack CardputerZero.

It talks to the mesh two ways: relayed through a MeshMonitor server (any of MeshMonitor's sources — Meshtastic, MeshCore, or MQTT, all server-side), or directly over the CardputerZero's onboard **Cap-LoRa-1262** hat (no MeshMonitor server needed). Only one direct protocol can be active at a time, since Meshtastic and MeshCore share the single physical radio.

> **MeshMonitor does the heavy lifting. CardMesh puts the mesh in your hand.**

---

## Project Status

**Latest release:** [`v0.3.23`](https://github.com/maxhayim/CardMesh/releases/tag/v0.3.23) — see [`CHANGELOG.md`](CHANGELOG.md) for full release history.

**Shipped today, across all three backends:**

- MeshMonitor-relay client (REST API v1, multi-source) — channel and direct messages, node browsing, map.
- Direct Meshtastic and direct MeshCore over the Cap-LoRa-1262 hat (one at a time) — channel/direct messaging, node browsing with position, multi-channel management.
- **Device role** (Client / Router / Repeater) shared by both direct backends, with real flood-relay logic (hop-limit/path handling, dedup, randomized collision-avoidance delay) — not a placeholder.
- A shared **Map** screen (real OpenStreetMap tiles) showing node positions from all three sources at once.
- Self-update: checks GitHub Releases on startup (or on demand) and can install a newer `.deb`.

**What's confirmed vs. not on real hardware:** this repository cross-compiles cleanly for arm64 and the real UI code renders correctly under the host-native screenshot tool and the desktop LVGL simulator. See [`docs/DEVICE_BUILD.md`](docs/DEVICE_BUILD.md) for exactly what has and hasn't been exercised on physical CardputerZero hardware — don't assume everything below it has been.

**Repository:** `maxhayim/CardMesh` (public, renamed from `cardmeshformeshmonitor` — old links redirect)

Licensing is [MIT](LICENSE). See [`CONTRIBUTING.md`](CONTRIBUTING.md) for how to contribute, [`AGENTS.md`](AGENTS.md) for architecture/conventions (including for AI coding agents), and [`CODE_OF_CONDUCT.md`](CODE_OF_CONDUCT.md) / [`SECURITY.md`](SECURITY.md) for the rest of the project's community policies.

> **Looking for the original design/planning document** (the project's pre-`v0.1.0` vision, full API spec, UI mockups, and still-unbuilt future ideas like Field Mode, traceroute, and canned messages)? See [`docs/SPEC.md`](docs/SPEC.md). It's written in aspirational "should" language and kept for historical/contributor context — it does not describe current behavior.

---

## Product Name

**Full Name:** CardMesh
**Short Name:** CardMesh
**Package Name:** `cardmesh`
**Executable:** `cardmesh`
**Target Platform:** M5Stack CardputerZero (320×170 display)
**Backends:** MeshMonitor REST API v1; direct Meshtastic and MeshCore via the onboard LoRa hat (one at a time — they share the single physical radio)
**Supported LoRa hat:** M5Stack Cap-LoRa-1262 (SX1262) only — no other hat is supported, detected, or auto-negotiated

---

## Architecture

```text
Meshtastic / MeshCore / MQTT
           │
           ▼
      MeshMonitor
           │
    REST API v1 / HTTPS
           │
           ▼
       CardMesh
           │
           ▼
    CardputerZero
```

A second, direct path uses the CardputerZero's onboard LoRa hat, so CardMesh can talk to Meshtastic and MeshCore nodes locally without requiring a MeshMonitor server at all:

```text
                 MeshMonitor REST API v1 / HTTPS
                              │
Meshtastic / MeshCore ──MQTT─┤
       │                     ▼
       │                 CardMesh ──► CardputerZero
       │                     ▲
       └── CardputerZero LoRa hat (direct -- one protocol at a time)
```

MeshMonitor remains responsible for radio/Meshtastic/MeshCore/MQTT connectivity, message storage, node databases, telemetry, traceroutes, multiple sources, network history, and server-side persistence. CardMesh is a lightweight remote client optimized specifically for the CardputerZero — it should consume functionality MeshMonitor already performs well, not reproduce MeshMonitor's entire web interface.

---

## Screenshots

AppStore screenshots are captured at the CardputerZero's native resolution (320×170). All screenshots below are host-rendered from the real screen code (`tools/screenshot/`) — not mockups, but also not captures from real CardputerZero hardware or the online emulator. The map is a real OpenStreetMap tile fetch (mock is only the node positions). Settings screens use placeholder names, not a real device's configuration. See [`docs/DEVICE_BUILD.md`](docs/DEVICE_BUILD.md) for what this does and doesn't confirm.

<p align="center">
  <img src="screenshots/home.png" alt="CardMesh Home screen, icon grid" width="320">
  &nbsp;&nbsp;
  <img src="screenshots/dashboard.png" alt="CardMesh Dashboard, connected" width="320">
  &nbsp;&nbsp;
  <img src="screenshots/dashboard-offline.png" alt="CardMesh Dashboard, server unreachable" width="320">
  &nbsp;&nbsp;
  <img src="screenshots/map.png" alt="CardMesh Map screen with node markers" width="320">
</p>

<p align="center">
  <img src="screenshots/meshtastic-chat.png" alt="CardMesh Meshtastic direct chat" width="320">
  &nbsp;&nbsp;
  <img src="screenshots/meshtastic-channels.png" alt="CardMesh Meshtastic channels view" width="320">
  &nbsp;&nbsp;
  <img src="screenshots/meshtastic-nodes.png" alt="CardMesh Meshtastic nodes view" width="320">
</p>

<p align="center">
  <img src="screenshots/meshcore-chat.png" alt="CardMesh MeshCore direct chat" width="320">
  &nbsp;&nbsp;
  <img src="screenshots/meshcore-nodes.png" alt="CardMesh MeshCore nodes view" width="320">
  &nbsp;&nbsp;
  <img src="screenshots/meshmonitor-chat.png" alt="CardMesh MeshMonitor remote chat" width="320">
</p>

<p align="center">
  <img src="screenshots/settings.png" alt="CardMesh General settings" width="320">
  &nbsp;&nbsp;
  <img src="screenshots/settings-meshtastic.png" alt="CardMesh Meshtastic settings, including device role" width="320">
  &nbsp;&nbsp;
  <img src="screenshots/settings-meshcore.png" alt="CardMesh MeshCore settings" width="320">
</p>

---

## Keyboard Controls

The CardputerZero's chiclet keyboard has no dedicated arrow keys at all (confirmed against the device's own key-spec docs) — `Z`/`X`/`C`/`F` act as Left/Down/Right/Up directly, matching the hardware's own recommendation for non-text-input use. Real `KEY_UP`/`DOWN`/`LEFT`/`RIGHT` are also accepted, should any other input source send them.

```text
Home (icon grid):
  Z/X/C/F  Move tile selection
  Enter    Open the highlighted tile (Meshtastic/MeshCore/MeshMonitor/Settings)
  S        Settings

Dashboard:
  R        Refresh
  M        Open Map
  T        Open MeshMonitor-relayed messages ("Text")
  K        Open direct MeshCore chat ("Kore")
  S        Settings
  Q        Quit
  fn+K     Jump to the Home icon grid (works from any screen)

Map:
  Z/X/C/F  Pan
  +/-      Zoom
  B/Esc    Back to Dashboard
  Q        Quit

Direct Meshtastic / MeshCore chat:
  Enter    Compose a message
  Z/C      Cycle channel
  B/Esc    Back (to Home or Dashboard, whichever is set as home)

Settings:
  F/X      Move selection
  Enter    Edit the field, or flip a toggle
  B/Esc    Back
```

### Software updates

CardMesh checks GitHub Releases for a newer `*_arm64.deb` build on startup (toggle with `A`; checking on demand with `U` always works regardless of the toggle). Pressing `U` again once an update is found downloads it and runs `dpkg -i`.

**Not yet verified on real hardware:** installing assumes the running process can run `dpkg -i` (e.g. runs as root, as is common on single-user embedded Linux devices). If that assumption is wrong, `U` will report the downloaded `.deb`'s path instead so it can be installed manually with `sudo dpkg -i <path>` — see `src/update/UpdateInstaller.h`.

---

## Build & Test

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

See [`AGENTS.md`](AGENTS.md) for the ARM64 cross-build command and the screenshot tool, and [`docs/DEVICE_BUILD.md`](docs/DEVICE_BUILD.md) for the full device-build/release pipeline (online emulator, `.deb` packaging, CardputerZero Developer Center submission).

---

## Further Reading

- [`CHANGELOG.md`](CHANGELOG.md) — release-by-release history (source of truth for "what's actually shipped").
- [`docs/HELTEC_V4_PARITY_MATRIX.md`](docs/HELTEC_V4_PARITY_MATRIX.md) — feature parity tracking against a real Heltec V4 running Meshtastic/MeshCore and their Android apps.
- [`docs/DEVICE_BUILD.md`](docs/DEVICE_BUILD.md) — what's verified on real hardware vs. simulated/assumed.
- [`docs/SPEC.md`](docs/SPEC.md) — the original design/planning document and still-unbuilt future ideas.
- [`AGENTS.md`](AGENTS.md) — current architecture/conventions for contributors and AI coding agents.

---

## License

This project is licensed under the MIT License.

See the [LICENSE](LICENSE) file for details.
Full license text: https://opensource.org/licenses/MIT

---

## Contributing

Pull requests are welcome. Open an issue first to discuss ideas or report bugs. See [`CONTRIBUTING.md`](CONTRIBUTING.md) for the process, code style, and PR checklist.

---

## Acknowledgments

* MeshMonitor built by [Yeraze](https://github.com/Yeraze)

Discover other Community Add-ons for MeshMonitor: https://meshmonitor.org/add-ons/
