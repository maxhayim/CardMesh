# Changelog

All notable changes to CardMesh will be documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.0.0/).

## [Unreleased]

## [0.3.23] - 2026-12-17

### Fixed (0.3.23)

- `LoraMessagesScreen` and `MeshCoreMessagesScreen` only updated their
  "STARTING"/"READY" radio-status label from inside their Chat view's
  refresh path. Opening straight into Channels or Nodes (e.g. right after
  switching tabs) left the label stuck on "STARTING" forever, even once
  the radio was actually ready, until the user happened to visit Chat.
  Found while regenerating screenshots for this release. The status label
  now updates on every `refresh()` regardless of which view is showing.
- `MeshCoreMessagesScreen`'s Nodes view never rendered the `[pos]` badge
  for senders with a known position (`MeshCoreNodeEntry::hasPosition`,
  added in v0.3.21) -- the field was populated but nothing displayed it.
  Now mirrors `LoraMessagesScreen`'s existing `[pos]` badge.

### Changed (0.3.23)

- Refreshed every app screenshot in `screenshots/` and
  `assets/branding/screenshots/` to reflect the current UI (device role,
  MeshCore channels/position, the fixes above) instead of the stale
  v0.1.0-era set. Screenshot fixtures (`tools/screenshot/main.cpp`) no
  longer use the developer's real name/device name as placeholder data,
  and the Settings screenshot's version string is now read from
  `Version.h` instead of a hand-typed literal that had drifted stale.

## [0.3.22] - 2026-12-17

### Added (0.3.22)

- **MeshCore position now feeds the shared map**: a sender's advertised
  lat/lon (already decoded since v0.3.21) is pushed into `MapModel` as a
  new `MapNodeSource::DirectMeshCore`, so `MapScreen` shows both direct
  Meshtastic and direct MeshCore nodes alongside MeshMonitor's.

### Fixed (0.3.22)

- CI's `Release` workflow has been failing on every tagged release since
  at least v0.3.8 (confirmed via run history) with "Resource not
  accessible by integration" when attaching its build artifact to the
  GitHub release -- missing `permissions: contents: write`, so it
  inherited the repo's read-only default token permissions. This never
  blocked real releases (the arm64 `.deb` users actually install is built
  and uploaded manually each time), but the CI-produced x86_64 validation
  tarball had never once actually landed on a release page.

### Resolved as out of scope (0.3.22)

- **MeshCore telemetry**: verified against `meshcore-dev/MeshCore`'s
  actual source this round. The wire format (`PAYLOAD_TYPE_REQ`/
  `PAYLOAD_TYPE_RESPONSE`, Cayenne LPP) turned out to reuse the same
  per-contact encryption CardMesh already has for direct text, so that
  part was never really the blocker. The real one: real firmware only
  answers a telemetry request from a sender already in that node's ACL,
  enrolled via a password-based admin/login handshake -- repeater/room-
  server firmware, not something a plain client node exposes or usefully
  queries peer-to-peer. This is the same category as remote
  administration, which the user confirmed is handled through MeshMonitor
  rather than CardMesh. See `docs/HELTEC_V4_PARITY_MATRIX.md`.

## [0.3.21] - 2026-12-16

### Added (0.3.21)

- **Device role** (`deviceRole`, Meshtastic tab -- shared by both direct
  backends): Client (default, unchanged behavior), Router, or Repeater.
  Router/Repeater now actually relay other nodes' packets instead of only
  ever sending this device's own traffic -- real flood routing: decrements
  Meshtastic's hop limit (or appends a hop to MeshCore's path) and
  rebroadcasts, with a dedup cache so the same packet isn't relayed twice
  and a short randomized delay before transmitting, same as real
  firmware's collision-avoidance window. Meshtastic's NodeInfo broadcast
  now also reports the real role value (Config.DeviceConfig.Role wire
  format) so other Meshtastic apps show it correctly. This was previously
  deferred: CardMesh had no relay logic at all, so a role setting would
  have had nothing real to control.
