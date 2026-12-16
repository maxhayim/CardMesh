#pragma once

#include <cstdint>
#include <vector>

namespace cardmesh::mesh {

// MeshCore wire packet framing (meshcore-dev/MeshCore's Packet::writeTo /
// Packet::readFrom): [header:1][transport_codes:4, if route has them]
// [path_len:1][path:path_len bytes][payload:remaining bytes].
// CardMesh only ever sends ROUTE_TYPE_FLOOD with an empty path (path_len=0),
// the simplest valid encoding -- repeaters build up the path as they flood
// it. RX must still parse any route type correctly to read overheard
// packets from other nodes.

constexpr std::uint8_t kMeshCoreRouteTypeTransportFlood = 0x00;
constexpr std::uint8_t kMeshCoreRouteTypeFlood = 0x01;
constexpr std::uint8_t kMeshCoreRouteTypeDirect = 0x02;
constexpr std::uint8_t kMeshCoreRouteTypeTransportDirect = 0x03;

constexpr std::uint8_t kMeshCorePayloadTypeTxtMsg = 0x02;
constexpr std::uint8_t kMeshCorePayloadTypeAdvert = 0x04;
constexpr std::uint8_t kMeshCorePayloadTypeGrpTxt = 0x05;

constexpr std::size_t kMeshCoreMaxPathSize = 64;

struct MeshCoreRawPacket {
    std::uint8_t header = 0;
    std::uint16_t transportCodes[2] = {0, 0};
    std::vector<std::uint8_t> path;  // raw path-hash bytes, opaque to us
    // Bytes per hop in `path` (1, 2, or 3) -- the path_len byte's top two
    // bits, per real firmware's encoding (see decodeMeshCoreRawPacket).
    // Needed to correctly append a hop when relaying: path.size() alone
    // can't tell hashSize apart from hashCount. Defaults to 1, matching
    // encodeMeshCoreFloodPacket's own always-empty-path convention.
    std::uint8_t pathHashSize = 1;
    std::vector<std::uint8_t> payload;

    std::uint8_t routeType() const { return header & 0x03; }
    std::uint8_t payloadType() const { return (header >> 2) & 0x0F; }
    std::uint8_t payloadVer() const { return (header >> 6) & 0x03; }
    bool hasTransportCodes() const {
        return routeType() == kMeshCoreRouteTypeTransportFlood || routeType() == kMeshCoreRouteTypeTransportDirect;
    }
};

std::uint8_t makeMeshCoreHeader(std::uint8_t routeType, std::uint8_t payloadType, std::uint8_t payloadVer = 0);

// Builds the wire bytes for a flood packet with no prior path (our own
// originated sends always start this way).
std::vector<std::uint8_t> encodeMeshCoreFloodPacket(std::uint8_t payloadType, const std::vector<std::uint8_t>& payload);

// Parses any overheard packet. Returns false on a malformed/truncated frame
// -- never throws, since this runs on the hot inbound-packet path.
bool decodeMeshCoreRawPacket(const std::uint8_t* data, std::size_t length, MeshCoreRawPacket& out);

// Builds a flood-relay frame from an already-decoded received packet:
// appends one hop to its path (reusing `received.pathHashSize`, so the path
// stays self-consistent end to end) and re-serializes
// header+transport_codes+path_len+path+payload exactly as
// decodeMeshCoreRawPacket expects to read it back. `relayerHash` supplies
// the new hop's identifying bytes; only its first `pathHashSize` bytes are
// used (pass this node's own identity public key). Returns an empty vector
// if the path is already full (hashCount at its 6-bit max, or appending
// would exceed kMeshCoreMaxPathSize bytes) -- caller should drop the
// packet rather than relay it unrelayed.
std::vector<std::uint8_t> prepareMeshCoreRelayFrame(const MeshCoreRawPacket& received, const std::uint8_t* relayerHash,
                                                     std::size_t relayerHashLength);

}  // namespace cardmesh::mesh
