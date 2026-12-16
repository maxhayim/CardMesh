#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace cardmesh::mesh::pb {

// Minimal protobuf wire-format helpers -- just enough to encode/decode the
// Meshtastic `Data` message (mesh.proto), not a general protobuf library.

void appendVarint(std::vector<std::uint8_t>& out, std::uint64_t value);
void appendTag(std::vector<std::uint8_t>& out, int fieldNumber, int wireType);
void appendBytesField(std::vector<std::uint8_t>& out, int fieldNumber, const std::uint8_t* data, std::size_t length);
void appendVarintField(std::vector<std::uint8_t>& out, int fieldNumber, std::uint64_t value);

// Reads a varint starting at `offset`; advances `offset` past it. Returns
// false (leaving offset unspecified) if the buffer is exhausted first.
bool readVarint(const std::uint8_t* data, std::size_t length, std::size_t& offset, std::uint64_t& value);

// Data message (mesh.proto): only the fields CardMesh actually uses.
struct DataMessage {
    std::uint32_t portnum = 0;
    std::vector<std::uint8_t> payload;
};

std::vector<std::uint8_t> encodeData(const DataMessage& msg);

// Parses field 1 (portnum, varint) and field 2 (payload, bytes); any other
// field is skipped generically so unrecognized/future fields don't break
// decoding.
bool decodeData(const std::uint8_t* data, std::size_t length, DataMessage& out);

// Position message (mesh.proto): only latitude_i/longitude_i (fields 1/2,
// sfixed32, degrees * 1e7), for feeding directly-heard node positions into
// the map.
struct PositionMessage {
    bool hasLatLon = false;
    double latitude = 0.0;
    double longitude = 0.0;
};

bool decodePosition(const std::uint8_t* data, std::size_t length, PositionMessage& out);

// Encodes a fixed position broadcast (see storage::AppSettings::
// fixedPositionEnabled) -- the send-side counterpart to decodePosition
// above, same two sfixed32 fields, nothing else (no altitude/time/sats,
// which CardMesh has no real source for and won't fabricate).
std::vector<std::uint8_t> encodePosition(double latitude, double longitude);

// Telemetry message (telemetry.proto): only DeviceMetrics.battery_level
// (field 1) and .uptime_seconds (field 5), both wrapped in the outer
// Telemetry message's device_metrics field (field 2). Other DeviceMetrics
// fields (voltage, channel_utilization, air_util_tx) are omitted rather
// than fabricated -- CardMesh has no real source for them on this
// hardware. hasBatteryLevel is false when hardware::readBatteryStatus()
// reports no battery present/readable (see HardwareStatus.h), matching
// that function's own "fail closed" convention instead of sending a fake
// value.
struct TelemetryMessage {
    bool hasBatteryLevel = false;
    std::uint32_t batteryLevel = 0;
    bool hasUptimeSeconds = false;
    std::uint32_t uptimeSeconds = 0;
};

std::vector<std::uint8_t> encodeTelemetry(const TelemetryMessage& msg);
bool decodeTelemetry(const std::uint8_t* data, std::size_t length, TelemetryMessage& out);

// User message (mesh.proto): only the fields CardMesh sends in a NodeInfo
// (portnum 4) broadcast -- id (field 1), long_name (field 2), short_name
// (field 3), role (field 7, real Meshtastic firmware's
// Config.DeviceConfig.Role wire values -- see mesh::DeviceRole). Other User
// fields (macaddr, hw_model, public_key, ...) are left at their zero value
// on the wire (omitted entirely, same as encodeData does for an empty
// payload), which real Meshtastic clients treat as "unset" rather than
// rejecting the message.
struct UserMessage {
    std::string id;
    std::string longName;
    std::string shortName;
    std::uint8_t role = 0;  // CLIENT; see mesh::deviceRoleMeshtasticWireValue
};

std::vector<std::uint8_t> encodeUser(const UserMessage& msg);

}  // namespace cardmesh::mesh::pb
