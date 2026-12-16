#include <sys/stat.h>

#include <cstdio>
#include <filesystem>

#include "TestRunner.h"
#include "storage/Settings.h"

using cardmesh::storage::AppSettings;
using cardmesh::storage::Settings;

CARDMESH_TEST_MAIN_BEGIN()

    const std::string path = (std::filesystem::temp_directory_path() / "cardmesh_test_config.json").string();
    std::filesystem::remove(path);

    CARDMESH_CHECK(!Settings::load(path).has_value());

    AppSettings settings;
    settings.server = "mesh.example.com";
    settings.port = 443;
    settings.https = true;
    settings.apiToken = "secret-token";
    settings.preferredSource = "default";
    settings.ownerShortName = "CP0M";
    settings.ownerLongName = "Max's CardputerZero";
    settings.meshCoreDeviceName = "Max's MeshCore Node";
    settings.meshCoreIdentitySeedHex = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";
    settings.deviceRole = cardmesh::mesh::DeviceRole::Router;
    settings.meshCoreChannels.push_back({"Family", "00112233445566778899aabbccddeeff"});

    CARDMESH_CHECK(Settings::save(settings, path));

    struct stat info{};
    CARDMESH_CHECK(stat(path.c_str(), &info) == 0);
    CARDMESH_CHECK((info.st_mode & 0777) == 0600);

    const auto loaded = Settings::load(path);
    CARDMESH_CHECK(loaded.has_value());
    if (loaded.has_value()) {
        CARDMESH_CHECK(loaded->server == settings.server);
        CARDMESH_CHECK(loaded->port == settings.port);
        CARDMESH_CHECK(loaded->apiToken == settings.apiToken);
        CARDMESH_CHECK(loaded->preferredSource == settings.preferredSource);
        CARDMESH_CHECK(loaded->ownerShortName == settings.ownerShortName);
        CARDMESH_CHECK(loaded->ownerLongName == settings.ownerLongName);
        CARDMESH_CHECK(loaded->meshCoreDeviceName == settings.meshCoreDeviceName);
        CARDMESH_CHECK(loaded->deviceRole == settings.deviceRole);
        CARDMESH_CHECK(loaded->meshCoreChannels.size() == 1);
        if (loaded->meshCoreChannels.size() == 1) {
            CARDMESH_CHECK(loaded->meshCoreChannels[0].name == "Family");
            CARDMESH_CHECK(loaded->meshCoreChannels[0].secretHex == "00112233445566778899aabbccddeeff");
        }
    }

    std::filesystem::remove(path);

CARDMESH_TEST_MAIN_END()
