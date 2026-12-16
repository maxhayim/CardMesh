#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "mesh/DeviceRole.h"
#include "mesh/LoraRegions.h"
#include "mesh/ModemPresets.h"

namespace cardmesh::storage {

// A known MeshCore contact this node can send direct (1:1, non-group)
// messages to -- the real-world equivalent of "adding a contact" on a
// phone-paired Heltec V4's companion app (BaseChatMesh::onAdvertRecv's
// auto-add/onDiscoveredContact), except CardMesh has no live advert
// scanning/auto-add yet, so contacts are added explicitly
// (`cardmesh --contact add <name> <pubkeyHex>`) from a public key read off
// the other device. publicKeyHex is the contact's 32-byte Ed25519 public
// key, hex-encoded (64 chars) -- see mesh::ed25519KeyExchange,
// mesh::encodeMeshCoreDirectText.
struct MeshCoreContact {
    std::string name;
    std::string publicKeyHex;
};

// A MeshCore group channel CardMesh knows the secret for, beyond the
// always-known "Public" channel (see mesh::kMeshCorePublicChannelSecret) --
// the real-world equivalent of scanning/entering a shared channel's QR
// code on a phone-paired Heltec V4's companion app. There's no
// MeshMonitor-equivalent server to pull these from (unlike Meshtastic's
// channels, fed from MeshMonitor's REST API), so this is manual entry only
// (`cardmesh --meshcore-channel add <name> <secretHex>`, secretHex being
// the 16-byte channel secret, hex-encoded).
struct MeshCoreChannelConfig {
    std::string name;
    std::string secretHex;
};

struct AppSettings {
    std::string server;
    int port = 443;
    bool https = true;
    std::string apiToken;
    std::string preferredSource;

    // Defaults to OSM's own tile server, which has a usage policy
    // (https://operations.osmfoundation.org/policies/tiles/) unsuited to
    // heavy/widely-distributed use -- configurable here so a production
    // deployment can point at a self-hosted or commercial tile server
    // instead. {z}/{x}/{y} are substituted. See src/map/TileCache.h.
    std::string tileServerTemplate = "https://tile.openstreetmap.org/{z}/{x}/{y}.png";

    // Whether CardMesh checks GitHub Releases for a newer version at
    // startup. Checking is always available on demand (the 'U' shortcut)
    // regardless of this setting -- it only controls the automatic
    // startup check. See src/update/UpdateChecker.h.
    bool autoUpdateCheck = true;

    // CardMesh's own direct-LoRa node identity (distinct from MeshMonitor's
    // own node -- MeshMonitor has no idea this second radio exists).
    // Generated once on first use and persisted here; 0 means "not yet
    // generated". See MeshtasticWorker's startup path.
    std::uint32_t loraNodeNum = 0;

    // Which worldwide LoRa region the direct Meshtastic/MeshCore backends
    // transmit on (see src/mesh/LoraRegions.h) -- both share this one
    // setting since they time-share the single physical radio. Defaults to
    // US915, matching CardMesh's original hardcoded behavior before this
    // setting existed.
    cardmesh::mesh::LoraRegion loraRegion = cardmesh::mesh::LoraRegion::US;

    // Which Meshtastic LoRa modem preset the direct-LoRa backend transmits
    // with (see src/mesh/ModemPresets.h) -- determines the radio's
    // bandwidth/spreading-factor/coding-rate and the Primary channel's
    // default name/frequency slot, same as real Meshtastic. Defaults to
    // LongFast, matching real Meshtastic firmware's own default and most
    // public mesh networks; CardMesh originally hardcoded MediumFast to
    // match the developer's own network specifically (see
    // cardmesh_mesh_network_config memory) -- switch this in Settings if
    // you're joining that network instead. MeshCore has no modem-preset
    // concept and isn't affected by this setting (see MeshCoreWorker,
    // which keeps its own fixed radio params).
    cardmesh::mesh::ModemPreset modemPreset = cardmesh::mesh::ModemPreset::LongFast;

    // Direct Meshtastic's hop limit (mesh::PacketHeader's 3-bit hopLimit
    // field, see MeshPacketCodec.h) -- how many times a packet may be
    // rebroadcast before nodes stop relaying it. Clamped to [0, 7], the
    // field's real range; real Meshtastic firmware defaults to 3, same as
    // this previously-hardcoded value. MeshCore has no equivalent field in
    // CardMesh's codec (see MeshCorePacketCodec.h) and isn't affected.
    std::uint8_t hopLimit = 3;

