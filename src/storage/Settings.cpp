#include "Settings.h"

#include <sys/stat.h>

#include <cstdlib>
#include <filesystem>
#include <fstream>

#include <nlohmann/json.hpp>

namespace cardmesh::storage {

namespace fs = std::filesystem;

std::string Settings::defaultConfigPath() {
    const char* home = std::getenv("HOME");
    const fs::path base = (home != nullptr) ? fs::path(home) : fs::path(".");
    return (base / ".config" / "cardmesh" / "config.json").string();
}

std::optional<AppSettings> Settings::load(const std::string& path) {
    std::ifstream file(path);
    if (!file.is_open()) {
        return std::nullopt;
    }

    try {
        nlohmann::json json;
        file >> json;

        AppSettings settings;
        settings.server = json.value("server", "");
        settings.port = json.value("port", 443);
        settings.https = json.value("https", true);
        settings.apiToken = json.value("token", "");
        settings.preferredSource = json.value("preferredSource", "");
        settings.tileServerTemplate =
            json.value("tileServerTemplate", AppSettings().tileServerTemplate);
        settings.autoUpdateCheck = json.value("autoUpdateCheck", AppSettings().autoUpdateCheck);
        settings.loraNodeNum = json.value("loraNodeNum", AppSettings().loraNodeNum);
        settings.homeScreenIsDashboard =
            json.value("homeScreenIsDashboard", AppSettings().homeScreenIsDashboard);
        settings.loraRegion =
            cardmesh::mesh::loraRegionFromConfigName(json.value("loraRegion", std::string()));
        settings.modemPreset =
            cardmesh::mesh::modemPresetFromConfigName(json.value("modemPreset", std::string()));
        settings.ownerShortName = json.value("ownerShortName", "");
        settings.ownerLongName = json.value("ownerLongName", "");
        settings.meshCoreDeviceName = json.value("meshCoreDeviceName", "");
        settings.meshtasticEnabled = json.value("meshtasticEnabled", AppSettings().meshtasticEnabled);
        settings.meshCoreEnabled = json.value("meshCoreEnabled", AppSettings().meshCoreEnabled);
        settings.meshCoreAutoAdvert = json.value("meshCoreAutoAdvert", AppSettings().meshCoreAutoAdvert);
        settings.meshCoreIdentitySeedHex = json.value("meshCoreIdentitySeedHex", "");
        settings.hopLimit = json.value("hopLimit", AppSettings().hopLimit);
        if (settings.hopLimit > 7) {
            settings.hopLimit = 7;
        }
        settings.fixedPositionEnabled = json.value("fixedPositionEnabled", AppSettings().fixedPositionEnabled);
        settings.fixedLatitude = json.value("fixedLatitude", AppSettings().fixedLatitude);
        settings.fixedLongitude = json.value("fixedLongitude", AppSettings().fixedLongitude);
        settings.deviceRole = cardmesh::mesh::deviceRoleFromConfigName(json.value("deviceRole", std::string()));
        if (json.contains("meshCoreContacts") && json["meshCoreContacts"].is_array()) {
            for (const auto& entry : json["meshCoreContacts"]) {
                MeshCoreContact contact;
                contact.name = entry.value("name", "");
                contact.publicKeyHex = entry.value("publicKeyHex", "");
                settings.meshCoreContacts.push_back(contact);
            }
        }
        if (json.contains("meshCoreChannels") && json["meshCoreChannels"].is_array()) {
            for (const auto& entry : json["meshCoreChannels"]) {
                MeshCoreChannelConfig channel;
                channel.name = entry.value("name", "");
                channel.secretHex = entry.value("secretHex", "");
                settings.meshCoreChannels.push_back(channel);
            }
        }
        return settings;
    } catch (const nlohmann::json::exception&) {
        return std::nullopt;
    }
}

bool Settings::save(const AppSettings& settings, const std::string& path) {
    const fs::path filePath(path);

    std::error_code ec;
    fs::create_directories(filePath.parent_path(), ec);
    if (ec) {
        return false;
    }

    nlohmann::json json;
    json["server"] = settings.server;
    json["port"] = settings.port;
    json["https"] = settings.https;
    json["token"] = settings.apiToken;
    json["preferredSource"] = settings.preferredSource;
    json["tileServerTemplate"] = settings.tileServerTemplate;
    json["autoUpdateCheck"] = settings.autoUpdateCheck;
    json["loraNodeNum"] = settings.loraNodeNum;
    json["homeScreenIsDashboard"] = settings.homeScreenIsDashboard;
    json["loraRegion"] = cardmesh::mesh::loraRegionConfigName(settings.loraRegion);
    json["modemPreset"] = cardmesh::mesh::modemPresetConfigName(settings.modemPreset);
    json["ownerShortName"] = settings.ownerShortName;
    json["ownerLongName"] = settings.ownerLongName;
    json["meshCoreDeviceName"] = settings.meshCoreDeviceName;
    json["meshtasticEnabled"] = settings.meshtasticEnabled;
    json["meshCoreEnabled"] = settings.meshCoreEnabled;
    json["meshCoreAutoAdvert"] = settings.meshCoreAutoAdvert;
    json["meshCoreIdentitySeedHex"] = settings.meshCoreIdentitySeedHex;
    json["hopLimit"] = settings.hopLimit;
    json["fixedPositionEnabled"] = settings.fixedPositionEnabled;
    json["fixedLatitude"] = settings.fixedLatitude;
    json["fixedLongitude"] = settings.fixedLongitude;
    json["deviceRole"] = cardmesh::mesh::deviceRoleConfigName(settings.deviceRole);
    {
        nlohmann::json contacts = nlohmann::json::array();
        for (const auto& contact : settings.meshCoreContacts) {
            contacts.push_back({{"name", contact.name}, {"publicKeyHex", contact.publicKeyHex}});
        }
        json["meshCoreContacts"] = contacts;
    }
    {
        nlohmann::json meshCoreChannels = nlohmann::json::array();
        for (const auto& channel : settings.meshCoreChannels) {
            meshCoreChannels.push_back({{"name", channel.name}, {"secretHex", channel.secretHex}});
        }
        json["meshCoreChannels"] = meshCoreChannels;
    }

    std::ofstream file(path, std::ios::trunc);
    if (!file.is_open()) {
        return false;
    }
    file << json.dump(2);
    file.close();

    return chmod(path.c_str(), S_IRUSR | S_IWUSR) == 0;
}

}  // namespace cardmesh::storage
