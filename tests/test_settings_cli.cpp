#include "TestRunner.h"
#include "storage/SettingsCli.h"

using cardmesh::storage::AppSettings;
using cardmesh::storage::settingsCliGet;
using cardmesh::storage::settingsCliKeys;
using cardmesh::storage::settingsCliSet;

CARDMESH_TEST_MAIN_BEGIN()

    AppSettings settings;
    std::string error;

    CARDMESH_CHECK(settingsCliSet(settings, "server", "mesh.example.com", error));
    CARDMESH_CHECK(settings.server == "mesh.example.com");

    CARDMESH_CHECK(settingsCliSet(settings, "port", "8443", error));
    CARDMESH_CHECK(settings.port == 8443);

    CARDMESH_CHECK(settingsCliSet(settings, "https", "false", error));
    CARDMESH_CHECK(settings.https == false);
    CARDMESH_CHECK(settingsCliGet(settings, "https") == "false");

    CARDMESH_CHECK(settingsCliSet(settings, "loraNodeNum", "4242", error));
    CARDMESH_CHECK(settings.loraNodeNum == 4242u);

    CARDMESH_CHECK(settingsCliSet(settings, "modemPreset", "MediumFast", error));
    CARDMESH_CHECK(settingsCliGet(settings, "modemPreset") == "MediumFast");

    CARDMESH_CHECK(settingsCliSet(settings, "loraRegion", "EU_868", error));
    CARDMESH_CHECK(settingsCliGet(settings, "loraRegion") == "EU_868");

    CARDMESH_CHECK(settingsCliSet(settings, "ownerShortName", "CP0M", error));
    CARDMESH_CHECK(settingsCliGet(settings, "ownerShortName") == "CP0M");

    CARDMESH_CHECK(settingsCliSet(settings, "ownerLongName", "Max's CardputerZero", error));
    CARDMESH_CHECK(settingsCliGet(settings, "ownerLongName") == "Max's CardputerZero");

    CARDMESH_CHECK(settingsCliSet(settings, "meshCoreDeviceName", "Max's MeshCore Node", error));
    CARDMESH_CHECK(settingsCliGet(settings, "meshCoreDeviceName") == "Max's MeshCore Node");

    // Too long for Meshtastic's own User protobuf field limits: rejected.
    error.clear();
    CARDMESH_CHECK(!settingsCliSet(settings, "ownerShortName", "TOOLONG", error));
    CARDMESH_CHECK(!error.empty());
    CARDMESH_CHECK(settingsCliGet(settings, "ownerShortName") == "CP0M");  // unchanged

    error.clear();
    CARDMESH_CHECK(!settingsCliSet(settings, "ownerLongName",
                                    "this owner long name is far too long to fit", error));
    CARDMESH_CHECK(!error.empty());

    error.clear();
    CARDMESH_CHECK(!settingsCliSet(settings, "meshCoreDeviceName",
                                    "this meshcore device name is far too long to fit", error));
    CARDMESH_CHECK(!error.empty());

    CARDMESH_CHECK(settingsCliSet(settings, "meshCoreIdentitySeedHex",
                                    "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef", error));
    CARDMESH_CHECK(settingsCliGet(settings, "meshCoreIdentitySeedHex") ==
                    "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef");

    // meshCorePublicKey is derived from meshCoreIdentitySeedHex, not a real
    // field -- readable (hex-encoded 32-byte key, so 64 chars) but rejects
    // direct writes.
    {
        const auto pubKey = settingsCliGet(settings, "meshCorePublicKey");
        CARDMESH_CHECK(pubKey.has_value());
        if (pubKey.has_value()) {
            CARDMESH_CHECK(pubKey->size() == 64);
        }
    }
    error.clear();
    CARDMESH_CHECK(!settingsCliSet(settings, "meshCorePublicKey", "00", error));
    CARDMESH_CHECK(!error.empty());

    // Wrong-length seed: rejected, not silently coerced.
    error.clear();
    CARDMESH_CHECK(!settingsCliSet(settings, "meshCoreIdentitySeedHex", "deadbeef", error));
    CARDMESH_CHECK(!error.empty());

    // Empty is valid too -- resets to "not generated yet" (MeshCoreWorker
    // regenerates on its next start()).
    CARDMESH_CHECK(settingsCliSet(settings, "meshCoreIdentitySeedHex", "", error));
    CARDMESH_CHECK(settingsCliGet(settings, "meshCoreIdentitySeedHex") == "");
    CARDMESH_CHECK(settingsCliGet(settings, "meshCorePublicKey") == "");  // nothing to derive from

    // Unknown key: rejected, settings left unchanged, error message set.
    error.clear();
    AppSettings before = settings;
    CARDMESH_CHECK(!settingsCliSet(settings, "notARealKey", "x", error));
    CARDMESH_CHECK(!error.empty());
    CARDMESH_CHECK(settings.server == before.server);

    // Bad value for a known key: rejected, not silently coerced.
    error.clear();
    CARDMESH_CHECK(!settingsCliSet(settings, "port", "not-a-number", error));
    CARDMESH_CHECK(!error.empty());
    CARDMESH_CHECK(settings.port == 8443);  // unchanged

    error.clear();
    CARDMESH_CHECK(!settingsCliSet(settings, "modemPreset", "MediumFastish", error));
    CARDMESH_CHECK(!error.empty());
    CARDMESH_CHECK(settingsCliGet(settings, "modemPreset") == "MediumFast");  // unchanged

    CARDMESH_CHECK(!settingsCliGet(settings, "notARealKey").has_value());

    // Every key settingsCliKeys() lists round-trips through get/set.
    for (const std::string& key : settingsCliKeys()) {
        const auto value = settingsCliGet(settings, key);
        CARDMESH_CHECK(value.has_value());
        if (value.has_value()) {
            std::string roundTripError;
            CARDMESH_CHECK(settingsCliSet(settings, key, *value, roundTripError));
        }
    }

CARDMESH_TEST_MAIN_END()
