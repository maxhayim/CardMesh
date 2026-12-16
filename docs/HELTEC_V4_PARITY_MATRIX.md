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
Updated 2026-12-16 after v0.3.20 shipped (see `CHANGELOG.md`); rows below
that changed are marked, everything else is as of the original build date.

## Radio / RF configuration

| Feature | Meshtastic | MeshCore | Notes |
|---|---|---|---|
| Region (frequency plan) | ✅ `Settings::loraRegion`, cycle in Settings | 🟡 _(v0.3.20)_ | MeshCore now maps `loraRegion` to a real documented MeshCore preset for US, EU 433/868, Thailand, and Brazil (`meshCoreRegionPreset` in `MeshCoreWorker.cpp`); every other region still falls back to the US/Canada default, since MeshCore has no official preset for most of them (sourced from MeshCore's own community config API, not guessed — reusing Meshtastic's frequency math here previously caused real-hardware silence, per the comment in that file). |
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
| Device metrics (battery/voltage/uptime) send | 🟡 _(v0.3.20)_ | ❌ | Meshtastic now broadcasts battery % and uptime every 30 min (`MeshtasticWorker::sendTelemetry`); voltage and channel-utilization/air-util aren't sent since there's no real source for them. MeshCore side not implemented. |
| Environment telemetry (temp/humidity/etc.) | ❌ | ❌ | Not implemented — no sensor exists on this hardware to source it from. |
| Telemetry receive/display | 🟡 _(v0.3.20)_ | ❌ | Meshtastic now decodes incoming telemetry and shows battery % in the Nodes view (`heardNodes_[...].batteryPercent`). MeshMonitor's REST telemetry path is separate and unaffected. MeshCore direct still not implemented. |
| Telemetry module config (intervals) | ❌ | ⬜ | No module-config concept at all (see Modules). |

## Positioning

| Feature | Meshtastic | MeshCore | Notes |
|---|---|---|---|
| Receive others' position (map) | ✅ `decodePosition`, feeds `MapScreen` | ❌ | Meshtastic-only; MeshCore has no position decode path. |
| Broadcast own GPS position | ❌ | ❌ | No GPS hardware on this device — see Fixed position below for what shipped instead. |
| Fixed position | 🟡 _(v0.3.20)_ | ❌ | Meshtastic can now broadcast a manually-entered lat/lon (`Settings::fixedLatitude/fixedLongitude/fixedPositionEnabled`, `MeshtasticWorker::sendPosition`), mirroring real Meshtastic's "Fixed Position" mode. Off by default. MeshCore side not implemented. |
| Smart position (broadcast on movement) | ⬜ | ⬜ | N/A — no GPS/movement source exists to trigger it; fixed position above is the applicable substitute. |

## Routing

| Feature | Meshtastic | MeshCore | Notes |
|---|---|---|---|
| Hop limit (user-configurable) | ✅ _(v0.3.20)_ | 🟡 | `Settings::hopLimit` (Meshtastic tab, CLI `--set hopLimit`) now feeds every Meshtastic send instead of the old hardcoded `3`. MeshCore's packet codec has no equivalent hop-limit field/setting yet. |
| want_ack | 🟡 | ⬜ | Bit exists (`wantAck()` reader, `MeshPacketCodec.h:25`) but not clearly driven by a real ack/retry loop — needs a closer read before calling this solid. |
| Managed flood / next-hop routing | 🟡 | ⬜ | `nextHop` field exists in the header struct but is hardcoded to `0` on every send (`MeshPacketCodec.cpp:52`) — plain flood only, no next-hop optimization (the newer Meshtastic firmware behavior). |
| Meshtastic direct (1:1) messaging | ✅ _(v0.3.20)_ | — | `MeshtasticWorker::sendDirectText`; Nodes view is a real picker (F/X moves, Enter starts a DM). Confirmed working on real hardware by a GitHub reporter (#7). |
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

_As of v0.3.20 (2026-12-16):_ items 1, 2, 5, and 6 below are done (Meshtastic
side only, where applicable — see the tables above for exact scope). Item 3
turned out to be partially moot: `MeshCoreWorker::setChannels` not being
called is a deliberate design decision (see its own header comment), not
dead code — only the region-preset half of that item needed fixing, and it's
done. Items 4 and 7 were deliberately deferred rather than faked — see below.

Roughly ranked by (a) how core it is to "equivalent radio functionality"
and (b) how self-contained the fix is:

1. ~~**Meshtastic direct (1:1) messaging**~~ — done, v0.3.20.
2. ~~**Hop limit as a real Setting**~~ — done, v0.3.20 (Meshtastic only).
3. ~~**MeshCore region presets**~~ — done, v0.3.20, for the regions with a
   real documented MeshCore preset; channel management left as-is (by
   design, not a gap).
4. **Device role** — still not started. CLIENT vs ROUTER/REPEATER changes
   retransmission behavior, but CardMesh has **no flood-relay/rebroadcast
   logic at all** yet (checked: it only ever sends its own originated
   packets) — a role setting would have nothing real to control. Needs that
   relay logic built first; this is a genuinely bigger feature, not a quick
   Settings row.
5. ~~**Own-position broadcasting**~~ — done, v0.3.20, as fixed/manual
   position (Meshtastic only; no GPS on this hardware).
6. ~~**Telemetry send/receive on direct radio**~~ — done, v0.3.20, for
   battery % and uptime (Meshtastic only).
7. **Remote administration / modules** — still not started, and still the
   largest, most speculative piece; lowest ratio of mesh-radio value to
   implementation cost for a handheld terminal use case. No change in
   assessment.

**What's actually left, in priority order now:** (4) device role — blocked
on relay logic; MeshCore parity for hop limit / position / telemetry (all
Meshtastic-only so far); MeshCore channel management if a second channel is
ever actually wanted; (7) remote admin/modules.
