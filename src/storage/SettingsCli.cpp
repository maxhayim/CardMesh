#include "storage/SettingsCli.h"

#include <array>
#include <cctype>
#include <charconv>

#include "mesh/LoraRegions.h"
#include "mesh/ModemPresets.h"

namespace cardmesh::storage {

namespace {

constexpr std::array<const char*, 11> kKeys = {
    "server",          "port",         "https",      "token",     "preferredSource", "tileServerTemplate",
    "autoUpdateCheck", "loraNodeNum",  "homeScreenIsDashboard",    "loraRegion",      "modemPreset",
};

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

std::string boolToString(bool value) { return value ? "true" : "false"; }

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
    return std::nullopt;
}

}  // namespace cardmesh::storage