    // Direct Meshtastic's own broadcast position -- there's no GPS on this
    // hardware (CardputerZero + Cap-LoRa-1262), so this mirrors real
    // Meshtastic's "Fixed Position" mode: a manually-entered lat/lon,
    // broadcast on the same cadence as NodeInfo (see
    // MeshtasticWorker::sendPosition), instead of the never-implemented
    // "read a real GPS" path. Disabled (and both coordinates left at 0) by
    // default -- a real device shouldn't claim to be at 0,0 (the "Null
    // Island" default most mapping tools special-case) until the user
    // actually sets a position.
    bool fixedPositionEnabled = false;
    double fixedLatitude = 0.0;
    double fixedLongitude = 0.0;

    // This node's human-readable identity on direct Meshtastic, sent in a
    // NodeInfo broadcast (src/mesh/Protobuf.h's UserMessage, see
    // MeshtasticWorker::sendNodeInfo). Empty means "not configured yet":
    // falls back to a 4-hex-digit default derived from loraNodeNum,
    // matching real Meshtastic's own unnamed-node convention.
    std::string ownerShortName;
    std::string ownerLongName;

    // This node's human-readable identity on direct MeshCore (see
    // MeshCoreWorker::deviceName) -- a separate setting from
    // ownerShortName/ownerLongName above, since the two protocols are
    // otherwise independently nameable even though they share one physical
    // radio (see loraNodeNum above). MeshCore only has one name slot, not a
    // short/long pair. Empty falls back to the project's original hardcoded
    // default, "CP0M5".
    std::string meshCoreDeviceName;

    // Master on/off for each protocol being reachable at all -- when false,
    // its Home tile renders dimmed and entering it (Home's Enter, or
    // Dashboard's 'K' shortcut for MeshCore) is a no-op, see
    // HomeScreen::setServiceEnabled and ui_main.cpp's StartCompose/
    // ToggleMeshCore handling. Doesn't stop an already-running worker --
    // there's no UI path to flip this while that protocol's own screen is
    // active, since Settings is a separate screen.
    bool meshtasticEnabled = true;
    bool meshCoreEnabled = true;

    // Whether MeshCoreWorker::run() fires its periodic identity advert at
    // all (see its kAdvertInterval loop) -- independent of meshCoreEnabled
    // above, which gates whether MeshCore is reachable in the first place.
    bool meshCoreAutoAdvert = true;

    // This node's MeshCore identity key material: a 32-byte Ed25519 seed,
    // hex-encoded (64 chars), from which the public key broadcast in a
    // PAYLOAD_TYPE_ADVERT packet is derived (see
    // mesh::encodeMeshCoreAdvert, MeshCoreWorker::ensureIdentity). Generated
    // once on first MeshCore start() and persisted here, same pattern as
    // loraNodeNum above; empty means "not generated yet". Real MeshCore
    // firmware broadcasts this identity's public key so other nodes can
    // recognize this device -- CardMesh had no such identity at all before
    // this field existed, which is why it never showed up with one.
    std::string meshCoreIdentitySeedHex;

    // Known MeshCore direct-message contacts (see MeshCoreContact above).
    // Empty by default -- CardMesh ships knowing no contacts, same as a
    // fresh real device.
    std::vector<MeshCoreContact> meshCoreContacts;

    // Known MeshCore group channels beyond "Public" (see
    // MeshCoreChannelConfig above). Empty by default -- MeshCoreWorker
    // always adds "Public" itself regardless of this list.
    std::vector<MeshCoreChannelConfig> meshCoreChannels;

    // This node's role in the mesh, shared by both direct backends (one
    // physical radio, one relay policy) -- see mesh::DeviceRole. Defaults
    // to Client, matching CardMesh's only behavior before this setting
    // existed: it never relayed anything it received, only ever sent its
    // own originated packets.
    cardmesh::mesh::DeviceRole deviceRole = cardmesh::mesh::DeviceRole::Client;

    // Which screen the app lands on after the boot splash: false (default)
    // is the Home icon grid (Meshtastic/MeshCore/MeshMonitor tiles), true
    // is the Dashboard directly, matching CardMesh's pre-Home-screen
    // behavior. Toggled via the 'S' key from the Home screen; takes effect
    // on the next launch, not the current session. See src/ui_main.cpp.
    bool homeScreenIsDashboard = false;
};

// Persists connection configuration at ~/.config/cardmesh/config.json (mode 0600).
// Real MeshMonitor credentials live only in this file and must never be committed.
class Settings {
public:
    static std::string defaultConfigPath();
    static std::optional<AppSettings> load(const std::string& path = defaultConfigPath());
    static bool save(const AppSettings& settings, const std::string& path = defaultConfigPath());
};

}  // namespace cardmesh::storage
