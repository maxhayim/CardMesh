# Heltec WiFi LoRa 32 V4 Feature-Parity Matrix

Tracks CardMesh's direct-radio (Meshtastic/MeshCore) implementation against a
real Heltec WiFi LoRa 32 V4 running either firmware, plus their official
Android apps — the standing mandate recorded in this project's memory as
"CardMesh Heltec V4 parity mandate." This is **not** about MeshMonitor (a
separate, already-complete REST integration) — it's specifically what you'd
lose by using CardMesh's onboard LoRa hat instead of a real phone + Heltec
device pair.

Status legend:
- ✅ **Implemented** — present and wired to the real protocol/hardware.
- 🟡 **Partial** — some capability exists but with a real gap (hardcoded
  value, receive-only, no UI, etc.) — see Notes.
- ❌ **Missing** — no code at all.
- ⬜ **N/A** — doesn't apply to CardMesh's architecture (CardMesh *is* the
  terminal; it doesn't pair over BLE/WiFi with a separate physical device the
  way the Android apps do).

Built 2026-12-14 by grepping the current source tree (not the firmware
source) — file/line references below were correct at that point but will
drift; re-verify before trusting a specific citation in a future session.

## Radio / RF configuration

| Feature | Meshtastic | MeshCore | Notes |
|---|---|---|---|
| Region (frequency plan) | ✅ `Settings::loraRegion`, cycle in Settings | ❌ | MeshCore hardcodes the US/Canada preset (`MeshCoreWorker.cpp:232-242`: 910.525MHz/62.5kHz/SF7) regardless of the shared `loraRegion` setting — no region table of its own. |
| Modem preset (BW/SF/CR) | ✅ `Settings::modemPreset`, cycle in Settings | ❌ | MeshCore has one fixed preset, not selectable. |
| TX power | ❌ | ❌ | No `txPower`/`tx_power` anywhere in source — always whatever `LoraRadio`'s default is. |
| Frequency slot / channel number | ❌ | ❌ | Not modeled. |
| Custom/advanced LoRa params (CR, preamble length, etc.) | ❌ | ❌ | `LoraRadio` takes a fixed param struct per preset; no raw override. |

## Channels

| Feature | Meshtastic | MeshCore | Notes |
|---|---|---|---|
| Multiple named channels | ✅ fed from MeshMonitor's REST channel list (`ui_main.cpp:656`, `onChannelsUpdated`) | 🟡 | `MeshCoreWorker::setChannels` exists (`MeshCoreWorker.h:44`) but is **never called** from `ui_main.cpp` — only Meshtastic's `setChannels` is wired. MeshCore only ever has "Public" in practice. |
| Add a channel on-device (no MeshMonitor/phone) | ❌ | ❌ | Meshtastic's channel list only ever comes from the MeshMonitor REST feed or already-received messages (`LoraMessagesScreen.cpp:314-323`'s comment) — no on-device "create channel + PSK" flow at all. |
| Channel picker / switch UI | ✅ Channels view is a real picker (F/X moves cursor, Enter picks, see `LoraMessagesScreen::moveChannelsCursor`) | 🟡 | MeshCore has a Nodes view but no Channels view at all (only one channel exists, so nothing to pick between). |
| Per-channel PSK editing | ❌ | ❌ | PSKs are only ever resolved from MeshMonitor (`resolveChannelKey`), never entered/edited on-device. |
| Channel roles (Primary/Secondary/Disabled) | ❌ | ⬜ | Not modeled; every known channel is just a name + key. |
| Mute/leave/clear-history per channel | ❌ | ❌ | Backlog item, not started. |

## Security

