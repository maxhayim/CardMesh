#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace cardmesh::mesh {

// MeshCore's well-known "Public" channel secret (firmware PUBLIC_GROUP_PSK,
// base64 "izOH6cXN6mrJ5e26oRXNcg=="), confirmed directly in
// meshcore-dev/MeshCore's examples/companion_radio/MyMesh.cpp and used
// identically by Yeraze/meshmonitor (the upstream MeshMonitor project).
constexpr std::uint8_t kMeshCorePublicChannelSecret[16] = {0x8b, 0x33, 0x87, 0xe9, 0xc5, 0xcd, 0xea, 0x6a,
                                                            0xc9, 0xe5, 0xed, 0xba, 0xa1, 0x15, 0xcd, 0x72};

// A named MeshCore channel CardMesh can send/decode on -- mirrors
// cardmesh::mesh::KnownChannel's role for Meshtastic (see MeshPacketCodec.h).
// Only "Public" (kMeshCorePublicChannelSecret) is known by default; there's
// no MeshMonitor-equivalent server to pull additional MeshCore channel
// keys from, so this is mainly infrastructure for whenever a real second
// channel key is configured.
struct KnownMeshCoreChannel {
    std::string name;
    std::uint8_t secret[16];
};

// 1-byte channel hash = SHA-256(secret)[0] (BaseChatMesh::addChannel).
std::uint8_t meshCoreChannelHash(const std::uint8_t secret[16]);

// Builds a GRP_TXT payload: [channel_hash:1][MAC:2][ciphertext], matching
// meshcore-dev/MeshCore's Mesh::createGroupDatagram + Utils::encryptThenMAC
// exactly (verified against Yeraze/meshmonitor's independently-implemented,
// production-tested reference in src/server/utils/meshcoreGroupEcho.ts).
// Plaintext is timestamp(4 LE) + flags(1, 0x00 for plain text) +
// "<senderName>: <text>", zero-padded to a 16-byte boundary (not PKCS7).
std::vector<std::uint8_t> encodeMeshCoreGroupText(const std::uint8_t secret[16], const std::string& senderName,
                                                   const std::string& text, std::uint32_t timestamp);

struct DecodedMeshCoreGroupText {
    std::uint32_t timestamp = 0;
    std::string body;  // "<senderName>: <text>" -- not yet split apart
};

// Inverse of encodeMeshCoreGroupText: MAC-verifies then decrypts. Returns
// false on a wrong channel hash, MAC mismatch, malformed structure, or a
// non-plain-text group message -- mirroring tryDecodeGroupTextPayload's
// "never throws, just rejects" behavior.
bool decodeMeshCoreGroupText(const std::uint8_t secret[16], const std::uint8_t* payload, std::size_t payloadLen,
                              DecodedMeshCoreGroupText& out);

// Real MeshCore firmware's node-type nibble (helpers/AdvertDataHelpers.h's
// ADV_TYPE_*) -- CardMesh only ever advertises as a chat node (a phone-like
// companion client, not a repeater/room/sensor).
constexpr std::uint8_t kMeshCoreAdvTypeChat = 1;

