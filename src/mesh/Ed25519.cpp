#include "Ed25519.h"

#include <cstring>
#include <utility>
#include <vector>

#include "Sha512.h"

namespace cardmesh::mesh {

namespace {

using Limb = std::uint32_t;
constexpr int kLimbs = 8;  // 256-bit words, little-endian limbs

struct Word {
    Limb v[kLimbs] = {0, 0, 0, 0, 0, 0, 0, 0};
};

struct Wide {
    Limb v[2 * kLimbs] = {0};
};

// 9 limbs (288 bits) -- enough headroom for the +1-bit intermediate value a
// binary long-division reduction produces before its conditional subtract,
// for any 256-bit modulus.
struct Rem {
    Limb v[kLimbs + 1] = {0};
};

Word wordFromU64(std::uint64_t x) {
    Word w;
    w.v[0] = static_cast<Limb>(x);
    w.v[1] = static_cast<Limb>(x >> 32);
    return w;
}

Word wordFromLEBytes(const std::uint8_t bytes[32]) {
    Word w;
    for (int i = 0; i < kLimbs; ++i) {
        w.v[i] = static_cast<Limb>(bytes[i * 4]) | (static_cast<Limb>(bytes[i * 4 + 1]) << 8) |
                 (static_cast<Limb>(bytes[i * 4 + 2]) << 16) | (static_cast<Limb>(bytes[i * 4 + 3]) << 24);
    }
    return w;
}

void wordToLEBytes(const Word& w, std::uint8_t bytesOut[32]) {
    for (int i = 0; i < kLimbs; ++i) {
        bytesOut[i * 4] = static_cast<std::uint8_t>(w.v[i]);
        bytesOut[i * 4 + 1] = static_cast<std::uint8_t>(w.v[i] >> 8);
        bytesOut[i * 4 + 2] = static_cast<std::uint8_t>(w.v[i] >> 16);
        bytesOut[i * 4 + 3] = static_cast<std::uint8_t>(w.v[i] >> 24);
    }
}

bool isZero(const Word& a) {
    for (int i = 0; i < kLimbs; ++i) {
        if (a.v[i] != 0) return false;
    }
    return true;
}

int cmp(const Word& a, const Word& b) {
    for (int i = kLimbs - 1; i >= 0; --i) {
        if (a.v[i] != b.v[i]) return a.v[i] < b.v[i] ? -1 : 1;
    }
    return 0;
}

Word addRaw(const Word& a, const Word& b, Limb& carryOut) {
    Word r;
    std::uint64_t carry = 0;
    for (int i = 0; i < kLimbs; ++i) {
        const std::uint64_t s = static_cast<std::uint64_t>(a.v[i]) + b.v[i] + carry;
        r.v[i] = static_cast<Limb>(s);
        carry = s >> 32;
    }
    carryOut = static_cast<Limb>(carry);
    return r;
}

Word subRaw(const Word& a, const Word& b, Limb& borrowOut) {
    Word r;
    std::int64_t borrow = 0;
    for (int i = 0; i < kLimbs; ++i) {
        std::int64_t s = static_cast<std::int64_t>(a.v[i]) - b.v[i] - borrow;
        if (s < 0) {
            s += static_cast<std::int64_t>(1) << 32;
            borrow = 1;
        } else {
            borrow = 0;
        }
        r.v[i] = static_cast<Limb>(s);
    }
    borrowOut = static_cast<Limb>(borrow);
    return r;
}

Wide mulRaw(const Word& a, const Word& b) {
    Wide r;
    for (int i = 0; i < kLimbs; ++i) {
        std::uint64_t carry = 0;
        for (int j = 0; j < kLimbs; ++j) {
            const std::uint64_t cur =
                static_cast<std::uint64_t>(r.v[i + j]) + static_cast<std::uint64_t>(a.v[i]) * b.v[j] + carry;
            r.v[i + j] = static_cast<Limb>(cur);
            carry = cur >> 32;
        }
        int k = i + kLimbs;
        while (carry != 0) {
            const std::uint64_t cur = static_cast<std::uint64_t>(r.v[k]) + carry;
            r.v[k] = static_cast<Limb>(cur);
            carry = cur >> 32;
            ++k;
        }
    }
    return r;
}

void remShiftIn1(Rem& r, int bit) {
    Limb carry = static_cast<Limb>(bit);
    for (int i = 0; i < kLimbs + 1; ++i) {
        const Limb newCarry = r.v[i] >> 31;
        r.v[i] = static_cast<Limb>(r.v[i] << 1) | carry;
        carry = newCarry;
    }
}

int cmpRemWord(const Rem& r, const Word& m) {
    for (int i = kLimbs; i >= 0; --i) {
        const Limb mv = (i < kLimbs) ? m.v[i] : 0;
        if (r.v[i] != mv) return r.v[i] < mv ? -1 : 1;
    }
    return 0;
}

void subRemWord(Rem& r, const Word& m) {
    std::int64_t borrow = 0;
    for (int i = 0; i < kLimbs + 1; ++i) {
        const Limb mv = (i < kLimbs) ? m.v[i] : 0;
        std::int64_t s = static_cast<std::int64_t>(r.v[i]) - mv - borrow;
        if (s < 0) {
            s += static_cast<std::int64_t>(1) << 32;
            borrow = 1;
        } else {
            borrow = 0;
        }
        r.v[i] = static_cast<Limb>(s);
    }
}

// Binary long division: reduces an arbitrary-width bit sequence mod m by
// shifting bits in one at a time (MSB-first) and conditionally subtracting
// m from the running remainder -- simple, unambiguous schoolbook modulo
// (not a fast pseudo-Mersenne-specific reduction), since none of this is a
// hot path (one-time identity generation, periodic signing).
Word modReduceBits(const Limb* limbs, int limbCount, const Word& m) {
    Rem rem;
    for (int bitIdx = limbCount * 32 - 1; bitIdx >= 0; --bitIdx) {
        const int limbIdx = bitIdx / 32;
        const int bitOff = bitIdx % 32;
        const int bit = (limbs[limbIdx] >> bitOff) & 1;
        remShiftIn1(rem, bit);
        if (cmpRemWord(rem, m) >= 0) subRemWord(rem, m);
    }
    Word out;
    for (int i = 0; i < kLimbs; ++i) out.v[i] = rem.v[i];
    return out;
}

Word modReduceWide(const Wide& w, const Word& m) { return modReduceBits(w.v, 2 * kLimbs, m); }
Word modReduceWord(const Word& a, const Word& m) { return modReduceBits(a.v, kLimbs, m); }

Word addMod(const Word& a, const Word& b, const Word& m) {
    Limb carry;
    const Word r = addRaw(a, b, carry);
    Rem rr;
    for (int i = 0; i < kLimbs; ++i) rr.v[i] = r.v[i];
    rr.v[kLimbs] = carry;
    if (cmpRemWord(rr, m) >= 0) subRemWord(rr, m);
    Word out;
    for (int i = 0; i < kLimbs; ++i) out.v[i] = rr.v[i];
    return out;
}

// Precondition: a, b < m (true for every call site below).
Word subMod(const Word& a, const Word& b, const Word& m) {
    if (cmp(a, b) >= 0) {
        Limb borrow;
        return subRaw(a, b, borrow);
    }
    Limb borrow1;
    const Word t = subRaw(b, a, borrow1);  // t = b - a, positive
    Limb borrow2;
    return subRaw(m, t, borrow2);  // m - t = m - b + a
}

Word mulMod(const Word& a, const Word& b, const Word& m) {
    const Wide w = mulRaw(a, b);
    return modReduceWide(w, m);
}

Word powMod(Word base, Word exp, const Word& m) {
    Word result = wordFromU64(1);
    base = modReduceWord(base, m);
    while (!isZero(exp)) {
        if (exp.v[0] & 1) result = mulMod(result, base, m);
        base = mulMod(base, base, m);
        Limb carry = 0;
        for (int i = kLimbs - 1; i >= 0; --i) {
            const Limb newCarry = exp.v[i] & 1;
            exp.v[i] = (exp.v[i] >> 1) | (carry << 31);
            carry = newCarry;
        }
    }
    return result;
}

// ---- edwards25519 field/curve constants (independently derived and
// sanity-checked -- on-curve and base-point-order checks -- via a short
// Python script before transcribing here; see scratchpad, not committed) ----

Word kP() {  // 2^255 - 19
    static const std::uint8_t b[32] = {0xed, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
                                        0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
                                        0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0x7f};
    return wordFromLEBytes(b);
}

Word kL() {  // group order of the base point
    static const std::uint8_t b[32] = {0xed, 0xd3, 0xf5, 0x5c, 0x1a, 0x63, 0x12, 0x58, 0xd6, 0x9c, 0xf7,
                                        0xa2, 0xde, 0xf9, 0xde, 0x14, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                                        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x10};
    return wordFromLEBytes(b);
}

Word kD() {  // curve constant d = -121665/121666 mod p
    static const std::uint8_t b[32] = {0xa3, 0x78, 0x59, 0x13, 0xca, 0x4d, 0xeb, 0x75, 0xab, 0xd8, 0x41,
                                        0x41, 0x4d, 0x0a, 0x70, 0x00, 0x98, 0xe8, 0x79, 0x77, 0x79, 0x40,
                                        0xc7, 0x8c, 0x73, 0xfe, 0x6f, 0x2b, 0xee, 0x6c, 0x03, 0x52};
    return wordFromLEBytes(b);
}

Word kBx() {
    static const std::uint8_t b[32] = {0x1a, 0xd5, 0x25, 0x8f, 0x60, 0x2d, 0x56, 0xc9, 0xb2, 0xa7, 0x25,
                                        0x95, 0x60, 0xc7, 0x2c, 0x69, 0x5c, 0xdc, 0xd6, 0xfd, 0x31, 0xe2,
                                        0xa4, 0xc0, 0xfe, 0x53, 0x6e, 0xcd, 0xd3, 0x36, 0x69, 0x21};
    return wordFromLEBytes(b);
}

Word kBy() {
    static const std::uint8_t b[32] = {0x58, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66,
                                        0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66,
                                        0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66};
    return wordFromLEBytes(b);
}

struct Point {
    Word x, y;
};

Word fieldInvert(const Word& a) {
    // Fermat: a^(p-2) mod p.
    Limb borrow;
    const Word pMinus2 = subRaw(kP(), wordFromU64(2), borrow);
    return powMod(a, pMinus2, kP());
}

// Unified addition law for the complete twisted Edwards curve
// -x^2+y^2 = 1+d*x^2*y^2 -- valid for P==Q (doubling) too, since d is a
// non-square mod p for edwards25519 (no exceptional cases).
Point pointAdd(const Point& P, const Point& Q) {
    const Word& p = kP();
    const Word x1y2 = mulMod(P.x, Q.y, p);
    const Word x2y1 = mulMod(Q.x, P.y, p);
    const Word y1y2 = mulMod(P.y, Q.y, p);
    const Word x1x2 = mulMod(P.x, Q.x, p);
    const Word dterm = mulMod(mulMod(kD(), x1x2, p), y1y2, p);
    const Word one = wordFromU64(1);

    const Word numX = addMod(x1y2, x2y1, p);
    const Word denomX = addMod(one, dterm, p);
    const Word numY = addMod(y1y2, x1x2, p);
    const Word denomY = subMod(one, dterm, p);

    // fieldInvert (a Fermat-exponentiation modmul chain) dominates this
    // function's cost -- batch denomX/denomY's two inversions into one
    // (invert(denomX*denomY) then redistribute) instead of inverting each
    // separately, since this runs on a modest ARM board, not a desktop.
    const Word invBoth = fieldInvert(mulMod(denomX, denomY, p));
    const Word invDenomX = mulMod(invBoth, denomY, p);
    const Word invDenomY = mulMod(invBoth, denomX, p);

    Point R;
    R.x = mulMod(numX, invDenomX, p);
    R.y = mulMod(numY, invDenomY, p);
    return R;
}

Point scalarMult(const Word& k, const Point& P) {
    Point R{wordFromU64(0), wordFromU64(1)};  // identity
    for (int bitIdx = 255; bitIdx >= 0; --bitIdx) {
        R = pointAdd(R, R);
        const int limbIdx = bitIdx / 32;
        const int bitOff = bitIdx % 32;
        if ((k.v[limbIdx] >> bitOff) & 1) R = pointAdd(R, P);
    }
    return R;
}

Point scalarMultBase(const Word& k) {
    Point base{kBx(), kBy()};
    return scalarMult(k, base);
}

void encodePoint(const Point& P, std::uint8_t out[32]) {
    wordToLEBytes(P.y, out);
    if (P.x.v[0] & 1) {
        out[31] |= 0x80;
    } else {
        out[31] &= 0x7F;
    }
}

Word reduceWideModL(const Wide& w) { return modReduceWide(w, kL()); }

Word reduceHashModL(const std::uint8_t hash64[64]) {
    Wide w;
    for (int i = 0; i < 16; ++i) {
        w.v[i] = static_cast<Limb>(hash64[i * 4]) | (static_cast<Limb>(hash64[i * 4 + 1]) << 8) |
                 (static_cast<Limb>(hash64[i * 4 + 2]) << 16) | (static_cast<Limb>(hash64[i * 4 + 3]) << 24);
    }
    return reduceWideModL(w);
}

Word reduceWordModL(const Word& s) {
    Wide w;
    for (int i = 0; i < kLimbs; ++i) w.v[i] = s.v[i];
    return reduceWideModL(w);
}

// RFC 8032 2.3's "clamping": clears the low 3 bits (cofactor-8 multiple),
// clears bit 255, and sets bit 254 (domain-separates scalars from field
// elements of similar magnitude).
void clamp(std::uint8_t scalar[32]) {
    scalar[0] &= 0xF8;
    scalar[31] &= 0x7F;
    scalar[31] |= 0x40;
}

// ---- X25519 (RFC 7748), for ed25519KeyExchange below ----

// Converts an Edwards25519 point's y-coordinate to its birationally
// equivalent Montgomery u-coordinate (u = (1+y)/(1-y) mod p). Depends only
// on y -- the Edwards x-coordinate/sign bit plays no part, so a peer's
// compressed Ed25519 public key can feed this directly after just masking
// off its sign bit, with no point decompression/square-root step needed.
Word edwardsYToMontgomeryU(const Word& y) {
    const Word& p = kP();
    const Word one = wordFromU64(1);
    const Word numerator = addMod(one, y, p);
    const Word denominator = subMod(one, y, p);
    return mulMod(numerator, fieldInvert(denominator), p);
}

// Standard RFC 7748 Montgomery-ladder scalar multiplication (the "X25519
// function"), operating on u-coordinates only. `scalarClamped` must
// already have RFC 7748/8032 clamping applied (same bit pattern as this
// file's clamp()). Verified against the RFC's own test vector 1 (see
// scratchpad, not committed).
Word x25519Ladder(const std::uint8_t scalarClamped[32], const Word& u1) {
    const Word& p = kP();
    Word x2 = wordFromU64(1);
    Word z2 = wordFromU64(0);
    Word x3 = u1;
    Word z3 = wordFromU64(1);
    int swap = 0;
    const Word a24 = wordFromU64(121665);

    for (int t = 254; t >= 0; --t) {
        const int byteIdx = t / 8;
        const int bitOff = t % 8;
        const int kt = (scalarClamped[byteIdx] >> bitOff) & 1;
        swap ^= kt;
        if (swap) {
            std::swap(x2, x3);
            std::swap(z2, z3);
        }
        swap = kt;

        const Word A = addMod(x2, z2, p);
        const Word AA = mulMod(A, A, p);
        const Word B = subMod(x2, z2, p);
        const Word BB = mulMod(B, B, p);
        const Word E = subMod(AA, BB, p);
        const Word C = addMod(x3, z3, p);
        const Word D = subMod(x3, z3, p);
        const Word DA = mulMod(D, A, p);
        const Word CB = mulMod(C, B, p);
        const Word daPlusCb = addMod(DA, CB, p);
        x3 = mulMod(daPlusCb, daPlusCb, p);
        const Word daMinusCb = subMod(DA, CB, p);
        z3 = mulMod(u1, mulMod(daMinusCb, daMinusCb, p), p);
        x2 = mulMod(AA, BB, p);
        z2 = mulMod(E, addMod(AA, mulMod(a24, E, p), p), p);
    }
    if (swap) {
        std::swap(x2, x3);
        std::swap(z2, z3);
    }
    return mulMod(x2, fieldInvert(z2), p);
}

}  // namespace

void ed25519CreateKeypair(const std::uint8_t seed[32], std::uint8_t publicKeyOut[32]) {
    std::uint8_t h[64];
    sha512(seed, 32, h);
    clamp(h);
    const Word s = wordFromLEBytes(h);
    const Point A = scalarMultBase(s);
    encodePoint(A, publicKeyOut);
}

void ed25519Sign(const std::uint8_t seed[32], const std::uint8_t* msg, std::size_t msgLen,
                  const std::uint8_t publicKey[32], std::uint8_t signatureOut[64]) {
    std::uint8_t h[64];
    sha512(seed, 32, h);
    std::uint8_t clamped[32];
    std::memcpy(clamped, h, 32);
    clamp(clamped);
    const Word s = wordFromLEBytes(clamped);
    const std::uint8_t* prefix = h + 32;

    std::vector<std::uint8_t> buf1(32 + msgLen);
    std::memcpy(buf1.data(), prefix, 32);
    if (msgLen > 0) std::memcpy(buf1.data() + 32, msg, msgLen);
    std::uint8_t rHash[64];
    sha512(buf1.data(), buf1.size(), rHash);
    const Word r = reduceHashModL(rHash);

    const Point R = scalarMultBase(r);
    std::uint8_t encR[32];
    encodePoint(R, encR);

    std::vector<std::uint8_t> buf2(32 + 32 + msgLen);
    std::memcpy(buf2.data(), encR, 32);
    std::memcpy(buf2.data() + 32, publicKey, 32);
    if (msgLen > 0) std::memcpy(buf2.data() + 64, msg, msgLen);
    std::uint8_t kHash[64];
    sha512(buf2.data(), buf2.size(), kHash);
    const Word k = reduceHashModL(kHash);

    const Word sModL = reduceWordModL(s);
    const Word ks = mulMod(k, sModL, kL());
    const Word S = addMod(r, ks, kL());

    std::memcpy(signatureOut, encR, 32);
    wordToLEBytes(S, signatureOut + 32);
}

void ed25519KeyExchange(const std::uint8_t seed[32], const std::uint8_t peerPublicKey[32], std::uint8_t sharedSecretOut[32]) {
    std::uint8_t yBytes[32];
    std::memcpy(yBytes, peerPublicKey, 32);
    yBytes[31] &= 0x7F;  // strip the sign-of-x bit -- only y feeds the Montgomery conversion
    const Word y = wordFromLEBytes(yBytes);
    const Word u = edwardsYToMontgomeryU(y);

    std::uint8_t h[64];
    sha512(seed, 32, h);
    std::uint8_t scalar[32];
    std::memcpy(scalar, h, 32);
    clamp(scalar);

    const Word rawU = x25519Ladder(scalar, u);
    std::uint8_t rawUBytes[32];
    wordToLEBytes(rawU, rawUBytes);

    std::uint8_t hash64[64];
    sha512(rawUBytes, 32, hash64);
    std::memcpy(sharedSecretOut, hash64, 32);
}

}  // namespace cardmesh::mesh
