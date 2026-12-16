#include "MeshCoreCrypto.h"

#include <cstring>

#include "Aes.h"
#include "Ed25519.h"
#include "Sha256.h"

namespace cardmesh::mesh {

namespace {

constexpr std::size_t kChannelHashSize = 1;
constexpr std::size_t kMacSize = 2;
constexpr std::size_t kAesBlockSize = 16;
constexpr std::size_t kGroupTextHeaderSize = 5;  // timestamp(4 LE) + flags(1)
constexpr std::size_t kSecretBufferSize = 32;    // HMAC key: PSK zero-padded to 32 bytes

void secretToKeys(const std::uint8_t secret[16], AesEcb& aes, std::uint8_t hmacKey[kSecretBufferSize]) {
    aes.setKey(secret, 16);
    std::memset(hmacKey, 0, kSecretBufferSize);
    std::memcpy(hmacKey, secret, 16);
}

}  // namespace

std::uint8_t meshCoreChannelHash(const std::uint8_t secret[16]) {
    std::uint8_t digest[kSha256DigestSize];
    sha256(secret, 16, digest);
    return digest[0];
}

std::vector<std::uint8_t> encodeMeshCoreGroupText(const std::uint8_t secret[16], const std::string& senderName,
                                                   const std::string& text, std::uint32_t timestamp) {
    AesEcb aes;
    std::uint8_t hmacKey[kSecretBufferSize];
    secretToKeys(secret, aes, hmacKey);

    const std::string body = senderName + ": " + text;
    const std::size_t rawLen = kGroupTextHeaderSize + body.size();
    const std::size_t paddedLen = ((rawLen + kAesBlockSize - 1) / kAesBlockSize) * kAesBlockSize;

    std::vector<std::uint8_t> plain(paddedLen, 0);
    plain[0] = static_cast<std::uint8_t>(timestamp);
    plain[1] = static_cast<std::uint8_t>(timestamp >> 8);
    plain[2] = static_cast<std::uint8_t>(timestamp >> 16);
    plain[3] = static_cast<std::uint8_t>(timestamp >> 24);
    plain[4] = 0x00;  // TXT_TYPE_PLAIN, attempt 0
    std::memcpy(plain.data() + kGroupTextHeaderSize, body.data(), body.size());

    std::vector<std::uint8_t> ciphertext = plain;
    aes.encrypt(ciphertext.data(), ciphertext.size());

    std::uint8_t mac[kSha256DigestSize];
    hmacSha256(hmacKey, kSecretBufferSize, ciphertext.data(), ciphertext.size(), mac);

    std::vector<std::uint8_t> payload;
    payload.reserve(kChannelHashSize + kMacSize + ciphertext.size());
    payload.push_back(meshCoreChannelHash(secret));
    payload.push_back(mac[0]);
    payload.push_back(mac[1]);
    payload.insert(payload.end(), ciphertext.begin(), ciphertext.end());
    return payload;
}

bool decodeMeshCoreGroupText(const std::uint8_t secret[16], const std::uint8_t* payload, std::size_t payloadLen,
                              DecodedMeshCoreGroupText& out) {
    if (payloadLen < kChannelHashSize + kMacSize + kAesBlockSize) {
        return false;
    }
    if (payload[0] != meshCoreChannelHash(secret)) {
        return false;
    }

    const std::uint8_t* mac = payload + kChannelHashSize;
    const std::uint8_t* ciphertext = payload + kChannelHashSize + kMacSize;
    const std::size_t ciphertextLen = payloadLen - kChannelHashSize - kMacSize;
    if (ciphertextLen == 0 || ciphertextLen % kAesBlockSize != 0) {
        return false;
    }

    AesEcb aes;
    std::uint8_t hmacKey[kSecretBufferSize];
    secretToKeys(secret, aes, hmacKey);

    std::uint8_t expectedMac[kSha256DigestSize];
    hmacSha256(hmacKey, kSecretBufferSize, ciphertext, ciphertextLen, expectedMac);
    if (expectedMac[0] != mac[0] || expectedMac[1] != mac[1]) {
        return false;
    }

    std::vector<std::uint8_t> plain(ciphertext, ciphertext + ciphertextLen);
    aes.decrypt(plain.data(), plain.size());
    if (plain.size() < kGroupTextHeaderSize + 1) {
        return false;
    }

    // Group text is TXT_TYPE_PLAIN -- reject anything with the type bits set,
    // mirroring the firmware's onGroupDataRecv.
    if ((plain[kGroupTextHeaderSize - 1] >> 2) != 0) {
        return false;
    }

    out.timestamp = static_cast<std::uint32_t>(plain[0]) | (static_cast<std::uint32_t>(plain[1]) << 8) |
                    (static_cast<std::uint32_t>(plain[2]) << 16) | (static_cast<std::uint32_t>(plain[3]) << 24);

    std::size_t end = kGroupTextHeaderSize;
    while (end < plain.size() && plain[end] != 0) {
        ++end;
    }
    out.body.assign(reinterpret_cast<const char*>(plain.data()) + kGroupTextHeaderSize, end - kGroupTextHeaderSize);
    return true;
}

namespace {
constexpr std::uint8_t kAdvLatLonMask = 0x10;
constexpr std::uint8_t kAdvNameMask = 0x80;
}  // namespace

namespace {

constexpr std::size_t kDirectTextHeaderSize = 5;  // timestamp(4 LE) + flags(1), same shape as group text

void sharedSecretToKeys(const std::uint8_t sharedSecret[32], AesEcb& aes, std::uint8_t hmacKey[kSecretBufferSize]) {
    aes.setKey(sharedSecret, 16);
    std::memcpy(hmacKey, sharedSecret, kSecretBufferSize);
}

}  // namespace

std::vector<std::uint8_t> encodeMeshCoreDirectText(const std::uint8_t peerPublicKey[32], const std::uint8_t mySeed[32],
                                                    const std::uint8_t myPublicKey[32], const std::string& text,
                                                    std::uint32_t timestamp) {
    std::uint8_t sharedSecret[32];
    ed25519KeyExchange(mySeed, peerPublicKey, sharedSecret);
    AesEcb aes;
    std::uint8_t hmacKey[kSecretBufferSize];
    sharedSecretToKeys(sharedSecret, aes, hmacKey);

    const std::size_t rawLen = kDirectTextHeaderSize + text.size() + 1;  // +1 for the 0x00 terminator
    const std::size_t paddedLen = ((rawLen + kAesBlockSize - 1) / kAesBlockSize) * kAesBlockSize;

    std::vector<std::uint8_t> plain(paddedLen, 0);
    plain[0] = static_cast<std::uint8_t>(timestamp);
    plain[1] = static_cast<std::uint8_t>(timestamp >> 8);
    plain[2] = static_cast<std::uint8_t>(timestamp >> 16);
    plain[3] = static_cast<std::uint8_t>(timestamp >> 24);
    plain[4] = 0x00;  // TXT_TYPE_PLAIN, attempt 0
    std::memcpy(plain.data() + kDirectTextHeaderSize, text.data(), text.size());
    // plain[kDirectTextHeaderSize + text.size()] is already 0x00 (the terminator) from the zero-init above.

    std::vector<std::uint8_t> ciphertext = plain;
    aes.encrypt(ciphertext.data(), ciphertext.size());

    std::uint8_t mac[kSha256DigestSize];
    hmacSha256(hmacKey, kSecretBufferSize, ciphertext.data(), ciphertext.size(), mac);

    std::vector<std::uint8_t> payload;
    payload.reserve(2 + kMacSize + ciphertext.size());
    payload.push_back(peerPublicKey[0]);  // dest_hash
    payload.push_back(myPublicKey[0]);    // src_hash
    payload.push_back(mac[0]);
    payload.push_back(mac[1]);
    payload.insert(payload.end(), ciphertext.begin(), ciphertext.end());
    return payload;
}

bool decodeMeshCoreDirectText(const std::uint8_t peerPublicKey[32], const std::uint8_t mySeed[32],
                               const std::uint8_t myPublicKey[32], const std::uint8_t* payload, std::size_t payloadLen,
                               DecodedMeshCoreDirectText& out) {
    constexpr std::size_t kHashSize = 2;  // dest_hash + src_hash
    if (payloadLen < kHashSize + kMacSize + kAesBlockSize) {
        return false;
    }
    if (payload[0] != myPublicKey[0] || payload[1] != peerPublicKey[0]) {
        return false;
    }

    const std::uint8_t* mac = payload + kHashSize;
    const std::uint8_t* ciphertext = payload + kHashSize + kMacSize;
    const std::size_t ciphertextLen = payloadLen - kHashSize - kMacSize;
    if (ciphertextLen == 0 || ciphertextLen % kAesBlockSize != 0) {
        return false;
    }

    std::uint8_t sharedSecret[32];
    ed25519KeyExchange(mySeed, peerPublicKey, sharedSecret);
    AesEcb aes;
    std::uint8_t hmacKey[kSecretBufferSize];
    sharedSecretToKeys(sharedSecret, aes, hmacKey);

    std::uint8_t expectedMac[kSha256DigestSize];
    hmacSha256(hmacKey, kSecretBufferSize, ciphertext, ciphertextLen, expectedMac);
    if (expectedMac[0] != mac[0] || expectedMac[1] != mac[1]) {
        return false;
    }

    std::vector<std::uint8_t> plain(ciphertext, ciphertext + ciphertextLen);
    aes.decrypt(plain.data(), plain.size());
    if (plain.size() < kDirectTextHeaderSize + 1) {
        return false;
    }

    if ((plain[kDirectTextHeaderSize - 1] >> 2) != 0) {
        return false;  // not TXT_TYPE_PLAIN
    }

    out.timestamp = static_cast<std::uint32_t>(plain[0]) | (static_cast<std::uint32_t>(plain[1]) << 8) |
                    (static_cast<std::uint32_t>(plain[2]) << 16) | (static_cast<std::uint32_t>(plain[3]) << 24);

    std::size_t end = kDirectTextHeaderSize;
    while (end < plain.size() && plain[end] != 0) {
        ++end;
    }
    out.text.assign(reinterpret_cast<const char*>(plain.data()) + kDirectTextHeaderSize, end - kDirectTextHeaderSize);
    return true;
}

std::vector<std::uint8_t> encodeMeshCoreAdvert(const std::uint8_t publicKey[32], const std::uint8_t seed[32],
                                                std::uint32_t timestamp, const std::string& name, bool hasPosition,
                                                double latitude, double longitude) {
    std::vector<std::uint8_t> appData;
    std::uint8_t flags = kMeshCoreAdvTypeChat;  // low nibble: node type
    if (hasPosition) {
        flags |= kAdvLatLonMask;
    }
    if (!name.empty()) {
        flags |= kAdvNameMask;
    }
    appData.push_back(flags);
    if (hasPosition) {
        const auto lat = static_cast<std::int32_t>(latitude * 1e6);
        const auto lon = static_cast<std::int32_t>(longitude * 1e6);
        for (int i = 0; i < 4; ++i) {
            appData.push_back(static_cast<std::uint8_t>(static_cast<std::uint32_t>(lat) >> (8 * i)));
        }
        for (int i = 0; i < 4; ++i) {
            appData.push_back(static_cast<std::uint8_t>(static_cast<std::uint32_t>(lon) >> (8 * i)));
        }
    }
    if (!name.empty()) {
        appData.insert(appData.end(), name.begin(), name.end());
    }

    std::vector<std::uint8_t> message;
    message.reserve(32 + 4 + appData.size());
    message.insert(message.end(), publicKey, publicKey + 32);
    for (int i = 0; i < 4; ++i) {
        message.push_back(static_cast<std::uint8_t>(timestamp >> (8 * i)));
    }
    message.insert(message.end(), appData.begin(), appData.end());

    std::uint8_t signature[64];
    ed25519Sign(seed, message.data(), message.size(), publicKey, signature);

    std::vector<std::uint8_t> payloadOut;
    payloadOut.reserve(32 + 4 + 64 + appData.size());
    payloadOut.insert(payloadOut.end(), publicKey, publicKey + 32);
    payloadOut.insert(payloadOut.end(), message.begin() + 32, message.begin() + 36);  // the timestamp bytes
    payloadOut.insert(payloadOut.end(), signature, signature + 64);
    payloadOut.insert(payloadOut.end(), appData.begin(), appData.end());
    return payloadOut;
}

bool decodeMeshCoreAdvert(const std::uint8_t* payload, std::size_t length, DecodedMeshCoreAdvert& out) {
    constexpr std::size_t kFixedHeaderSize = 32 + 4 + 64;  // pubkey + timestamp + signature
    if (length < kFixedHeaderSize) {
        return false;
    }
    std::memcpy(out.publicKey, payload, 32);
    out.timestamp = static_cast<std::uint32_t>(payload[32]) | (static_cast<std::uint32_t>(payload[33]) << 8) |
                    (static_cast<std::uint32_t>(payload[34]) << 16) | (static_cast<std::uint32_t>(payload[35]) << 24);

    std::size_t i = kFixedHeaderSize;
    if (i >= length) {
        out.hasPosition = false;
        out.name.clear();
        return true;  // advert with no app_data at all -- still a valid sighting
    }
    const std::uint8_t flags = payload[i];
    ++i;

    if ((flags & kAdvLatLonMask) != 0) {
        if (i + 8 > length) {
            return false;  // flag claims lat/lon but payload is truncated
        }
        std::uint32_t latBits = 0;
        std::uint32_t lonBits = 0;
        for (int b = 0; b < 4; ++b) {
            latBits |= static_cast<std::uint32_t>(payload[i + b]) << (8 * b);
        }
        for (int b = 0; b < 4; ++b) {
            lonBits |= static_cast<std::uint32_t>(payload[i + 4 + b]) << (8 * b);
        }
        out.latitude = static_cast<double>(static_cast<std::int32_t>(latBits)) / 1e6;
        out.longitude = static_cast<double>(static_cast<std::int32_t>(lonBits)) / 1e6;
        out.hasPosition = true;
        i += 8;
    }
    constexpr std::uint8_t kAdvFeat1Mask = 0x20;
    constexpr std::uint8_t kAdvFeat2Mask = 0x40;
    if ((flags & kAdvFeat1Mask) != 0) {
        if (i + 2 > length) {
            return false;
        }
        i += 2;
    }
    if ((flags & kAdvFeat2Mask) != 0) {
        if (i + 2 > length) {
            return false;
        }
        i += 2;
    }
    if ((flags & kAdvNameMask) != 0 && i < length) {
        out.name.assign(reinterpret_cast<const char*>(payload + i), length - i);
    }
    return true;
}

}  // namespace cardmesh::mesh
