#include "storage/SettingsCli.h"

#include <array>
#include <cctype>
#include <cerrno>
#include <charconv>
#include <cstdlib>

#include "mesh/DeviceRole.h"
#include "mesh/Ed25519.h"
#include "mesh/LoraRegions.h"
#include "mesh/ModemPresets.h"

namespace cardmesh::storage {

namespace {

constexpr std::array<const char*, 23> kKeys = {
    "server",          "port",         "https",      "token",     "preferredSource", "tileServerTemplate",
    "autoUpdateCheck", "loraNodeNum",  "homeScreenIsDashboard",    "loraRegion",      "modemPreset",
    "ownerShortName",  "ownerLongName", "meshCoreDeviceName", "meshCoreIdentitySeedHex",
    "meshtasticEnabled", "meshCoreEnabled", "meshCoreAutoAdvert",
    "hopLimit", "fixedPositionEnabled", "fixedLatitude", "fixedLongitude", "deviceRole",
};
// "meshCorePublicKey" is deliberately NOT in kKeys (so it's not listed by
// --list and not exercised by the generic get/set round-trip test below) --
// it's a read-only value derived from meshCoreIdentitySeedHex, not an
// independent setting. Still reachable directly via `--get
// meshCorePublicKey`, which is the whole point of adding it.

// Real Meshtastic's own User protobuf limits (mesh.proto's nanopb
// max_size), so a name this device sends in a NodeInfo broadcast can't
// overflow a real Meshtastic client's fixed-size buffer on receipt.
constexpr std::size_t kShortNameMaxLength = 4;
constexpr std::size_t kLongNameMaxLength = 40;

bool parseBool(const std::string& value, bool& out) {
    std::string lower = value;
    for (char& c : lower) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    if (lower == "true" || lower == "1" || lower == "yes") {
        out = true;
        return true;
    }
    if (lower == "false" || lower == "0" || lower == "no") {
        out = false;
        return true;
    }
    return false;
}

template <typename T>
bool parseInteger(const std::string& value, T& out) {
    if (value.empty()) {
        return false;
    }
    const auto result = std::from_chars(value.data(), value.data() + value.size(), out);
    return result.ec == std::errc{} && result.ptr == value.data() + value.size();
}

// Not std::from_chars<double> -- unlike the integer overload above, the
// floating-point overload isn't reliably available across the libstdc++
// versions this cross-compiles against, so this uses strtod instead.
bool parseDouble(const std::string& value, double& out) {
    if (value.empty()) {
        return false;
    }
    char* end = nullptr;
    errno = 0;
    const double parsed = std::strtod(value.c_str(), &end);
    if (end != value.c_str() + value.size() || errno == ERANGE) {
        return false;
    }
    out = parsed;
    return true;
}

std::string boolToString(bool value) { return value ? "true" : "false"; }

bool isHexChar(char c) {
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

// Empty is valid too -- that's how meshCoreIdentitySeedHex gets reset back
// to "not generated yet" (MeshCoreWorker::ensureIdentity regenerates on the
// next start()).
bool isValidHexSeed(const std::string& value) {
    if (value.empty()) return true;
    if (value.size() != 64) return false;
    for (char c : value) {
        if (!isHexChar(c)) return false;
    }
    return true;
}

int hexNibble(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return c - 'A' + 10;
}

void hexDecode32(const std::string& hex, std::uint8_t out[32]) {
    for (int i = 0; i < 32; ++i) {
        out[i] = static_cast<std::uint8_t>((hexNibble(hex[i * 2]) << 4) | hexNibble(hex[i * 2 + 1]));
    }
}

std::string hexEncode(const std::uint8_t* data, std::size_t length) {
    static const char* kHexDigits = "0123456789abcdef";
    std::string out;
    out.reserve(length * 2);
    for (std::size_t i = 0; i < length; ++i) {
        out += kHexDigits[data[i] >> 4];
        out += kHexDigits[data[i] & 0x0F];
    }
    return out;
}

}  // namespace

std::vector<std::string> settingsCliKeys() { return std::vector<std::string>(kKeys.begin(), kKeys.end()); }

bool settingsCliSet(AppSettings& settings, const std::string& key, const std::string& value, std::string& error) {
    if (key == "server") {
        settings.server = value;
    } else if (key == "port") {
        int port = 0;
        if (!parseInteger(value, port)) {
            error = "port must be an integer";
            return false;
        }
        settings.port = port;
    } else if (key == "https") {
        bool https = false;
        if (!parseBool(value, https)) {
            error = "https must be true/false";
            return false;
        }
        settings.https = https;
    } else if (key == "token") {
        settings.apiToken = value;
    } else if (key == "preferredSource") {
        settings.preferredSource = value;
    } else if (key == "tileServerTemplate") {
        settings.tileServerTemplate = value;
    } else if (key == "autoUpdateCheck") {
        bool autoUpdateCheck = false;
        if (!parseBool(value, autoUpdateCheck)) {
            error = "autoUpdateCheck must be true/false";
            return false;
        }
        settings.autoUpdateCheck = autoUpdateCheck;
    } else if (key == "loraNodeNum") {
        std::uint32_t nodeNum = 0;
        if (!parseInteger(value, nodeNum)) {
            error = "loraNodeNum must be a non-negative integer";
            return false;
        }
        settings.loraNodeNum = nodeNum;
    } else if (key == "homeScreenIsDashboard") {
        bool dashboard = false;
        if (!parseBool(value, dashboard)) {
            error = "homeScreenIsDashboard must be true/false";
            return false;
        }
        settings.homeScreenIsDashboard = dashboard;
    } else if (key == "loraRegion") {
        const auto region = cardmesh::mesh::loraRegionFromConfigName(value);
        if (cardmesh::mesh::loraRegionConfigName(region) != value) {
            error = "unknown loraRegion \"" + value + "\"";
            return false;
        }
        settings.loraRegion = region;
    } else if (key == "modemPreset") {
        const auto preset = cardmesh::mesh::modemPresetFromConfigName(value);
        if (cardmesh::mesh::modemPresetConfigName(preset) != value) {
            error = "unknown modemPreset \"" + value + "\"";
            return false;
        }
        settings.modemPreset = preset;
    } else if (key == "deviceRole") {
        const auto role = cardmesh::mesh::deviceRoleFromConfigName(value);
        if (cardmesh::mesh::deviceRoleConfigName(role) != value) {
            error = "unknown deviceRole \"" + value + "\"";
            return false;
        }
        settings.deviceRole = role;
    } else if (key == "ownerShortName") {
        if (value.size() > kShortNameMaxLength) {
            error = "ownerShortName must be at most " + std::to_string(kShortNameMaxLength) + " characters";
            return false;
        }
        settings.ownerShortName = value;
    } else if (key == "ownerLongName") {
        if (value.size() > kLongNameMaxLength) {
            error = "ownerLongName must be at most " + std::to_string(kLongNameMaxLength) + " characters";
            return false;
        }
        settings.ownerLongName = value;
    } else if (key == "meshCoreDeviceName") {
        // MeshCore's own protocol has no hard length limit on a group-text
        // sender name (just zero-padded to a 16-byte boundary, see
        // encodeMeshCoreGroupText) -- capped at the same length as
        // ownerLongName anyway, so one very long name can't bloat every
        // message this device sends.
        if (value.size() > kLongNameMaxLength) {
            error = "meshCoreDeviceName must be at most " + std::to_string(kLongNameMaxLength) + " characters";
            return false;
        }
        settings.meshCoreDeviceName = value;
    } else if (key == "meshCoreIdentitySeedHex") {
        if (!isValidHexSeed(value)) {
            error = "meshCoreIdentitySeedHex must be empty (to regenerate) or exactly 64 hex characters";
            return false;
        }
        settings.meshCoreIdentitySeedHex = value;
    } else if (key == "meshCorePublicKey") {
        error = "meshCorePublicKey is derived from meshCoreIdentitySeedHex, not directly settable";
        return false;
    } else if (key == "meshtasticEnabled") {
        bool enabled = false;
        if (!parseBool(value, enabled)) {
            error = "meshtasticEnabled must be true/false";
            return false;
        }
        settings.meshtasticEnabled = enabled;
    } else if (key == "meshCoreEnabled") {
        bool enabled = false;
        if (!parseBool(value, enabled)) {
            error = "meshCoreEnabled must be true/false";
            return false;
        }
        settings.meshCoreEnabled = enabled;
    } else if (key == "meshCoreAutoAdvert") {
        bool enabled = false;
        if (!parseBool(value, enabled)) {
            error = "meshCoreAutoAdvert must be true/false";
            return false;
        }
        settings.meshCoreAutoAdvert = enabled;
    } else if (key == "hopLimit") {
        int hopLimit = 0;
        if (!parseInteger(value, hopLimit) || hopLimit < 0 || hopLimit > 7) {
            error = "hopLimit must be an integer from 0 to 7";
            return false;
        }
        settings.hopLimit = static_cast<std::uint8_t>(hopLimit);
    } else if (key == "fixedPositionEnabled") {
        bool enabled = false;
        if (!parseBool(value, enabled)) {
            error = "fixedPositionEnabled must be true/false";
            return false;
        }
        settings.fixedPositionEnabled = enabled;
    } else if (key == "fixedLatitude") {
        double latitude = 0.0;
        if (!parseDouble(value, latitude) || latitude < -90.0 || latitude > 90.0) {
            error = "fixedLatitude must be a number from -90 to 90";
            return false;
        }
        settings.fixedLatitude = latitude;
    } else if (key == "fixedLongitude") {
        double longitude = 0.0;
        if (!parseDouble(value, longitude) || longitude < -180.0 || longitude > 180.0) {
            error = "fixedLongitude must be a number from -180 to 180";
            return false;
        }
        settings.fixedLongitude = longitude;
    } else {
        error = "unknown setting \"" + key + "\"";
        return false;
    }
    return true;
}

std::optional<std::string> settingsCliGet(const AppSettings& settings, const std::string& key) {
    if (key == "server") return settings.server;
    if (key == "port") return std::to_string(settings.port);
    if (key == "https") return boolToString(settings.https);
    if (key == "token") return settings.apiToken;
    if (key == "preferredSource") return settings.preferredSource;
    if (key == "tileServerTemplate") return settings.tileServerTemplate;
    if (key == "autoUpdateCheck") return boolToString(settings.autoUpdateCheck);
    if (key == "loraNodeNum") return std::to_string(settings.loraNodeNum);
    if (key == "homeScreenIsDashboard") return boolToString(settings.homeScreenIsDashboard);
    if (key == "loraRegion") return std::string(cardmesh::mesh::loraRegionConfigName(settings.loraRegion));
    if (key == "modemPreset") return std::string(cardmesh::mesh::modemPresetConfigName(settings.modemPreset));
    if (key == "deviceRole") return std::string(cardmesh::mesh::deviceRoleConfigName(settings.deviceRole));
    if (key == "ownerShortName") return settings.ownerShortName;
    if (key == "ownerLongName") return settings.ownerLongName;
    if (key == "meshCoreDeviceName") return settings.meshCoreDeviceName;
    if (key == "meshtasticEnabled") return boolToString(settings.meshtasticEnabled);
    if (key == "meshCoreEnabled") return boolToString(settings.meshCoreEnabled);
    if (key == "meshCoreAutoAdvert") return boolToString(settings.meshCoreAutoAdvert);
    if (key == "hopLimit") return std::to_string(settings.hopLimit);
    if (key == "fixedPositionEnabled") return boolToString(settings.fixedPositionEnabled);
    if (key == "fixedLatitude") return std::to_string(settings.fixedLatitude);
    if (key == "fixedLongitude") return std::to_string(settings.fixedLongitude);
    if (key == "meshCoreIdentitySeedHex") return settings.meshCoreIdentitySeedHex;
    if (key == "meshCorePublicKey") {
        if (settings.meshCoreIdentitySeedHex.size() != 64) {
            return std::string();  // not generated yet -- see MeshCoreWorker::ensureIdentity
        }
        std::uint8_t seed[32];
        hexDecode32(settings.meshCoreIdentitySeedHex, seed);
        std::uint8_t publicKey[32];
        cardmesh::mesh::ed25519CreateKeypair(seed, publicKey);
        return hexEncode(publicKey, 32);
    }
    return std::nullopt;
}

}  // namespace cardmesh::storage