// Builds a PAYLOAD_TYPE_ADVERT payload (meshcore-dev/MeshCore's Mesh.cpp
// createAdvert / Identity.cpp): [pubkey:32][timestamp:4 LE][Ed25519
// signature:64][app_data]. app_data is [flags:1][lat:4,lon:4 LE, if
// ADV_LATLON_MASK set][name, if ADV_NAME_MASK set] -- matches real
// firmware's AdvertDataHelpers.cpp field order (lat/lon before name). Lat/
// lon are each (degrees * 1e6) as a signed 32-bit int, little-endian --
// verified against meshcore-dev/MeshCore's AdvertDataHelpers.{h,cpp},
// 2026-12-16. `hasPosition` mirrors storage::AppSettings::fixedPositionEnabled
// (no GPS on this hardware, same manually-entered-position caveat as
// Meshtastic's side); pass false/0/0 for CardMesh's original no-position
// behavior. The signed message is pubkey || timestamp || app_data, exactly,
// with no prefix -- matches the real firmware's source (see Identity.cpp's
// sign() call). `seed` is the 32-byte Ed25519 private identity seed (see
// storage::AppSettings::meshCoreIdentitySeedHex) -- never logged or sent
// anywhere; only its derived `publicKey` goes over the air.
std::vector<std::uint8_t> encodeMeshCoreAdvert(const std::uint8_t publicKey[32], const std::uint8_t seed[32],
                                                std::uint32_t timestamp, const std::string& name,
                                                bool hasPosition = false, double latitude = 0.0,
                                                double longitude = 0.0);

struct DecodedMeshCoreAdvert {
    std::uint8_t publicKey[32] = {0};
    std::uint32_t timestamp = 0;
    std::string name;
    bool hasPosition = false;
    double latitude = 0.0;
    double longitude = 0.0;
};

// Inverse of encodeMeshCoreAdvert's app_data layout (does not verify the
// Ed25519 signature -- this only populates a Nodes-view-style display, the
// same trust level CardMesh already gives Meshtastic's decoded "from" field,
// not an identity/security decision). Returns false if `payload` is shorter
// than the fixed pubkey+timestamp+signature header (100 bytes).
bool decodeMeshCoreAdvert(const std::uint8_t* payload, std::size_t length, DecodedMeshCoreAdvert& out);

// Builds a direct (1:1, non-group) TXT_MSG payload (meshcore-dev/MeshCore's
// Mesh::createDatagram, payload type 0x02): [dest_hash:1][src_hash:1]
// [MAC:2][ciphertext]. dest_hash/src_hash are each party's public key's
// first byte -- how a receiver picks which known contact to try decrypting
// with. The shared secret (ed25519KeyExchange, see Ed25519.h) is used
// exactly like a GRP_TXT channel secret: first 16 bytes as the AES-128-ECB
// key, all 32 bytes as the HMAC-SHA256 key, truncated to a 2-byte MAC
// (Utils::encryptThenMAC/MACThenDecrypt in the real firmware). Plaintext
// is timestamp(4 LE) + flags(1, 0x00 for plain text/attempt 0) + the raw
// message text + a 0x00 terminator, zero-padded to a 16-byte boundary (not
// PKCS7) -- same shape as encodeMeshCoreGroupText's plaintext, just without
// the "<senderName>: " prefix (the recipient already knows who this is
// from the contact that decrypted it). `mySeed`/`myPublicKey` are this
// node's own identity; `peerPublicKey` is the contact's.
std::vector<std::uint8_t> encodeMeshCoreDirectText(const std::uint8_t peerPublicKey[32], const std::uint8_t mySeed[32],
                                                    const std::uint8_t myPublicKey[32], const std::string& text,
                                                    std::uint32_t timestamp);

struct DecodedMeshCoreDirectText {
    std::uint32_t timestamp = 0;
    std::string text;
};

// Inverse of encodeMeshCoreDirectText: checks dest_hash matches our own
// public key's first byte, MAC-verifies, then decrypts. Returns false on
// any mismatch/malformed structure/non-plain-text message -- same
// "never throws, just rejects" contract as decodeMeshCoreGroupText.
// `peerPublicKey` is whichever known contact's key the caller is trying
// (the caller must loop over contacts matching the packet's src_hash
// byte, same as real MeshCore's Mesh::onRecvPacket).
bool decodeMeshCoreDirectText(const std::uint8_t peerPublicKey[32], const std::uint8_t mySeed[32],
                               const std::uint8_t myPublicKey[32], const std::uint8_t* payload, std::size_t payloadLen,
                               DecodedMeshCoreDirectText& out);

}  // namespace cardmesh::mesh
