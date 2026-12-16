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

CARDMESH_TEST_MAIN_END()
