#pragma once

#include <cstddef>
#include <cstdint>

namespace cardmesh::mesh {

constexpr std::size_t kSha512DigestSize = 64;
constexpr std::size_t kSha512BlockSize = 128;

// Standard FIPS-180-4 SHA-512, implemented from scratch (no external crypto
// library in this project) and verified against the official NIST test
// vectors (empty string, "abc").
void sha512(const std::uint8_t* data, std::size_t length, std::uint8_t digest[kSha512DigestSize]);

}  // namespace cardmesh::mesh