| Feature | Meshtastic | MeshCore | Notes |
|---|---|---|---|
| Channel PSK encryption | ✅ (receive via `resolveChannelKey`) | ✅ (MeshCore's own group-text encryption) | Both decode real encrypted traffic; see Channels above for the "can't set your own" gap. |
| PKI direct messages (Curve25519, Meshtastic 2.5+) | ❌ | ⬜ | No Curve25519/PKI code for Meshtastic DMs — and no Meshtastic DM path at all, see Routing/Messaging below. |
| MeshCore identity (Ed25519) + ADVERT | ✅ `MeshCoreWorker::ensureIdentity`/`sendAdvert` | — | Real identity, persisted seed, periodic broadcast (now toggleable, `meshCoreAutoAdvert`). |
| Admin key / remote-config auth | ❌ | ❌ | No `AdminMessage`/admin-key concept exists (see Remote Administration). |

## Device roles

| Feature | Meshtastic | MeshCore | Notes |
|---|---|---|---|
| CLIENT / ROUTER / REPEATER / TRACKER / SENSOR / etc. | ❌ | ❌ | No `DeviceRole` concept anywhere in source. CardMesh is implicitly always a plain client. |
| MeshCore repeater/room-server role + admin login | ❌ | ❌ | No `PAYLOAD_TYPE_LOGIN`-style admin path; CardMesh only ever acts as a regular MeshCore client node. |

## Telemetry

| Feature | Meshtastic | MeshCore | Notes |
|---|---|---|---|
| Device metrics (battery/voltage/uptime) send | ❌ | ❌ | Not broadcast. |
| Environment telemetry (temp/humidity/etc.) | ❌ | ❌ | Not implemented. |
| Telemetry receive/display | ❌ | ❌ | `models/Telemetry.h` + `MeshMonitorClient` exist, but that's the **MeshMonitor REST path only** — direct Meshtastic/MeshCore never decode a telemetry packet off the air. |
| Telemetry module config (intervals) | ❌ | ⬜ | No module-config concept at all (see Modules). |

## Positioning

| Feature | Meshtastic | MeshCore | Notes |
|---|---|---|---|
| Receive others' position (map) | ✅ `decodePosition`, feeds `MapScreen` | ❌ | Meshtastic-only; MeshCore has no position decode path. |
| Broadcast own GPS position | ❌ | ❌ | Receive-only on the Meshtastic side; nothing sends this device's own location on either protocol. |
| Fixed position | ❌ | ❌ | Not modeled. |
| Smart position (broadcast on movement) | ❌ | ⬜ | N/A without position-sending at all. |

## Routing

| Feature | Meshtastic | MeshCore | Notes |
|---|---|---|---|
| Hop limit (user-configurable) | 🟡 | 🟡 | `MeshPacketCodec` has a real `hopLimit` field/bit-packing, but every send hardcodes `hopLimit = 3` (`MeshPacketCodec.h:48`'s default) — no Settings exposure. |
| want_ack | 🟡 | ⬜ | Bit exists (`wantAck()` reader, `MeshPacketCodec.h:25`) but not clearly driven by a real ack/retry loop — needs a closer read before calling this solid. |
| Managed flood / next-hop routing | 🟡 | ⬜ | `nextHop` field exists in the header struct but is hardcoded to `0` on every send (`MeshPacketCodec.cpp:52`) — plain flood only, no next-hop optimization (the newer Meshtastic firmware behavior). |
| Meshtastic direct (1:1) messaging | ❌ | — | Only `MeshtasticWorker::sendText(channelName, text)` exists — channel-broadcast only, no per-node DM. Contrast with MeshCore below. |
| MeshCore direct (1:1) contact messaging | — | ✅ | `sendDirectText`/`meshCoreContacts`/`decodeMeshCoreDirectText` — this was the original gap that triggered the whole mandate; it's done. |

## Modules

| Feature | Meshtastic | MeshCore | Notes |
|---|---|---|---|
| MQTT bridge | ❌ | ⬜ | Not implemented (note: MeshMonitor's own MQTT usage, if any, is server-side and unrelated to this device acting as an MQTT client itself). |
| Serial module | ❌ | ⬜ | N/A-ish — CardMesh isn't exposing a UART passthrough. |
| External Notification | ❌ | ⬜ | Not implemented. |
| Store & Forward | ❌ | ⬜ | Not implemented. |
| Range Test | ❌ | ⬜ | Not implemented. |
| Canned Message | ❌ | ⬜ | Not implemented. |
| Neighbor Info | ❌ | ⬜ | Not implemented — Nodes views show last-heard/RSSI from direct reception, not a real NeighborInfo protocol exchange. |

## Remote administration

| Feature | Meshtastic | MeshCore | Notes |
|---|---|---|---|
| Remote config via AdminMessage | ❌ | ⬜ | No `AdminMessage` handling exists — can't configure another node's radio over the mesh, only this device's own `Settings`. |
| Session passkey / admin channel | ❌ | ⬜ | Not implemented. |

## Device identity / owner info

| Feature | Meshtastic | MeshCore | Notes |
|---|---|---|---|
| Owner short/long name, broadcast via NodeInfo | ✅ `ownerShortName`/`ownerLongName`, `sendNodeInfo` | ✅ `meshCoreDeviceName`, sent with advert/messages | Both done, including Settings UI and an on/off master switch per protocol (`meshtasticEnabled`/`meshCoreEnabled`). |
| Node number / identity | ✅ `loraNodeNum` (shared) | ✅ Ed25519 identity, separate from `loraNodeNum` | |
| Per-protocol enable/disable | ✅ | ✅ | Added this session — dims the Home tile and blocks entry when off. |

## Not applicable to CardMesh's architecture

These exist in the real Android apps because they configure a **separate**
BLE/WiFi-paired physical device. CardMesh *is* the device (it drives the
onboard LoRa hat directly), so they don't map onto anything missing here:
Bluetooth pairing/config, WiFi config (CardMesh's own WiFi status is shown
via `StatusRow`, unrelated to Meshtastic's `network.proto`), Display config
(CardMesh has its own fixed UI), Power/sleep config (handled by the
CardputerZero platform, not firmware-level).

## Suggested priority order

Roughly ranked by (a) how core it is to "equivalent radio functionality"
and (b) how self-contained the fix is:

1. **Meshtastic direct (1:1) messaging** — the same gap MeshCore just
   closed, still open on the Meshtastic side. Biggest functional hole.
2. **Hop limit as a real Setting** — the field/codec support already
   exists; this is "just" wiring a Settings row to the hardcoded `3`.
3. **MeshCore channel management** — `setChannels` already exists and is
   simply never called; either wire it to something (even a hardcoded
   second group) or remove the dead code.
4. **Device role** — CLIENT vs ROUTER/REPEATER changes retransmission
   behavior; meaningful for a "complete standalone terminal" but touches
   packet-handling logic on both protocols.
5. **Own-position broadcasting** — receive path already exists; needs a
   GPS source (likely none on this hardware — needs a decision on whether
   to support manual/fixed position entry instead of real GPS).
6. **Telemetry send/receive on direct radio** — currently REST-only via
   MeshMonitor.
7. **Remote administration / modules** — the largest, most speculative
   pieces; lowest ratio of mesh-radio value to implementation cost for a
   handheld terminal use case.
