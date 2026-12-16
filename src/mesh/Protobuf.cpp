#include "Protobuf.h"

#include <cstring>

namespace cardmesh::mesh::pb {

void appendVarint(std::vector<std::uint8_t>& out, std::uint64_t value) {
    while (value >= 0x80) {
        out.push_back(static_cast<std::uint8_t>(value) | 0x80);
        value >>= 7;
    }
    out.push_back(static_cast<std::uint8_t>(value));
}

void appendTag(std::vector<std::uint8_t>& out, int fieldNumber, int wireType) {
    appendVarint(out, static_cast<std::uint64_t>((fieldNumber << 3) | wireType));
}

void appendBytesField(std::vector<std::uint8_t>& out, int fieldNumber, const std::uint8_t* data, std::size_t length) {
    appendTag(out, fieldNumber, 2);
    appendVarint(out, length);
    out.insert(out.end(), data, data + length);
}

void appendVarintField(std::vector<std::uint8_t>& out, int fieldNumber, std::uint64_t value) {
    appendTag(out, fieldNumber, 0);
    appendVarint(out, value);
}

// sfixed32/fixed32, little-endian on the wire (wire type 5) -- same layout
// decodePosition() already reads back out of latitude_i/longitude_i.
void appendFixed32Field(std::vector<std::uint8_t>& out, int fieldNumber, std::int32_t value) {
    appendTag(out, fieldNumber, 5);
    std::uint8_t bytes[4];
    std::memcpy(bytes, &value, 4);
    out.insert(out.end(), bytes, bytes + 4);
}

bool readVarint(const std::uint8_t* data, std::size_t length, std::size_t& offset, std::uint64_t& value) {
    value = 0;
    int shift = 0;
    while (true) {
        if (offset >= length || shift > 63) {
            return false;
        }
        const std::uint8_t byte = data[offset++];
        value |= static_cast<std::uint64_t>(byte & 0x7f) << shift;
        if ((byte & 0x80) == 0) {
            return true;
        }
        shift += 7;
    }
}

std::vector<std::uint8_t> encodeData(const DataMessage& msg) {
    std::vector<std::uint8_t> out;
    appendVarintField(out, 1, msg.portnum);
    if (!msg.payload.empty()) {
        appendBytesField(out, 2, msg.payload.data(), msg.payload.size());
    }
    return out;
}

bool decodeData(const std::uint8_t* data, std::size_t length, DataMessage& out) {
    std::size_t offset = 0;
    while (offset < length) {
        std::uint64_t tag;
        if (!readVarint(data, length, offset, tag)) {
            return false;
        }
        const int fieldNumber = static_cast<int>(tag >> 3);
        const int wireType = static_cast<int>(tag & 0x7);

        switch (wireType) {
            case 0: {  // varint
                std::uint64_t value;
                if (!readVarint(data, length, offset, value)) {
                    return false;
                }
                if (fieldNumber == 1) {
                    out.portnum = static_cast<std::uint32_t>(value);
                }
                break;
            }
            case 1: {  // fixed64
                if (offset + 8 > length) {
                    return false;
                }
                offset += 8;
                break;
            }
            case 2: {  // length-delimited
                std::uint64_t len;
                if (!readVarint(data, length, offset, len) || offset + len > length) {
                    return false;
                }
                if (fieldNumber == 2) {
                    out.payload.assign(data + offset, data + offset + len);
                }
                offset += static_cast<std::size_t>(len);
                break;
            }
            case 5: {  // fixed32
                if (offset + 4 > length) {
                    return false;
                }
                offset += 4;
                break;
            }
            default:
                return false;  // unsupported/invalid wire type
        }
    }
    return true;
}

bool decodePosition(const std::uint8_t* data, std::size_t length, PositionMessage& out) {
    std::size_t offset = 0;
    std::int32_t latI = 0;
    std::int32_t lonI = 0;
    bool haveLat = false;
    bool haveLon = false;

    while (offset < length) {
        std::uint64_t tag;
        if (!readVarint(data, length, offset, tag)) {
            return false;
        }
        const int fieldNumber = static_cast<int>(tag >> 3);
        const int wireType = static_cast<int>(tag & 0x7);

        switch (wireType) {
            case 0: {
                std::uint64_t value;
                if (!readVarint(data, length, offset, value)) {
                    return false;
                }
                break;
            }
            case 1: {
                if (offset + 8 > length) {
                    return false;
                }
                offset += 8;
                break;
            }
            case 2: {
                std::uint64_t len;
                if (!readVarint(data, length, offset, len) || offset + len > length) {
                    return false;
                }
                offset += static_cast<std::size_t>(len);
                break;
            }
            case 5: {
                if (offset + 4 > length) {
                    return false;
                }
                std::int32_t value;
                std::memcpy(&value, data + offset, 4);  // sfixed32 is little-endian on the wire
                if (fieldNumber == 1) {
                    latI = value;
                    haveLat = true;
                } else if (fieldNumber == 2) {
                    lonI = value;
                    haveLon = true;
                }
                offset += 4;
                break;
            }
            default:
                return false;
        }
    }

    if (haveLat && haveLon) {
        out.hasLatLon = true;
        out.latitude = static_cast<double>(latI) * 1e-7;
        out.longitude = static_cast<double>(lonI) * 1e-7;
    }
    return true;
}

std::vector<std::uint8_t> encodePosition(double latitude, double longitude) {
    std::vector<std::uint8_t> out;
    appendFixed32Field(out, 1, static_cast<std::int32_t>(latitude * 1e7));
    appendFixed32Field(out, 2, static_cast<std::int32_t>(longitude * 1e7));
    return out;
}

std::vector<std::uint8_t> encodeTelemetry(const TelemetryMessage& msg) {
    std::vector<std::uint8_t> deviceMetrics;
    if (msg.hasBatteryLevel) {
        appendVarintField(deviceMetrics, 1, msg.batteryLevel);
    }
    if (msg.hasUptimeSeconds) {
        appendVarintField(deviceMetrics, 5, msg.uptimeSeconds);
    }

    std::vector<std::uint8_t> out;
    if (!deviceMetrics.empty()) {
        appendBytesField(out, 2, deviceMetrics.data(), deviceMetrics.size());
    }
    return out;
}

bool decodeTelemetry(const std::uint8_t* data, std::size_t length, TelemetryMessage& out) {
    std::size_t offset = 0;
    while (offset < length) {
        std::uint64_t tag;
        if (!readVarint(data, length, offset, tag)) {
            return false;
        }
        const int fieldNumber = static_cast<int>(tag >> 3);
        const int wireType = static_cast<int>(tag & 0x7);

        switch (wireType) {
            case 0: {
                std::uint64_t value;
                if (!readVarint(data, length, offset, value)) {
                    return false;
                }
                break;
            }
            case 1: {
                if (offset + 8 > length) {
                    return false;
                }
                offset += 8;
                break;
            }
            case 2: {
                std::uint64_t len;
                if (!readVarint(data, length, offset, len) || offset + len > length) {
                    return false;
                }
                if (fieldNumber == 2) {
                    // device_metrics submessage -- same tag/varint parsing,
                    // just over the embedded slice.
                    std::size_t innerOffset = 0;
                    const std::uint8_t* inner = data + offset;
                    const std::size_t innerLength = static_cast<std::size_t>(len);
                    while (innerOffset < innerLength) {
                        std::uint64_t innerTag;
                        if (!readVarint(inner, innerLength, innerOffset, innerTag)) {
                            return false;
                        }
                        const int innerField = static_cast<int>(innerTag >> 3);
                        const int innerWireType = static_cast<int>(innerTag & 0x7);
                        if (innerWireType == 0) {
                            std::uint64_t innerValue;
                            if (!readVarint(inner, innerLength, innerOffset, innerValue)) {
                                return false;
                            }
                            if (innerField == 1) {
                                out.hasBatteryLevel = true;
                                out.batteryLevel = static_cast<std::uint32_t>(innerValue);
                            } else if (innerField == 5) {
                                out.hasUptimeSeconds = true;
                                out.uptimeSeconds = static_cast<std::uint32_t>(innerValue);
                            }
                        } else if (innerWireType == 5) {
                            if (innerOffset + 4 > innerLength) {
                                return false;
                            }
                            innerOffset += 4;  // voltage/channel_utilization/air_util_tx -- not modeled
                        } else {
                            return false;
                        }
                    }
                }
                offset += static_cast<std::size_t>(len);
                break;
            }
            case 5: {
                if (offset + 4 > length) {
                    return false;
                }
                offset += 4;
                break;
            }
            default:
                return false;
        }
    }
    return true;
}

std::vector<std::uint8_t> encodeUser(const UserMessage& msg) {
    std::vector<std::uint8_t> out;
    if (!msg.id.empty()) {
        appendBytesField(out, 1, reinterpret_cast<const std::uint8_t*>(msg.id.data()), msg.id.size());
    }
    if (!msg.longName.empty()) {
        appendBytesField(out, 2, reinterpret_cast<const std::uint8_t*>(msg.longName.data()), msg.longName.size());
    }
    if (!msg.shortName.empty()) {
        appendBytesField(out, 3, reinterpret_cast<const std::uint8_t*>(msg.shortName.data()), msg.shortName.size());
    }
    if (msg.role != 0) {
        appendVarintField(out, 7, msg.role);
    }
    return out;
}

}  // namespace cardmesh::mesh::pb