- **MeshCore fixed-position broadcast and receive**: rides along in the
  existing identity advert (`ADV_LATLON_MASK`), using the same manually-
  entered `fixedLatitude`/`fixedLongitude` as Meshtastic's side -- one
  physical device, one location. Also now decodes other MeshCore nodes'
  advertised position (and shows it in the Nodes view) where previously
  incoming adverts were ignored entirely.
- **MeshCore group channel management**: `cardmesh --meshcore-channel
  add|remove|list` manages additional known channels beyond the
  always-known "Public" one (manual entry only -- there's no MeshMonitor-
  equivalent server to pull MeshCore channel keys from). The existing
  channel-cycling UI already supported more than one channel; it just had
  nothing but "Public" to switch to until now.

### Known gaps carried forward

- MeshCore has no hop-limit field in its own packet format (it uses
  path-length-based routing instead, which Router/Repeater now correctly
  relay against) and no telemetry support -- MeshCore's real telemetry
  protocol is a REQ/RESPONSE exchange with Cayenne LPP-encoded data, which
  would need independent verification against real firmware before
  shipping; not attempted this round to avoid guessing at an unverified
  wire format.
- Remote administration and most Meshtastic modules remain unimplemented.

## [0.3.20] - 2026-12-16

Catches up the changelog for everything built since 0.3.12 -- several
versions bumped in dev without their own release.

### Added (0.3.20)

- **Meshtastic direct (1:1) messaging**: `MeshtasticWorker::sendDirectText`
  addresses a packet to one node instead of broadcast, reusing the current
  channel's own PSK (no new contact/key-exchange system, unlike MeshCore's
  DMs). The Nodes view is now a real picker (F/X moves, Enter starts a DM to
  the highlighted node); direct messages show inline in the normal chat log
  tagged `(DM)`/`>> DM !xxxxxxxx:` rather than a separate thread.
- **Hop limit as a real Setting** (`hopLimit`, Meshtastic tab): previously
  hardcoded to 3 on every send.
- **MeshCore now respects the LoRa region setting** instead of always using
  the US/Canada preset, for the regions with a real documented MeshCore
  preset (US, EU 433/868, Thailand, Brazil; Singapore923/Indonesia maps to
  the Thailand preset as the nearest real match, not an official entry).
  Every other region still falls back to US/Canada, unchanged from before --
  not a guess at values that were never real. Fixes GitHub issue #6 for
  real, correcting an earlier comment there that claimed this already
  worked.
- **Fixed/manual position broadcasting** (`fixedPositionEnabled`,
  `fixedLatitude`, `fixedLongitude`): this hardware has no GPS, so this
  mirrors real Meshtastic's "Fixed Position" mode -- a manually-entered
  lat/lon broadcast on the same cadence as NodeInfo, off by default.
- **Device telemetry send/receive on direct Meshtastic**: broadcasts this
  device's own battery percentage (real reading, omitted if unavailable --
  never fabricated) and process uptime every 30 minutes; decodes the same
  from other nodes and shows battery % in the Nodes view.
- **Per-protocol enable/disable** (`meshtasticEnabled`, `meshCoreEnabled`)
  and **MeshCore auto-advert toggle** (`meshCoreAutoAdvert`): dims the
  Home tile and blocks entry while a protocol is disabled.

### Fixed (0.3.20)

- **Settings screen didn't scroll past the visible rows** (GitHub issue #7):
  `updateSelectionHighlight()` now calls `lv_obj_scroll_to_view()`.
