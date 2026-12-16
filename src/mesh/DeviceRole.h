#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace cardmesh::mesh {

// A node's role in the mesh -- whether it only sends/receives its own
// traffic (Client, the only behavior CardMesh had before this existed) or
// also relays other nodes' packets to extend the network's range (Router,
// Repeater). Shared across both direct-radio backends (one physical radio,
// one relay policy), same pattern as loraRegion in storage::AppSettings.
//
// Router and Repeater behave identically in CardMesh today -- both relay --
// differing only in the role value broadcast to real Meshtastic nodes via
// NodeInfo (see Protobuf.h's UserMessage::role), matching real Meshtastic
// firmware's own Config.DeviceConfig.Role wire values (CLIENT=0, ROUTER=2,
// REPEATER=4 -- verified against meshtastic/protobufs' config.proto,
// 2026-12-16; REPEATER is marked deprecated there since 2.7.11 but still a
// valid, decodable wire value). MeshCore's advert encoding has no
// equivalent role field in CardMesh's codec, so this doesn't change what
// MeshCore broadcasts -- only whether it relays.
enum class DeviceRole {
    Client,
    Router,
    Repeater,
    Count,
};

constexpr std::size_t kDeviceRoleCount = static_cast<std::size_t>(DeviceRole::Count);

// true for Router/Repeater -- the only two roles that relay received
// packets instead of only ever handling their own traffic.
bool deviceRoleRelays(DeviceRole role);

const char* deviceRoleDisplayName(DeviceRole role);

// Stable identifier for config.json persistence.
const char* deviceRoleConfigName(DeviceRole role);

// Reverse of deviceRoleConfigName; falls back to Client for an empty or
// unrecognized value, since that's the role every CardMesh install had
// before this setting existed.
DeviceRole deviceRoleFromConfigName(const std::string& name);

DeviceRole nextDeviceRole(DeviceRole role);

// Real Meshtastic firmware's Config.DeviceConfig.Role wire value for this
// role, for NodeInfo's User.role field (field 7, varint enum).
std::uint8_t deviceRoleMeshtasticWireValue(DeviceRole role);

}  // namespace cardmesh::mesh
