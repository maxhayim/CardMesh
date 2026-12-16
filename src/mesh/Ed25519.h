#pragma once

#include <cstddef>
#include <cstdint>

namespace cardmesh::mesh {

constexpr std::size_t kEd25519SeedSize = 32;
constexpr std::size_t kEd25519PublicKeySize = 32;
constexpr std::size_t kEd25519SignatureSize = 64;

// Standard RFC 8032 Ed25519, implemented from scratch over a generic
// (non-optimized, but straightforward-to-verify) 256-bit modular big-integer
// layer -- no external crypto library in this project, same approach as
// Sha256/Sha512. Development-verified against Python's `cryptography`
// library's Ed25519 implementation across ~80 random seeds/messages
// (scratchpad, not committed); tests/test_ed25519.cpp commits a handful of
// those as fixed regression vectors.

// Derives the 32-byte public key from a 32-byte random seed.
void ed25519CreateKeypair(const std::uint8_t seed[kEd25519SeedSize], std::uint8_t publicKeyOut[kEd25519PublicKeySize]);

// Signs `msg` with the identity derived from `seed` (whose public key must
// be `publicKey`, as returned by ed25519CreateKeypair).
void ed25519Sign(const std::uint8_t seed[kEd25519SeedSize], const std::uint8_t* msg, std::size_t msgLen,
                  const std::uint8_t publicKey[kEd25519PublicKeySize], std::uint8_t signatureOut[kEd25519SignatureSize]);

// X25519 Diffie-Hellman key exchange over the two parties' Ed25519
// identities -- not part of RFC 8032 itself, but needed to derive a
// shared secret for MeshCore's direct (1:1, non-group) message encryption.
// Matches the orlp/ed25519 library's ed25519_key_exchange(), which real
// MeshCore firmware links directly: converts `peerPublicKey` (a compressed
// Edwards point) to its Montgomery u-coordinate -- using only its
// y-coordinate (u = (1+y)/(1-y) mod p), the x-coordinate/sign bit never
// enters into this -- runs the standard RFC 7748 X25519 ladder against our
// own scalar (SHA-512(seed) clamped exactly like ed25519CreateKeypair's
// scalar), then SHA-512-hashes the raw ladder output and keeps the first
// 32 bytes as the final shared secret. Symmetric: calling this from both
// sides with each other's public key yields the same secret (development-
// verified against an independent from-scratch Python implementation
// across 20 random identity pairs, plus the RFC 7748 X25519 test vector
// for the ladder itself -- scratchpad, not committed).
void ed25519KeyExchange(const std::uint8_t seed[kEd25519SeedSize], const std::uint8_t peerPublicKey[kEd25519PublicKeySize],
                         std::uint8_t sharedSecretOut[32]);

}  // namespace cardmesh::mesh