- **Washed-out pale panel behind some Settings rows** (also issue #7):
  LVGL's default list-text background is now forced transparent everywhere,
  not just where something else happened to override it.
- **App didn't launch on a fresh install** (GitHub issue #5): the device
  binary required `~/.config/cardmesh/config.json` to already exist and
  exited immediately otherwise, with no visible error. Now falls back to
  defaults on first run.

### Known gaps carried forward

- **Device role** (CLIENT/ROUTER/REPEATER) is not implemented: CardMesh has
  no packet-relay/rebroadcast logic at all yet, so a role setting would have
  nothing real to control.
- **Remote administration and Meshtastic modules** (MQTT bridge, Store &
  Forward, Range Test, Canned Message, Neighbor Info, etc.) remain
  unimplemented -- the largest, most speculative pieces of the parity
  backlog.

## [0.3.12] - 2026-12-13

### Added (0.3.12)

- **`cardmesh --send <meshtastic|meshcore|both> <message>`**: a headless
  alternative to composing from the on-device chat screens, broadcasting on
  the direct-LoRa public channel(s) over a plain SSH session with no
  physical keyboard/screen interaction at all. Brings the radio up just
  long enough to transmit one message (confirmed by polling for the
  matching outgoing message entry the workers already record on a
  successful send), then shuts it back down. "both" sends on Meshtastic and
  MeshCore one after the other, since they share one physical radio.
- **MeshCore node identity (Ed25519 keypair + PAYLOAD_TYPE_ADVERT
  broadcast)**: CardMesh's MeshCore side previously had no real node
  identity at all -- only symmetric group-channel encryption -- so this
  device never showed up with a public key to any real MeshCore client
  inspecting it. Generates a 32-byte Ed25519 identity seed once (`/dev/urandom`,
  persisted as `settings.meshCoreIdentitySeedHex`) and broadcasts a
  protocol-accurate self-advert (pubkey + signed timestamp + app_data,
  matching meshcore-dev/MeshCore's wire format exactly) on boot and every 15
  minutes, same cadence as Meshtastic's NodeInfo broadcast. The public key
  is readable via `cardmesh --get meshCorePublicKey` (hex-encoded, derived
  on the fly -- not a real stored field). Ed25519 and the SHA-512 it needs
  are both implemented from scratch over a generic modular big-integer
  layer (no external crypto library in this project, same approach as the
  existing SHA-256/AES) and cross-validated against Python's `cryptography`
  library across ~80 random seeds/messages during development;
  `tests/test_ed25519.cpp` commits a handful as fixed regression vectors.

## [0.3.11] - 2026-12-12

### Changed (0.3.11)

- **MeshCore now has its own separate device name**
  (`settings.meshCoreDeviceName`, `cardmesh --set meshCoreDeviceName=<name>`)
  instead of sharing v0.3.10's `ownerLongName` with Meshtastic's NodeInfo
  broadcast. The two direct backends are independently nameable even
  though they share one physical radio identity (`loraNodeNum`) -- asked
  for immediately after v0.3.10 shipped, since a shared name didn't fit a
  setup wanting distinct per-protocol names. Falls back to the original
  hardcoded `"MCMX CP0M5"` when unset, same as before. The on-device
  Settings screen's "Identity" section gained a third row, "Name
  (MeshCore)", and the Meshtastic rows are now labeled "(Meshtastic)" to
  make the split clear.

## [0.3.10] - 2026-12-12

### Added (0.3.10)

- **Owner name (shortName/longName), shared by direct Meshtastic and
  MeshCore**: configurable via `cardmesh --set ownerShortName=<name>` /
  `--set ownerLongName=<name>` (or the new on-device "Identity (Meshtastic
  + MeshCore)" Settings section). Meshtastic now sends a real NodeInfo
  (portnum 4) broadcast on boot and every 15 minutes
  (`MeshtasticWorker::sendNodeInfo`, `pb::UserMessage`/`encodeUser` in
  `src/mesh/Protobuf.h/.cpp`) instead of never announcing an owner name at
  all; MeshCore's previously-hardcoded `"MCMX CP0M5"` sender name is now
  configurable the same way (`MeshCoreWorker::deviceName()`). Both fall
  back to their original hardcoded defaults when unset. Values are
  validated against real Meshtastic's own User protobuf field limits
  (short name <=4 chars, long name <=40) and rejected with a clear error
  rather than silently truncated. Found while checking this device's own
  node identity after the v0.3.9 upgrade -- other nodes saw it with no
  name, only its hex ID.

## [0.3.9] - 2026-12-03

### Added (0.3.9)

- **CLI/remote settings editing**: `cardmesh --set <key>=<value>`,
  `--get <key>`, and `--list` (`src/storage/SettingsCli.h/.cpp`) -- a
  terminal/SSH alternative to the on-device Settings screen. Keys match
  the JSON field names already used in `~/.config/cardmesh/config.json`.
  Runs before the framebuffer/input device are opened, so it works over a
  plain headless SSH session. Rejects unknown keys and values that don't
  parse for their field's type (e.g. a typo'd modem preset name, or a
  non-integer port) with a clear error instead of silently falling back
  to a default. Raised by the user after asking whether settings could be
  changed remotely instead of walking the on-device Settings screen.

## [0.3.8] - 2026-12-02

### Added (0.3.8)

- **Tabbed in-screen navigation** for direct Meshtastic (Chat | Nodes |
  Chans) and MeshCore (Chat | Nodes): the existing 'L'/'N' view toggles
  now render as a visible tab strip with the active view highlighted in
  accent green, instead of only being discoverable via the footer's key
  badges. Purely presentational -- no new bindings, and still not a
  picker (this hardware has no pointer/focus input, see Footer.h).
  Addresses the top item in the competitor-feature backlog.
- The "Channel: X" label on both screens is now fixed-width with
  dot-truncation (`LV_LABEL_LONG_DOT`), so a long preset or custom
  channel name can't grow into and overlap the new tab strip.

## [0.3.7] - 2026-12-01

### Added (0.3.7)

- **Nodes view** for both direct Meshtastic and MeshCore (`N` key): a
  read-only list of every node/sender heard directly, with last-heard
  time and RSSI.
- **Channels view** for direct Meshtastic (`L` key): a read-only
  per-channel overview showing each known channel's last message and how
  long ago it arrived. MeshCore doesn't get this view -- it currently
  only supports one hardcoded channel, so an overview would be one row.
  Neither view is a picker; switching the active send channel is still
  only done via the existing Z/C cycle in Chat view.

### Fixed (0.3.7)

- **Direct Meshtastic's modem preset was hardcoded to MediumFast with no
  user control at all** -- channel name, PSK, and the literal radio
  params (bandwidth/spreading-factor/coding-rate) were all fixed, which
  matched the developer's own test network but meant anyone on a
  different network (i.e. almost everyone, since MediumFast isn't real
  Meshtastic's own default) couldn't use direct-LoRa at all. Reported via
  GitHub Discussion #69: "I still can't change the channels[,] default to
  longfast would also help." Added a full modem-preset table
  (`src/mesh/ModemPresets.h`, values verified against meshtastic/firmware's
  `MeshRadio.h::modemPresetToParams()`) and a Settings row to change it.
  **New installs now default to LongFast** (real Meshtastic's own
  default) instead of MediumFast.

## [0.3.6] - 2026-12-01

### Fixed (0.3.6)

- **Direct LoRa footer told users to press keys that don't exist.** The
  CardputerZero keyboard has no function-key row at all (confirmed in
  `src/ui/EvdevKeyboard.cpp`), but `LoraMessagesScreen`'s footer labeled
  Home/Ch-/Ch+/Write and Cancel/Send as "F1"-"F4" -- keys a user could
  never press. Reported via the CardMesh AppStore discussion: "in
  meshtastic I can't change from medium fast the F1 F2 F3 and F4 don't
  seem to work." The underlying actions (channel cycling, home/back,
  compose, cancel) all worked correctly; only the labels were wrong.
  Badges now name the real bound keys (`B`, `Z`, `C`, `Enter`, `Esc`).
  `src/ui/Footer.cpp`'s badge box also switches from a fixed width
  (sized for the old 2-char labels) to content-sized, since real key
  names vary more in length than "F1"-"F4" did.

## [0.3.5] - 2026-11-24

### Added (0.3.5)

- Worldwide LoRa region/frequency support for both the direct Meshtastic and
  MeshCore backends (`src/mesh/LoraRegions.h/.cpp`), selectable from
  Settings. Frequency tables sourced from the real Meshtastic firmware
  `RDEF()` region table; deliberately excludes ITU amateur-radio-only bands
  (require a verified ham license this app can't check), the deprecated
  `UA_868`, and `EU_N_868` (a frequency-duplicate of `EU_868` under this
  app's fixed-MediumFast-preset design). MeshCore has no published
  per-region frequency table of its own, so it reuses whichever region the
  user selects for the shared setting. Addresses maxhayim/CardMesh#6.
- v33 visual changes: enlarged Home cards, no Home footer, monochrome
  logos, live system indicators (`src/hardware/HardwareStatus.*`), and a
  reusable context-sensitive service footer (`src/ui/Footer.*`).

### Fixed (0.3.5)

- **Navigation crash on selecting a service from Home** (the reported bug):
  `MeshtasticWorker::start()`/`MeshCoreWorker::start()` move-assigned a new
  `std::thread` into `thread_` without checking whether the previous one was
  still joinable. If a worker's own `run()` had already exited on its own
  (radio `begin()` failing fast) without `stop()` ever being called to join
  it, the next `start()` call -- e.g. selecting that service's tile from
  Home -- overwrote a still-joinable `thread_` and called `std::terminate()`,
  aborting the whole process. Reproduced live and fixed by joining any
  joinable `thread_` before replacing it, in both workers.
- `MeshtasticWorker::stop()`/`MeshCoreWorker::stop()` could skip joining a
  finished-but-unjoined worker thread (gated the join on an atomic exchange
  that the worker itself could flip), leaving a joinable `std::thread` to be
  destroyed later and aborting the process the same way. Always join now if
  there's anything to join.
- RadioLib's `Module::SPItransferStream` called `memcpy` with a null source
  pointer and zero length for certain zero-payload commands (e.g. the
  SX126x standby wakeup NOP) -- defined behavior on glibc, but a hard fault
  under this build's libc. Guarded with a length check.
- Stale `model_parsing` test fixture used JSON field names
  (`conversationType`/`state`) that `Message::fromJson` had already been
  migrated away from (to `toNodeId`/`deliveryState`) to match the real
  MeshMonitor server response; unrelated to navigation, fixed separately.

### Changed

- Added timestamped `[nav]`/`[worker]` diagnostics (screen transitions,
  worker start/stop/join, `radio_.begin()` results) to aid future crash
  triage; always on, lightweight since they only fire on real transitions.
- Added an opt-in main-loop heartbeat (`CARDMESH_DEBUG_HEARTBEAT=1`) for
  diagnosing a hung UI thread; off by default to avoid continuous logging
  in normal operation.
- `scripts/build_arm64.py` gained `--enable-test-hooks`, which compiles in
  an `CARDMESH_FAKE_RADIO` test-only hook in `LoraRadio::begin()` (mock
  success/failure/slow-init, used to regression-test navigation and worker
  lifecycle without touching the physical SX1262). Gated behind a
  compile-time macro, never passed for a release build -- without it, the
  hook's code does not exist in the binary at all, so no production
  environment variable can disable real hardware access.

### Added

- Project scaffold: directory layout, CMake build, `.gitignore`.
- `HttpClient`: libcurl-based HTTPS client with bearer auth and timeouts.
- `MeshMonitorClient`: typed wrapper over the MeshMonitor REST API v1 (sources, nodes, channels, messages, telemetry, traceroutes).
- Data models: `Source`, `Node`, `Channel`, `Message`, `Telemetry`, `Traceroute`.
- `Settings`: config load/save at `~/.config/cardmesh/config.json` with `0600` permissions.
- `Database`: SQLite-backed local cache and unread/favorites state.
- Unit tests for URL construction, JSON parsing, and settings persistence.
