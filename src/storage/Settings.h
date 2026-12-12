#pragma once

#include <cstdint>
#include <optional>
#include <string>

#include "mesh/LoraRegions.h"
#include "mesh/ModemPresets.h"

namespace cardmesh::storage {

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
    // default, "MCMX CP0M5".
    std::string meshCoreDeviceName;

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
