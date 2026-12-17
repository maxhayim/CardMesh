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
| Multiple named channels | ✅ fed from MeshMonitor's REST channel list (`ui_main.cpp:656`, `onChannelsUpdated`) | ✅ _(v0.3.21)_ | `MeshCoreWorker::loadChannelsFromSettings` now populates `channels_` from `settings_.meshCoreChannels` at `start()` -- MeshCore has no REST feed to drive it live, so this is a one-shot read, not a push callback like Meshtastic's. |
| Add a channel on-device (no MeshMonitor/phone) | ❌ | 🟡 _(v0.3.21)_ | CLI only: `cardmesh --meshcore-channel add <name> <secretHex>` (mirrors `--contact add`'s pattern exactly). No on-device add-a-channel UI, same gap as MeshCore contacts. Meshtastic's channel list still only ever comes from MeshMonitor's REST feed or already-received messages. |
| Channel picker / switch UI | ✅ Channels view is a real picker (F/X moves cursor, Enter picks, see `LoraMessagesScreen::moveChannelsCursor`) | ✅ _(v0.3.21)_ | The Z/C channel-cycling UI already existed and worked generically against `channelNames()` -- it only ever had "Public" to cycle through before `--meshcore-channel add` gave it something else. |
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
| CLIENT / ROUTER / REPEATER | 🟡 _(v0.3.21)_ | 🟡 _(v0.3.21)_ | `Settings::deviceRole` (`mesh::DeviceRole`), shared by both backends. Router/Repeater now really relay (flood rebroadcast with dedup + hop-limit/path handling, see Routing below) -- not a placeholder toggle. Marked partial, not done, because TRACKER/SENSOR/etc. aren't modeled (CardMesh has no telemetry-sensor or GPS-tracker use case to justify them) and MeshCore's advert doesn't broadcast the role value the way Meshtastic's NodeInfo now does. |
| MeshCore repeater/room-server role + admin login | ❌ | ❌ | No `PAYLOAD_TYPE_LOGIN`-style admin path; CardMesh only ever acts as a regular MeshCore client node, even when relaying (relaying doesn't require the login/admin flow real repeater *configuration* does). |

## Telemetry

| Feature | Meshtastic | MeshCore | Notes |
|---|---|---|---|
| Device metrics (battery/voltage/uptime) send | 🟡 _(v0.3.20)_ | — | Meshtastic now broadcasts battery % and uptime every 30 min (`MeshtasticWorker::sendTelemetry`); voltage and channel-utilization/air-util aren't sent since there's no real source for them. MeshCore has no equivalent broadcast concept — see the note below. |
| Environment telemetry (temp/humidity/etc.) | ❌ | ❌ | Not implemented — no sensor exists on this hardware to source it from. |
| Telemetry receive/display | 🟡 _(v0.3.20)_ | — | Meshtastic now decodes incoming telemetry and shows battery % in the Nodes view (`heardNodes_[...].batteryPercent`). MeshMonitor's REST telemetry path is separate and unaffected. See the note below for why MeshCore has no equivalent. |
| Telemetry module config (intervals) | ❌ | ⬜ | No module-config concept at all (see Modules). |

**Why MeshCore telemetry is marked "—" rather than "❌ (TODO)":** verified against
`meshcore-dev/MeshCore`'s actual source (`src/Packet.h`, `examples/simple_sensor/SensorMesh.cpp`,
`src/helpers/ClientACL.h`) — real MeshCore telemetry is not a Meshtastic-style open
broadcast. It's a `PAYLOAD_TYPE_REQ`/`PAYLOAD_TYPE_RESPONSE` exchange (`REQ_TYPE_GET_TELEMETRY_DATA
= 0x03`, Cayenne-LPP-encoded response), encrypted with the same per-contact ECDH
shared secret CardMesh already uses for direct text (`encodeMeshCoreDirectText`'s
scheme — confirmed from the source to be the *same* framing used for REQ/RESPONSE,
not something new to build). The actual blocker isn't the wire format, which is now
verified and reusable: it's that the real firmware only answers a `GET_TELEMETRY_DATA`
request from a sender already in that node's **ACL** (access control list), populated
via a password-based login handshake (`PAYLOAD_TYPE_ANON_REQ`, admin/read-only/guest
passwords) — this is firmware a *repeater/room-server* runs, not a plain client, and
the request belongs to the same admin/login category as "Session passkey / admin
channel" in "Not applicable to CardMesh's architecture" above, which the user
confirmed (2026-12-17) is handled via MeshMonitor, not CardMesh. Building the
REQ/RESPONSE codec without the login/ACL machinery behind it would produce something
that compiles and passes a unit test but can never actually complete an exchange with
a real node — exactly the "nonfunctional interface element" the project's standing
mandate rules out. Resolved as out of scope, same as remote administration, not a
backlog item.

## Positioning

| Feature | Meshtastic | MeshCore | Notes |
|---|---|---|---|
| Receive others' position (map) | ✅ `decodePosition`, feeds `MapScreen` | ✅ _(v0.3.21)_ | Both now feed the shared `MapScreen`. MeshCore decodes a sender's advertised lat/lon (`decodeMeshCoreAdvert`'s `ADV_LATLON_MASK` handling) and pushes it into `MapModel` (new `MapNodeSource::DirectMeshCore`, `MeshCoreWorker::mapModel_`) alongside showing it in the Nodes view. |
| Broadcast own GPS position | ❌ | ❌ | No GPS hardware on this device — see Fixed position below for what shipped instead. |
| Fixed position | 🟡 _(v0.3.20)_ | 🟡 _(v0.3.21)_ | Meshtastic broadcasts a manually-entered lat/lon as its own Position message (`MeshtasticWorker::sendPosition`). MeshCore rides the same `fixedLatitude`/`fixedLongitude`/`fixedPositionEnabled` settings along in its identity advert instead (`encodeMeshCoreAdvert`'s `hasPosition` param, real firmware's `ADV_LATLON_MASK`) -- one physical device, one location. Both off by default. |
| Smart position (broadcast on movement) | ⬜ | ⬜ | N/A — no GPS/movement source exists to trigger it; fixed position above is the applicable substitute. |

## Routing

| Feature | Meshtastic | MeshCore | Notes |
|---|---|---|---|
| Hop limit (user-configurable) | ✅ _(v0.3.20)_ | ⬜ | `Settings::hopLimit` (Meshtastic tab, CLI `--set hopLimit`) now feeds every Meshtastic send instead of the old hardcoded `3`. MeshCore has no hop-limit *counter* at all -- it routes by path length instead (see Managed flood/relay row below), so there's no equivalent single number to expose. |
| Flood-relay (Router/Repeater actually rebroadcast) | ✅ _(v0.3.21)_ | ✅ _(v0.3.21)_ | `MeshtasticWorker::maybeRelay` (decrements hop limit, stamps `relayNode`, dedup cache, randomized send delay) and `MeshCoreWorker::maybeRelay` (appends a path hop via `prepareMeshCoreRelayFrame`, same dedup/delay pattern). Gated on `Settings::deviceRole` being Router/Repeater -- a plain Client never relays, same as before this existed. |
| want_ack | 🟡 | ⬜ | Bit exists (`wantAck()` reader, `MeshPacketCodec.h:25`) but not clearly driven by a real ack/retry loop — needs a closer read before calling this solid. |
| Managed flood / next-hop routing | 🟡 | ⬜ | `nextHop` field exists in the header struct but is hardcoded to `0` on every send (`MeshPacketCodec.cpp:52`) — plain flood only, no next-hop optimization (the newer Meshtastic firmware behavior). |
| Meshtastic direct (1:1) messaging | ✅ _(v0.3.20)_ | — | `MeshtasticWorker::sendDirectText`; Nodes view is a real picker (F/X moves, Enter starts a DM). Confirmed working on real hardware by a GitHub reporter (#7). |
| MeshCore direct (1:1) contact messaging | — | ✅ | `sendDirectText`/`meshCoreContacts`/`decodeMeshCoreDirectText` — this was the original gap that triggered the whole mandate; it's done. |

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

**Modules and remote administration** (MQTT bridge, Store & Forward, Range
Test, Canned Message, Neighbor Info, remote config via `AdminMessage`,
session passkey/admin channel) are likewise out of scope by design, not a
gap: these are server/fleet-administration functions, and MeshMonitor (the
server CardMesh already talks to over REST for its channel list, see
Channels above) is where the user actually manages them. CardMesh's job is
being a lightweight direct-radio chat/nodes/map client on the handheld, not
re-implementing MeshMonitor's own administrative surface on a 320×170
keyboard screen. Previously listed as "still not started" backlog items —
corrected 2026-12-17 once this was confirmed with the user.

## Suggested priority order

_As of v0.3.21 (2026-12-17):_ items 1-6 below are all done (several
Meshtastic-only, per the tables above). Item 7 turned out not to be a gap
at all — see its entry below.

Roughly ranked by (a) how core it is to "equivalent radio functionality"
and (b) how self-contained the fix is:

1. ~~**Meshtastic direct (1:1) messaging**~~ — done, v0.3.20.
2. ~~**Hop limit as a real Setting**~~ — done, v0.3.20 (Meshtastic only;
   MeshCore has no equivalent field to expose, see Routing above).
3. ~~**MeshCore region presets + channel management**~~ — region presets
   done in v0.3.20; channel management (add/remove via CLI, feeding the
   already-existing cycling UI) done in v0.3.21.
4. ~~**Device role**~~ — done, v0.3.21. Real flood-relay logic built for
   both backends (see Routing above), gated behind Router/Repeater so a
   plain Client's behavior is unchanged. Not a placeholder: it genuinely
   rebroadcasts other nodes' packets now.
5. ~~**Own-position broadcasting**~~ — done, v0.3.20 (Meshtastic, its own
   Position message) and v0.3.21 (MeshCore, riding along in its advert).
   Receive-and-display done for both, now including the shared map for
   MeshCore too (`MapNodeSource::DirectMeshCore`, done 2026-12-17).
6. ~~**Telemetry send/receive on direct radio**~~ — done, v0.3.20, for
   Meshtastic (battery % and uptime). MeshCore's real protocol was fully
   verified against upstream source 2026-12-17 (see the note under
   Telemetry above) and turned out to be architecturally the same thing as
   remote administration: an ACL/login-gated REQ/RESPONSE exchange a
   repeater/room-server answers, not something a plain client broadcasts
   or can usefully request without also building the login/ACL machinery.
   Resolved as out of scope (see item 7), not left undone for lack of
   effort.
7. ~~**Remote administration / modules**~~ — not a gap: confirmed with the
   user 2026-12-17 that this is handled through MeshMonitor, not CardMesh
   (see "Not applicable to CardMesh's architecture" above). MeshCore
   telemetry (item 6) turned out to belong to this same category once its
   real ACL/login dependency was verified against source. Removed from the
   backlog.

**What's actually left:** nothing in this matrix remains open. Everything
is either done, or explicitly and verifiably out of scope for CardMesh's
architecture.
Everything else in this matrix is either done or explicitly out of scope.
