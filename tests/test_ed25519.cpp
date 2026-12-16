#include <cstdio>
#include <string>
#include <vector>

#include "TestRunner.h"
#include "mesh/Ed25519.h"
#include "mesh/Sha512.h"

namespace {

std::string toHex(const std::uint8_t* data, std::size_t length) {
    static const char* kHexDigits = "0123456789abcdef";
    std::string out;
    out.reserve(length * 2);
    for (std::size_t i = 0; i < length; ++i) {
        out += kHexDigits[data[i] >> 4];
        out += kHexDigits[data[i] & 0x0F];
    }
    return out;
}

int hexNibble(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return c - 'A' + 10;
}

std::vector<std::uint8_t> fromHex(const std::string& hex) {
    std::vector<std::uint8_t> out(hex.size() / 2);
    for (std::size_t i = 0; i < out.size(); ++i) {
        out[i] = static_cast<std::uint8_t>((hexNibble(hex[i * 2]) << 4) | hexNibble(hex[i * 2 + 1]));
    }
    return out;
}

}  // namespace

CARDMESH_TEST_MAIN_BEGIN()

    // SHA-512, against the official NIST test vectors (empty string, "abc").
    {
        std::uint8_t digest[cardmesh::mesh::kSha512DigestSize];
        cardmesh::mesh::sha512(nullptr, 0, digest);
        CARDMESH_CHECK(toHex(digest, 64) ==
                        "cf83e1357eefb8bdf1542850d66d8007d620e4050b5715dc83f4a921d36ce9c"
                        "e47d0d13c5d85f2b0ff8318d2877eec2f63b931bd47417a81a538327af927da3e");
    }
    {
        const char* msg = "abc";
        std::uint8_t digest[cardmesh::mesh::kSha512DigestSize];
        cardmesh::mesh::sha512(reinterpret_cast<const std::uint8_t*>(msg), 3, digest);
        CARDMESH_CHECK(toHex(digest, 64) ==
                        "ddaf35a193617abacc417349ae20413112e6fa4e89a97ea20a9eeee64b55d39"
                        "a2192992a274fc1a836ba3c23a3feebbd454d4423643ce80e2a9ac94fa54ca49f");
    }

    // Ed25519 keypair derivation + signing, against vectors cross-checked
    // during development against Python's `cryptography` library's
    // Ed25519 implementation (see Ed25519.h) across ~80 random
    // seeds/messages; these three (all-zero seed/empty message, all-0xff
    // seed/short message, sequential-byte seed/longer message) are a fixed
    // regression sample of that.
    struct Vector {
        const char* seedHex;
        const char* publicKeyHex;
        const char* msg;
        const char* signatureHex;
    };
    const Vector vectors[] = {
        {"0000000000000000000000000000000000000000000000000000000000000000",
         "3b6a27bcceb6a42d62a3a8d02a6f0d73653215771de243a63ac048a18b59da29", "",
         "8f895b3cafe2c9506039d0e2a66382568004674fe8d237785092e40d6aaf483e4fc60168705f31f101596138ce21aa"
         "357c0d32a064f423dc3ee4aa3abf53f803"},
        {"ffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff",
         "76a1592044a6e4f511265bca73a604d90b0529d1df602be30a19a9257660d1f5", "hello",
         "e2f96241424c916e822049d12a00e6227c583596beada2c69c1e0d62e58a4e24f225bd34fbd96135bb76ebf0635f7ed"
         "fd3f7777f8e30e6b704ea144c495f4307"},
        {"000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f",
         "03a107bff3ce10be1d70dd18e74bc09967e4d6309ba50d5f1ddc8664125531b8", "The quick brown fox",
         "ca64bccd525c9594e76086701406b8704bc5ff25fb5729176b420f4991a2532d7e7e380ffc5314eb1d11829e68378f7"
         "8035016c93d5f55d7fb280b3a74f13800"},
    };

    for (const auto& v : vectors) {
        const auto seed = fromHex(v.seedHex);
        CARDMESH_CHECK(seed.size() == 32);

        std::uint8_t publicKey[32];
        cardmesh::mesh::ed25519CreateKeypair(seed.data(), publicKey);
        CARDMESH_CHECK(toHex(publicKey, 32) == v.publicKeyHex);

        const std::string msg(v.msg);
        std::uint8_t signature[64];
        cardmesh::mesh::ed25519Sign(seed.data(), reinterpret_cast<const std::uint8_t*>(msg.data()), msg.size(),
                                     publicKey, signature);
        CARDMESH_CHECK(toHex(signature, 64) == v.signatureHex);
    }

    // ed25519KeyExchange (X25519 ECDH over the two parties' Ed25519
    // identities, for MeshCore direct-message encryption): symmetric
    // (both directions give the same secret) and matches a fixed vector
    // cross-checked against an independent from-scratch Python
    // implementation (see Ed25519.h) during development.
    {
        const auto seedA = fromHex("0000000000000000000000000000000000000000000000000000000000000000");
        const auto seedB = fromHex("000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f");

        std::uint8_t pubA[32];
        std::uint8_t pubB[32];
        cardmesh::mesh::ed25519CreateKeypair(seedA.data(), pubA);
        cardmesh::mesh::ed25519CreateKeypair(seedB.data(), pubB);

        std::uint8_t secretAB[32];
        std::uint8_t secretBA[32];
        cardmesh::mesh::ed25519KeyExchange(seedA.data(), pubB, secretAB);
        cardmesh::mesh::ed25519KeyExchange(seedB.data(), pubA, secretBA);

        CARDMESH_CHECK(toHex(secretAB, 32) == toHex(secretBA, 32));
        CARDMESH_CHECK(toHex(secretAB, 32) ==
                        "9249f961d5a2a6075f8b0f81505f8faf7d56e4b2edea599b6b967edbc78ed64e");
    }

CARDMESH_TEST_MAIN_END()
