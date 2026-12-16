#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>

#include "TestRunner.h"
#include "mesh/Ed25519.h"
#include "mesh/MeshCoreCrypto.h"

using namespace cardmesh::mesh;

CARDMESH_TEST_MAIN_BEGIN()

    std::uint8_t seedA[32];
    std::uint8_t seedB[32];
    for (int i = 0; i < 32; ++i) {
        seedA[i] = static_cast<std::uint8_t>(i);
        seedB[i] = static_cast<std::uint8_t>(0xFF - i);
    }
    std::uint8_t pubA[32];
    std::uint8_t pubB[32];
    ed25519CreateKeypair(seedA, pubA);
    ed25519CreateKeypair(seedB, pubB);

    const std::string text = "Hello from Cardputer Zero.";
    const std::uint32_t timestamp = 1734000000;

    // A -> B: encode with A's seed/pubkey and B's public key, decode with
    // B's seed/pubkey and A's public key.
    const auto payload = encodeMeshCoreDirectText(pubB, seedA, pubA, text, timestamp);

    DecodedMeshCoreDirectText decoded;
    CARDMESH_CHECK(decodeMeshCoreDirectText(pubA, seedB, pubB, payload.data(), payload.size(), decoded));
    CARDMESH_CHECK(decoded.text == text);
    CARDMESH_CHECK(decoded.timestamp == timestamp);

    // Wrong recipient identity (C instead of B) can't decode it.
    std::uint8_t seedC[32];
    for (int i = 0; i < 32; ++i) seedC[i] = static_cast<std::uint8_t>(i * 3 + 1);
    std::uint8_t pubC[32];
    ed25519CreateKeypair(seedC, pubC);
    DecodedMeshCoreDirectText wrongRecipient;
    CARDMESH_CHECK(!decodeMeshCoreDirectText(pubA, seedC, pubC, payload.data(), payload.size(), wrongRecipient));

    // Tampered ciphertext fails the MAC check.
    auto tampered = payload;
    tampered.back() ^= 0x01;
    DecodedMeshCoreDirectText fromTampered;
    CARDMESH_CHECK(!decodeMeshCoreDirectText(pubA, seedB, pubB, tampered.data(), tampered.size(), fromTampered));

    // Truncated payload is rejected, not read out of bounds.
    DecodedMeshCoreDirectText fromTruncated;
    CARDMESH_CHECK(!decodeMeshCoreDirectText(pubA, seedB, pubB, payload.data(), 3, fromTruncated));

    // Advert round-trip: name only (no position), matching CardMesh's
    // original behavior before fixed-position support existed.
    const auto advertNoPos = encodeMeshCoreAdvert(pubA, seedA, timestamp, "CP0M5");
    DecodedMeshCoreAdvert decodedNoPos;
    CARDMESH_CHECK(decodeMeshCoreAdvert(advertNoPos.data(), advertNoPos.size(), decodedNoPos));
    CARDMESH_CHECK(decodedNoPos.name == "CP0M5");
    CARDMESH_CHECK(!decodedNoPos.hasPosition);
    CARDMESH_CHECK(std::memcmp(decodedNoPos.publicKey, pubA, 32) == 0);
    CARDMESH_CHECK(decodedNoPos.timestamp == timestamp);

    // Advert round-trip: name + fixed position (ADV_LATLON_MASK), the new
    // v0.3.20+ behavior.
    const auto advertWithPos = encodeMeshCoreAdvert(pubA, seedA, timestamp, "CP0M5", /*hasPosition=*/true,
                                                      37.7749, -122.4194);
    DecodedMeshCoreAdvert decodedWithPos;
    CARDMESH_CHECK(decodeMeshCoreAdvert(advertWithPos.data(), advertWithPos.size(), decodedWithPos));
    CARDMESH_CHECK(decodedWithPos.hasPosition);
    CARDMESH_CHECK(decodedWithPos.name == "CP0M5");
    // 1e-6 degree encoding -- allow a tiny rounding tolerance, not exact
    // double equality.
    CARDMESH_CHECK(std::abs(decodedWithPos.latitude - 37.7749) < 1e-5);
    CARDMESH_CHECK(std::abs(decodedWithPos.longitude - (-122.4194)) < 1e-5);

    // Truncated advert (flags byte claims lat/lon, but the buffer is cut
    // off partway through it) is rejected, not read out of bounds. 100
    // (fixed header) + 1 (flags) + 2 (partial lat) = 103 bytes, short of
    // the 8 full lat/lon bytes the flags byte promises.
    auto truncatedAdvert = advertWithPos;
    truncatedAdvert.resize(103);
    DecodedMeshCoreAdvert fromTruncatedAdvert;
    CARDMESH_CHECK(!decodeMeshCoreAdvert(truncatedAdvert.data(), truncatedAdvert.size(), fromTruncatedAdvert));

CARDMESH_TEST_MAIN_END()
