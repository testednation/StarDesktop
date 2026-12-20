#pragma once
// ---- 4.78.0 slice A: pure format primitives (no main.cpp dependencies) ----
// Included at the top of feat_v477_formats.h, which wires these into the
// PDF/archive grep engines. Everything here depends only on the C++
// standard library so it can be host-tested standalone (g++ + a /tmp main
// that includes this header). Clean-room implementations from the public
// format specifications: FIPS 180-4 (SHA-2), FIPS-197 (AES), ISO 32000-2
// Algorithms 2.A/2.B (PDF R5/R6), PDF LZWDecode, bzip2, Microsoft LZX
// (CAB variant), x86 BCJ / BCJ2 branch filters, 7zAES key derivation.
// No stubs: anything not implemented here is reported by the wiring layer,
// not faked (PPMd, Quantum, DCT/JPX/CCITT image filters, compressed RAR).

#include <cstdint>
#include <cstring>
#include <functional>
#include <string>
#include <vector>

// Sink for streaming decoders: return false to stop (not an error).
typedef std::function<bool(const uint8_t*, size_t)> Fmt478Sink;

// ------------------------------------------------------------------ SHA-2
// Round/initial constants are the standard FIPS 180-4 values (fractional
// parts of cube/square roots of the first primes).
struct Fmt478Sha256 {
    uint32_t h[8];
    uint64_t total = 0;
    uint8_t buf[64];
    size_t bufLen = 0;
    Fmt478Sha256() { Reset(); }
    void Reset() {
        static const uint32_t kH[8] = {
            0x6a09e667u,0xbb67ae85u,0x3c6ef372u,0xa54ff53au,
            0x510e527fu,0x9b05688cu,0x1f83d9abu,0x5be0cd19u };
        memcpy(h, kH, sizeof(h));
        total = 0; bufLen = 0;
    }
    static uint32_t RotR(uint32_t v, int n) { return (v >> n) | (v << (32 - n)); }
    void Block(const uint8_t* p) {
        static const uint32_t kK[64] = {
            0x428a2f98u,0x71374491u,0xb5c0fbcfu,0xe9b5dba5u,
            0x3956c25bu,0x59f111f1u,0x923f82a4u,0xab1c5ed5u,
            0xd807aa98u,0x12835b01u,0x243185beu,0x550c7dc3u,
            0x72be5d74u,0x80deb1feu,0x9bdc06a7u,0xc19bf174u,
            0xe49b69c1u,0xefbe4786u,0x0fc19dc6u,0x240ca1ccu,
            0x2de92c6fu,0x4a7484aau,0x5cb0a9dcu,0x76f988dau,
            0x983e5152u,0xa831c66du,0xb00327c8u,0xbf597fc7u,
            0xc6e00bf3u,0xd5a79147u,0x06ca6351u,0x14292967u,
            0x27b70a85u,0x2e1b2138u,0x4d2c6dfcu,0x53380d13u,
            0x650a7354u,0x766a0abbu,0x81c2c92eu,0x92722c85u,
            0xa2bfe8a1u,0xa81a664bu,0xc24b8b70u,0xc76c51a3u,
            0xd192e819u,0xd6990624u,0xf40e3585u,0x106aa070u,
            0x19a4c116u,0x1e376c08u,0x2748774cu,0x34b0bcb5u,
            0x391c0cb3u,0x4ed8aa4au,0x5b9cca4fu,0x682e6ff3u,
            0x748f82eeu,0x78a5636fu,0x84c87814u,0x8cc70208u,
            0x90befffau,0xa4506cebu,0xbef9a3f7u,0xc67178f2u, };
        uint32_t w[64];
        for (int i = 0; i < 16; ++i)
            w[i] = ((uint32_t)p[4*i] << 24) | ((uint32_t)p[4*i+1] << 16) |
                   ((uint32_t)p[4*i+2] << 8) | p[4*i+3];
        for (int i = 16; i < 64; ++i) {
            uint32_t s0 = RotR(w[i-15],7) ^ RotR(w[i-15],18) ^ (w[i-15] >> 3);
            uint32_t s1 = RotR(w[i-2],17) ^ RotR(w[i-2],19) ^ (w[i-2] >> 10);
            w[i] = w[i-16] + s0 + w[i-7] + s1;
        }
        uint32_t a=h[0],b=h[1],c=h[2],d=h[3],e=h[4],f=h[5],g=h[6],hh=h[7];
        for (int i = 0; i < 64; ++i) {
            uint32_t S1 = RotR(e,6) ^ RotR(e,11) ^ RotR(e,25);
            uint32_t ch = (e & f) ^ (~e & g);
            uint32_t t1 = hh + S1 + ch + kK[i] + w[i];
            uint32_t S0 = RotR(a,2) ^ RotR(a,13) ^ RotR(a,22);
            uint32_t mj = (a & b) ^ (a & c) ^ (b & c);
            uint32_t t2 = S0 + mj;
            hh=g; g=f; f=e; e=d+t1; d=c; c=b; b=a; a=t1+t2;
        }
        h[0]+=a; h[1]+=b; h[2]+=c; h[3]+=d; h[4]+=e; h[5]+=f; h[6]+=g; h[7]+=hh;
    }
    void Update(const uint8_t* data, size_t len) {
        total += len;
        while (len) {
            size_t take = 64 - bufLen;
            if (take > len) take = len;
            memcpy(buf + bufLen, data, take);
            bufLen += take; data += take; len -= take;
            if (bufLen == 64) { Block(buf); bufLen = 0; }
        }
    }
    void Update(const std::string& s) { Update((const uint8_t*)s.data(), s.size()); }
    std::string Final() {
        uint64_t bits = total * 8;
        uint8_t pad = 0x80;
        Update(&pad, 1);
        uint8_t zero = 0;
        while (bufLen != 56) Update(&zero, 1);
        uint8_t lenb[8];
        for (int i = 0; i < 8; ++i) lenb[i] = (uint8_t)(bits >> (56 - 8*i));
        for (int i = 0; i < 8; ++i) {
            buf[bufLen++] = lenb[i];
            if (bufLen == 64) { Block(buf); bufLen = 0; }
        }
        std::string out;
        for (int i = 0; i < 8; ++i)
            for (int k = 3; k >= 0; --k) out.push_back((char)(h[i] >> (8*k)));
        return out;
    }
};
static std::string Fmt478Sha256Of(const std::string& s) {
    Fmt478Sha256 h; h.Update(s); return h.Final();
}

// SHA-512 core; SHA-384 is the same core with its own IV, truncated output.
struct Fmt478Sha512 {
    uint64_t h[8];
    uint64_t total = 0;
    uint8_t buf[128];
    size_t bufLen = 0;
    int outLen = 64;   // 64 = SHA-512, 48 = SHA-384
    explicit Fmt478Sha512(bool sha384 = false) { Reset(sha384); }
    void Reset(bool sha384 = false) {
        static const uint64_t kH512[8] = {
            0x6a09e667f3bcc908ULL,0xbb67ae8584caa73bULL,0x3c6ef372fe94f82bULL,
            0xa54ff53a5f1d36f1ULL,0x510e527fade682d1ULL,0x9b05688c2b3e6c1fULL,
            0x1f83d9abfb41bd6bULL,0x5be0cd19137e2179ULL };
        static const uint64_t kH384[8] = {
            0xcbbb9d5dc1059ed8ULL,0x629a292a367cd507ULL,0x9159015a3070dd17ULL,
            0x152fecd8f70e5939ULL,0x67332667ffc00b31ULL,0x8eb44a8768581511ULL,
            0xdb0c2e0d64f98fa7ULL,0x47b5481dbefa4fa4ULL };
        memcpy(h, sha384 ? kH384 : kH512, sizeof(h));
        total = 0; bufLen = 0;
        outLen = sha384 ? 48 : 64;
    }
    static uint64_t RotR(uint64_t v, int n) { return (v >> n) | (v << (64 - n)); }
    void Block(const uint8_t* p) {
        static const uint64_t kK[80] = {
            0x428a2f98d728ae22ULL,0x7137449123ef65cdULL,0xb5c0fbcfec4d3b2fULL,0xe9b5dba58189dbbcULL,
            0x3956c25bf348b538ULL,0x59f111f1b605d019ULL,0x923f82a4af194f9bULL,0xab1c5ed5da6d8118ULL,
            0xd807aa98a3030242ULL,0x12835b0145706fbeULL,0x243185be4ee4b28cULL,0x550c7dc3d5ffb4e2ULL,
            0x72be5d74f27b896fULL,0x80deb1fe3b1696b1ULL,0x9bdc06a725c71235ULL,0xc19bf174cf692694ULL,
            0xe49b69c19ef14ad2ULL,0xefbe4786384f25e3ULL,0x0fc19dc68b8cd5b5ULL,0x240ca1cc77ac9c65ULL,
            0x2de92c6f592b0275ULL,0x4a7484aa6ea6e483ULL,0x5cb0a9dcbd41fbd4ULL,0x76f988da831153b5ULL,
            0x983e5152ee66dfabULL,0xa831c66d2db43210ULL,0xb00327c898fb213fULL,0xbf597fc7beef0ee4ULL,
            0xc6e00bf33da88fc2ULL,0xd5a79147930aa725ULL,0x06ca6351e003826fULL,0x142929670a0e6e70ULL,
            0x27b70a8546d22ffcULL,0x2e1b21385c26c926ULL,0x4d2c6dfc5ac42aedULL,0x53380d139d95b3dfULL,
            0x650a73548baf63deULL,0x766a0abb3c77b2a8ULL,0x81c2c92e47edaee6ULL,0x92722c851482353bULL,
            0xa2bfe8a14cf10364ULL,0xa81a664bbc423001ULL,0xc24b8b70d0f89791ULL,0xc76c51a30654be30ULL,
            0xd192e819d6ef5218ULL,0xd69906245565a910ULL,0xf40e35855771202aULL,0x106aa07032bbd1b8ULL,
            0x19a4c116b8d2d0c8ULL,0x1e376c085141ab53ULL,0x2748774cdf8eeb99ULL,0x34b0bcb5e19b48a8ULL,
            0x391c0cb3c5c95a63ULL,0x4ed8aa4ae3418acbULL,0x5b9cca4f7763e373ULL,0x682e6ff3d6b2b8a3ULL,
            0x748f82ee5defb2fcULL,0x78a5636f43172f60ULL,0x84c87814a1f0ab72ULL,0x8cc702081a6439ecULL,
            0x90befffa23631e28ULL,0xa4506cebde82bde9ULL,0xbef9a3f7b2c67915ULL,0xc67178f2e372532bULL,
            0xca273eceea26619cULL,0xd186b8c721c0c207ULL,0xeada7dd6cde0eb1eULL,0xf57d4f7fee6ed178ULL,
            0x06f067aa72176fbaULL,0x0a637dc5a2c898a6ULL,0x113f9804bef90daeULL,0x1b710b35131c471bULL,
            0x28db77f523047d84ULL,0x32caab7b40c72493ULL,0x3c9ebe0a15c9bebcULL,0x431d67c49c100d4cULL,
            0x4cc5d4becb3e42b6ULL,0x597f299cfc657e2aULL,0x5fcb6fab3ad6faecULL,0x6c44198c4a475817ULL, };
        uint64_t w[80];
        for (int i = 0; i < 16; ++i) {
            uint64_t v = 0;
            for (int k = 0; k < 8; ++k) v = (v << 8) | p[8*i+k];
            w[i] = v;
        }
        for (int i = 16; i < 80; ++i) {
            uint64_t s0 = RotR(w[i-15],1) ^ RotR(w[i-15],8) ^ (w[i-15] >> 7);
            uint64_t s1 = RotR(w[i-2],19) ^ RotR(w[i-2],61) ^ (w[i-2] >> 6);
            w[i] = w[i-16] + s0 + w[i-7] + s1;
        }
        uint64_t a=h[0],b=h[1],c=h[2],d=h[3],e=h[4],f=h[5],g=h[6],hh=h[7];
        for (int i = 0; i < 80; ++i) {
            uint64_t S1 = RotR(e,14) ^ RotR(e,18) ^ RotR(e,41);
            uint64_t ch = (e & f) ^ (~e & g);
            uint64_t t1 = hh + S1 + ch + kK[i] + w[i];
            uint64_t S0 = RotR(a,28) ^ RotR(a,34) ^ RotR(a,39);
            uint64_t mj = (a & b) ^ (a & c) ^ (b & c);
            uint64_t t2 = S0 + mj;
            hh=g; g=f; f=e; e=d+t1; d=c; c=b; b=a; a=t1+t2;
        }
        h[0]+=a; h[1]+=b; h[2]+=c; h[3]+=d; h[4]+=e; h[5]+=f; h[6]+=g; h[7]+=hh;
    }
    void Update(const uint8_t* data, size_t len) {
        total += len;
        while (len) {
            size_t take = 128 - bufLen;
            if (take > len) take = len;
            memcpy(buf + bufLen, data, take);
            bufLen += take; data += take; len -= take;
            if (bufLen == 128) { Block(buf); bufLen = 0; }
        }
    }
    void Update(const std::string& s) { Update((const uint8_t*)s.data(), s.size()); }
    std::string Final() {
        uint64_t bits = total * 8;
        uint8_t pad = 0x80;
        Update(&pad, 1);
        uint8_t zero = 0;
        while (bufLen != 112) Update(&zero, 1);
        // 128-bit length: high 64 bits zero for our input sizes.
        for (int i = 0; i < 8; ++i) buf[bufLen++] = 0;
        for (int i = 0; i < 8; ++i) buf[bufLen++] = (uint8_t)(bits >> (56 - 8*i));
        Block(buf);
        bufLen = 0;
        std::string out;
        for (int i = 0; i < 8 && (int)out.size() < outLen; ++i)
            for (int k = 7; k >= 0 && (int)out.size() < outLen; --k)
                out.push_back((char)(h[i] >> (8*k)));
        return out;
    }
};
static std::string Fmt478Sha512Of(const std::string& s) {
    Fmt478Sha512 h(false); h.Update(s); return h.Final();
}
static std::string Fmt478Sha384Of(const std::string& s) {
    Fmt478Sha512 h(true); h.Update(s); return h.Final();
}

// ------------------------------------------------------------------ AES
// AES with 128/192/256-bit keys. S-boxes generated from the GF(2^8)
// definition (same approach as the 4.77 AES-128), so no large tables.
struct Fmt478Aes {
    static uint8_t GfMul(uint8_t a, uint8_t b) {
        uint8_t r = 0;
        while (b) {
            if (b & 1) r ^= a;
            a = (uint8_t)((a << 1) ^ ((a & 0x80) ? 0x1B : 0));
            b >>= 1;
        }
        return r;
    }
    struct Tables {
        uint8_t sbox[256], invSbox[256];
        Tables() {
            for (int i = 0; i < 256; ++i) {
                uint8_t inv = 0;
                if (i) {
                    for (int j = 1; j < 256; ++j)
                        if (GfMul((uint8_t)i, (uint8_t)j) == 1) { inv = (uint8_t)j; break; }
                }
                uint8_t v = inv;
                v ^= (uint8_t)((inv << 1) | (inv >> 7));
                v ^= (uint8_t)((inv << 2) | (inv >> 6));
                v ^= (uint8_t)((inv << 3) | (inv >> 5));
                v ^= (uint8_t)((inv << 4) | (inv >> 4));
                v ^= 0x63;
                sbox[i] = v;
                invSbox[v] = (uint8_t)i;
            }
        }
    };
    static const Tables& T() { static const Tables t; return t; }
    uint8_t rk[15][16];   // up to 14 rounds (AES-256)
    int rounds = 10;
    // keyLen 16, 24 or 32. Returns false otherwise.
    bool SetKey(const uint8_t* key, size_t keyLen) {
        if (keyLen != 16 && keyLen != 24 && keyLen != 32) return false;
        const uint8_t* sbox = T().sbox;
        int nk = (int)keyLen / 4;          // key words
        rounds = nk + 6;
        // Expand into words w[0..4*(rounds+1)).
        uint8_t w[60][4];
        for (int i = 0; i < nk; ++i) memcpy(w[i], key + 4*i, 4);
        static const uint8_t kRcon[10] = { 1,2,4,8,16,32,64,128,27,54 };
        for (int i = nk; i < 4 * (rounds + 1); ++i) {
            uint8_t t[4];
            memcpy(t, w[i-1], 4);
            if (i % nk == 0) {
                uint8_t t0 = t[0];
                t[0] = (uint8_t)(sbox[t[1]] ^ kRcon[i/nk - 1]);
                t[1] = sbox[t[2]];
                t[2] = sbox[t[3]];
                t[3] = sbox[t0];
            } else if (nk > 6 && i % nk == 4) {
                for (int k = 0; k < 4; ++k) t[k] = sbox[t[k]];
            }
            for (int k = 0; k < 4; ++k) w[i][k] = (uint8_t)(w[i-nk][k] ^ t[k]);
        }
        // Round key r = words 4r..4r+3, each word is one state column.
        for (int r = 0; r <= rounds; ++r)
            for (int c = 0; c < 4; ++c)
                memcpy(rk[r] + 4*c, w[4*r + c], 4);
        return true;
    }
    void EncryptBlock(const uint8_t* in, uint8_t* out) const {
        const uint8_t* sbox = T().sbox;
        uint8_t st[16];
        for (int i = 0; i < 16; ++i) st[i] = (uint8_t)(in[i] ^ rk[0][i]);
        for (int round = 1; round <= rounds; ++round) {
            for (int i = 0; i < 16; ++i) st[i] = sbox[st[i]];
            uint8_t t[16];
            for (int r = 0; r < 4; ++r)
                for (int c = 0; c < 4; ++c)
                    t[c*4+r] = st[((c+r) & 3)*4 + r];       // ShiftRows
            memcpy(st, t, 16);
            if (round < rounds) {                            // MixColumns
                for (int c = 0; c < 4; ++c) {
                    uint8_t* x = st + c*4;
                    uint8_t a0=x[0],a1=x[1],a2=x[2],a3=x[3];
                    x[0] = GfMul(a0,2) ^ GfMul(a1,3) ^ a2 ^ a3;
                    x[1] = a0 ^ GfMul(a1,2) ^ GfMul(a2,3) ^ a3;
                    x[2] = a0 ^ a1 ^ GfMul(a2,2) ^ GfMul(a3,3);
                    x[3] = GfMul(a0,3) ^ a1 ^ a2 ^ GfMul(a3,2);
                }
            }
            for (int i = 0; i < 16; ++i) st[i] ^= rk[round][i];
        }
        memcpy(out, st, 16);
    }
    void DecryptBlock(const uint8_t* in, uint8_t* out) const {
        const uint8_t* invSbox = T().invSbox;
        uint8_t st[16];
        for (int i = 0; i < 16; ++i) st[i] = (uint8_t)(in[i] ^ rk[rounds][i]);
        for (int round = rounds - 1; round >= 0; --round) {
            uint8_t t[16];
            for (int r = 0; r < 4; ++r)
                for (int c = 0; c < 4; ++c)
                    t[c*4+r] = st[((c-r) & 3)*4 + r];       // InvShiftRows
            for (int i = 0; i < 16; ++i) st[i] = invSbox[t[i]];
            for (int i = 0; i < 16; ++i) st[i] ^= rk[round][i];
            if (round > 0) {                                 // InvMixColumns
                for (int c = 0; c < 4; ++c) {
                    uint8_t* x = st + c*4;
                    uint8_t a0=x[0],a1=x[1],a2=x[2],a3=x[3];
                    x[0] = GfMul(a0,14) ^ GfMul(a1,11) ^ GfMul(a2,13) ^ GfMul(a3,9);
                    x[1] = GfMul(a0,9) ^ GfMul(a1,14) ^ GfMul(a2,11) ^ GfMul(a3,13);
                    x[2] = GfMul(a0,13) ^ GfMul(a1,9) ^ GfMul(a2,14) ^ GfMul(a3,11);
                    x[3] = GfMul(a0,11) ^ GfMul(a1,13) ^ GfMul(a2,9) ^ GfMul(a3,14);
                }
            }
        }
        memcpy(out, st, 16);
    }
};
// CBC with explicit IV (16 bytes). Encrypt adds PKCS#7 padding when pad=true
// (input may be any length then; without pad it must be a multiple of 16).
// Decrypt requires a multiple of 16 and strips/verifies PKCS#7 when unpad.
static bool Fmt478AesCbcEncrypt(const std::string& key, const std::string& iv,
                                const std::string& plain, bool pad,
                                std::string& out) {
    if (iv.size() < 16) return false;
    Fmt478Aes aes;
    if (!aes.SetKey((const uint8_t*)key.data(), key.size())) return false;
    std::string data = plain;
    if (pad) {
        uint8_t p = (uint8_t)(16 - (data.size() & 15));
        data.append(p, (char)p);
    } else if (data.size() & 15) return false;
    out.clear();
    out.reserve(data.size());
    uint8_t prev[16];
    memcpy(prev, iv.data(), 16);
    for (size_t at = 0; at < data.size(); at += 16) {
        uint8_t blk[16], enc[16];
        for (int i = 0; i < 16; ++i) blk[i] = (uint8_t)((uint8_t)data[at+i] ^ prev[i]);
        aes.EncryptBlock(blk, enc);
        out.append((const char*)enc, 16);
        memcpy(prev, enc, 16);
    }
    return true;
}
static bool Fmt478AesCbcDecrypt(const std::string& key, const std::string& iv,
                                const uint8_t* data, size_t len, bool unpad,
                                std::string& out) {
    if (iv.size() < 16 || (len & 15)) return false;
    Fmt478Aes aes;
    if (!aes.SetKey((const uint8_t*)key.data(), key.size())) return false;
    std::string result;
    result.reserve(len);
    uint8_t prev[16];
    memcpy(prev, iv.data(), 16);
    for (size_t at = 0; at < len; at += 16) {
        uint8_t blk[16];
        aes.DecryptBlock(data + at, blk);
        for (int i = 0; i < 16; ++i) result.push_back((char)(blk[i] ^ prev[i]));
        memcpy(prev, data + at, 16);
    }
    if (unpad) {
        if (result.empty()) return false;
        uint8_t p = (uint8_t)result.back();
        if (p < 1 || p > 16 || p > result.size()) return false;
        for (size_t i = result.size() - p; i < result.size(); ++i)
            if ((uint8_t)result[i] != p) return false;
        result.resize(result.size() - p);
    }
    out = std::move(result);
    return true;
}
static bool Fmt478AesCbcDecrypt(const std::string& key, const std::string& iv,
                                const std::string& data, bool unpad,
                                std::string& out) {
    return Fmt478AesCbcDecrypt(key, iv, (const uint8_t*)data.data(),
                               data.size(), unpad, out);
}

// ------------------------------------------------- PDF R5/R6 password hash
// ISO 32000-2 Algorithm 2.A (R=5: plain SHA-256) and 2.B (R=6: iterative
// hash). `password` is already SASLprep-processed UTF-8 truncated to 127
// bytes by the caller. `salt` is the 8-byte validation/key salt; `udata`
// is the 48-byte /U entry when validating an owner password, else empty.
// Returns the 32-byte hash.
static std::string Fmt478PdfHashR5R6(const std::string& password,
                                     const std::string& salt,
                                     const std::string& udata, int revision) {
    std::string k = Fmt478Sha256Of(password + salt + udata);
    if (revision < 6) return k;
    // Algorithm 2.B: repeat at least 64 rounds, and until the last byte of
    // the AES output (mod 3 chooses the next hash) says stop.
    for (int round = 0;; ++round) {
        std::string k1;
        k1.reserve(64 * (password.size() + k.size() + udata.size()));
        std::string piece = password + k + udata;
        for (int i = 0; i < 64; ++i) k1 += piece;
        std::string e;
        // AES-128-CBC, key = first 16 bytes of K, IV = second 16 bytes,
        // no padding (K1 length is a multiple of 16 by construction:
        // 64 * (pw + 32 + udata) -- pw/udata make the piece length vary,
        // but 64*piece is always a multiple of 16).
        if (!Fmt478AesCbcEncrypt(k.substr(0, 16), k.substr(16, 16), k1,
                                 false, e))
            return k;   // cannot happen with valid inputs
        int mod = 0;
        for (int i = 0; i < 16; ++i) mod += (uint8_t)e[i];
        mod %= 3;
        if (mod == 0) k = Fmt478Sha256Of(e);
        else if (mod == 1) k = Fmt478Sha384Of(e).substr(0, 32);
        else k = Fmt478Sha512Of(e).substr(0, 32);
        // Termination: at least 64 rounds total, and the last byte of E
        // must be <= round-32 (i.e. round index >= 64 and E.back() <=
        // round - 32 in zero-based counting; ISO: do round i (1-based),
        // repeat while i < 64 or E's last byte > i - 32).
        if (round >= 63 && (uint8_t)e.back() <= (round + 1) - 32) break;
        if (round > 100000) break;   // safety; expected ~64-128 rounds
    }
    return k;
}

// ------------------------------------------------------------------ LZW
// PDF LZWDecode: MSB-first codes, 256 = clear table, 257 = end of data,
// first free entry 258, code width grows 9..12 bits. EarlyChange=1 (the
// PDF/TIFF default) grows the width one code early; EarlyChange=0 grows it
// only when the table is full at the current width.
static bool Fmt478LzwDecode(const uint8_t* data, size_t len, bool earlyChange,
                            std::string& out, size_t cap) {
    out.clear();
    size_t bitPos = 0;
    auto readCode = [&](int width) -> int {
        if (bitPos + (size_t)width > len * 8) return -1;
        int v = 0;
        for (int i = 0; i < width; ++i) {
            size_t p = bitPos++;
            v = (v << 1) | ((data[p >> 3] >> (7 - (p & 7))) & 1);
        }
        return v;
    };
    std::vector<std::string> table;
    auto resetTable = [&]() {
        table.assign(258, std::string());
        for (int i = 0; i < 256; ++i) table[i] = std::string(1, (char)i);
    };
    resetTable();
    int width = 9;
    std::string prev;
    bool havePrev = false;
    for (;;) {
        int code = readCode(width);
        if (code < 0) break;                    // truncated: keep what we have
        if (code == 256) {
            resetTable();
            width = 9;
            havePrev = false;
            prev.clear();
            continue;
        }
        if (code == 257) break;
        std::string entry;
        if (code < (int)table.size() && !table[code].empty()) {
            entry = table[code];
        } else if (code == (int)table.size() && havePrev) {
            entry = prev + prev[0];             // KwKwK case
        } else {
            return false;
        }
        out += entry;
        if (out.size() > cap) return false;
        if (havePrev && table.size() < 4096) {
            table.push_back(prev + entry[0]);
            // Width growth: with EarlyChange the width grows when the next
            // free entry reaches 2^width - 1; without, at 2^width.
            size_t limit = earlyChange ? ((size_t)1 << width) - 1
                                       : ((size_t)1 << width);
            if (table.size() >= limit && width < 12) ++width;
        }
        prev = entry;
        havePrev = true;
    }
    return true;
}

// ------------------------------------------------------------------ BZip2
// Full bzip2 stream decoder: multiple streams/blocks, Huffman groups with
// selectors, MTF + RLE2 (RUNA/RUNB), inverse BWT, randomised blocks
// (pre-0.9.5), RLE1 expansion, block + combined CRC verification.
// Output goes to the sink in chunks; false return = corrupt input or CRC
// mismatch (sink stop is reported via *stopped when non-null).
struct Fmt478Bzip2 {
    const uint8_t* d = nullptr;
    size_t len = 0;
    size_t bitPos = 0;
    bool error = false;
    int Bit() {
        if (bitPos >= len * 8) { error = true; return 0; }
        int v = (d[bitPos >> 3] >> (7 - (bitPos & 7))) & 1;
        ++bitPos;
        return v;
    }
    uint32_t Bits(int n) {
        uint32_t v = 0;
        for (int i = 0; i < n; ++i) v = (v << 1) | (uint32_t)Bit();
        return v;
    }
    // bzip2 CRC: MSB-first, polynomial 0x04C11DB7, init 0xFFFFFFFF,
    // final XOR 0xFFFFFFFF (verified against Python bz2 fixtures).
    static uint32_t CrcUpdate(uint32_t crc, const uint8_t* data, size_t n) {
        static uint32_t table[256];
        static bool ready = false;
        if (!ready) {
            for (uint32_t i = 0; i < 256; ++i) {
                uint32_t c = i << 24;
                for (int k = 0; k < 8; ++k)
                    c = (c & 0x80000000u) ? (c << 1) ^ 0x04C11DB7u : (c << 1);
                table[i] = c;
            }
            ready = true;
        }
        for (size_t i = 0; i < n; ++i)
            crc = (crc << 8) ^ table[((crc >> 24) ^ data[i]) & 0xFF];
        return crc;
    }
    // Fixed gap table for randomised blocks (format specification constant).
    static const int16_t* RNums() {
        static const int16_t kRNums[512] = {
            619,720,127,481,931,816,813,233,566,247,985,724,205,454,863,491,
            741,242,949,214,733,859,335,708,621,574,73,654,730,472,419,436,
            278,496,867,210,399,680,480,51,878,465,811,169,869,675,611,697,
            867,561,862,687,507,283,482,129,807,591,733,623,150,238,59,379,
            684,877,625,169,643,105,170,607,520,932,727,476,693,425,174,647,
            73,122,335,530,442,853,695,249,445,515,909,545,703,919,874,474,
            882,500,594,612,641,801,220,162,819,984,589,513,495,799,161,604,
            958,533,221,400,386,867,600,782,382,596,414,171,516,375,682,485,
            911,276,98,553,163,354,666,933,424,341,533,870,227,730,475,186,
            263,647,537,686,600,224,469,68,770,919,190,373,294,822,808,206,
            184,943,795,384,383,461,404,758,839,887,715,67,618,276,204,918,
            873,777,604,560,951,160,578,722,79,804,96,409,713,940,652,934,
            970,447,318,353,859,672,112,785,645,863,803,350,139,93,354,99,
            820,908,609,772,154,274,580,184,79,626,630,742,653,282,762,623,
            680,81,927,626,789,125,411,521,938,300,821,78,343,175,128,250,
            170,774,972,275,999,639,495,78,352,126,857,956,358,619,580,124,
            737,594,701,612,669,112,134,694,363,992,809,743,168,974,944,375,
            748,52,600,747,642,182,862,81,344,805,988,739,511,655,814,334,
            249,515,897,955,664,981,649,113,974,459,893,228,433,837,553,268,
            926,240,102,654,459,51,686,754,806,760,493,403,415,394,687,700,
            946,670,656,610,738,392,760,799,887,653,978,321,576,617,626,502,
            894,679,243,440,680,879,194,572,640,724,926,56,204,700,707,151,
            457,449,797,195,791,558,945,679,297,59,87,824,713,663,412,693,
            342,606,134,108,571,364,631,212,174,643,304,329,343,97,430,751,
            497,314,983,374,822,928,140,206,73,263,980,736,876,478,430,305,
            170,514,364,692,829,82,855,953,676,246,369,970,294,750,807,827,
            150,790,288,923,804,378,215,828,592,281,565,555,710,82,896,831,
            547,261,524,462,293,465,502,56,661,821,976,991,658,869,905,758,
            745,193,768,550,608,933,378,286,215,979,792,961,61,688,793,644,
            986,403,106,366,905,644,372,567,466,434,645,210,389,550,919,135,
            780,773,635,389,707,100,626,958,165,504,920,176,193,713,857,265,
            203,50,668,108,645,990,626,197,510,357,358,850,858,364,936,638, };
        return kRNums;
    }
    struct Huff {
        // Canonical decode tables for one group.
        int minLen = 0, maxLen = 0;
        int count[24] = {};
        int firstCode[24] = {};
        int firstSym[24] = {};
        std::vector<int> syms;   // symbols sorted by (length, symbol)
        bool Build(const std::vector<int>& lengths) {
            minLen = 24; maxLen = 0;
            memset(count, 0, sizeof(count));
            for (int l : lengths) {
                if (l < 0 || l > 23) return false;
                if (l) {
                    ++count[l];
                    if (l < minLen) minLen = l;
                    if (l > maxLen) maxLen = l;
                }
            }
            if (maxLen == 0) return false;
            int code = 0, symIdx = 0;
            for (int l = 1; l <= maxLen; ++l) {
                firstCode[l] = code;
                firstSym[l] = symIdx;
                symIdx += count[l];
                code = (code + count[l]) << 1;
                if (code > (1 << (l + 1))) return false;   // over-subscribed
            }
            syms.clear();
            for (int l = 1; l <= maxLen; ++l)
                for (size_t s = 0; s < lengths.size(); ++s)
                    if (lengths[s] == l) syms.push_back((int)s);
            return true;
        }
    };
    int DecodeSym(const Huff& h) {
        int code = 0;
        for (int l = 1; l <= h.maxLen; ++l) {
            code = (code << 1) | Bit();
            if (error) return -1;
            if (l >= h.minLen) {
                int idx = code - h.firstCode[l];
                if (idx >= 0 && idx < h.count[l])
                    return h.syms[h.firstSym[l] + idx];
            }
        }
        error = true;
        return -1;
    }
    // Decode one block; appends RLE1-expanded bytes via emit(byte) which
    // returns false to stop. Sets blockCrcOut to the computed block CRC.
    template <typename Emit>
    bool DecodeBlock(int blockSize100k, uint32_t storedCrc, Emit&& emit,
                     uint32_t& computedCrc, bool& stopped) {
        bool randomised = Bit() != 0;
        uint32_t origPtr = Bits(24);
        // Symbol map.
        bool inUse[256] = {};
        int nInUse = 0;
        uint32_t groups16 = Bits(16);
        for (int g = 0; g < 16; ++g) {
            if (groups16 & (0x8000u >> g)) {
                uint32_t bits = Bits(16);
                for (int i = 0; i < 16; ++i) {
                    if (bits & (0x8000u >> i)) {
                        inUse[g * 16 + i] = true;
                        ++nInUse;
                    }
                }
            }
        }
        if (error || nInUse == 0) return false;
        int alphaSize = nInUse + 2;   // RUNA, RUNB, literals..., EOB
        int nGroups = (int)Bits(3);
        if (nGroups < 2 || nGroups > 6) return false;
        int nSelectors = (int)Bits(15);
        if (nSelectors < 1 || nSelectors > 18002) return false;
        std::vector<int> selectors(nSelectors);
        {
            int mtf[6] = { 0, 1, 2, 3, 4, 5 };
            for (int i = 0; i < nSelectors; ++i) {
                int j = 0;
                while (Bit()) {
                    ++j;
                    if (j >= nGroups) return false;
                }
                if (error) return false;
                int sel = mtf[j];
                for (int k = j; k > 0; --k) mtf[k] = mtf[k - 1];
                mtf[0] = sel;
                selectors[i] = sel;
            }
        }
        std::vector<Huff> tables(nGroups);
        for (int g = 0; g < nGroups; ++g) {
            std::vector<int> lengths(alphaSize);
            int cur = (int)Bits(5);
            for (int s = 0; s < alphaSize; ++s) {
                for (;;) {
                    if (!Bit()) break;
                    if (Bit()) --cur; else ++cur;
                    if (cur < 1 || cur > 23) return false;
                }
                lengths[s] = cur;
            }
            if (error || !tables[g].Build(lengths)) return false;
        }
        // MTF list of in-use bytes.
        uint8_t mtf[256];
        int mtfSize = 0;
        for (int i = 0; i < 256; ++i) if (inUse[i]) mtf[mtfSize++] = (uint8_t)i;
        // Decode symbols into the BWT last column (ll), expanding RUNA/RUNB
        // zero-runs (each zero = one copy of the current MTF front byte).
        std::string ll;
        ll.reserve((size_t)blockSize100k * 100000);
        size_t maxBlock = (size_t)blockSize100k * 100000;
        int selIdx = 0, groupLeft = 0;
        const Huff* table = nullptr;
        long long run = 0;
        long long runMult = 1;
        auto flushRun = [&]() -> bool {
            if (run > 0) {
                if (ll.size() + (size_t)run > maxBlock) return false;
                ll.append((size_t)run, (char)mtf[0]);
                run = 0;
                runMult = 1;
            }
            return true;
        };
        for (;;) {
            if (groupLeft == 0) {
                if (selIdx >= nSelectors) return false;
                table = &tables[selectors[selIdx++]];
                groupLeft = 50;
            }
            --groupLeft;
            int sym = DecodeSym(*table);
            if (sym < 0 || error) return false;
            if (sym == alphaSize - 1) break;          // EOB
            if (sym == 0 || sym == 1) {               // RUNA / RUNB
                run += (long long)(sym + 1) * runMult;
                runMult *= 2;
                if (run > (long long)maxBlock) return false;
                continue;
            }
            if (!flushRun()) return false;
            int pos = sym - 1;                        // MTF position 1..
            if (pos >= mtfSize) return false;
            uint8_t byte = mtf[pos];
            for (int k = pos; k > 0; --k) mtf[k] = mtf[k - 1];
            mtf[0] = byte;
            ll.push_back((char)byte);
            if (ll.size() > maxBlock) return false;
        }
        if (!flushRun()) return false;
        if (origPtr >= ll.size() && !ll.empty()) return false;
        // Inverse BWT: build the link array from byte counts.
        size_t n = ll.size();
        std::vector<uint32_t> link(n);
        {
            uint32_t count[256] = {};
            for (char c : ll) ++count[(uint8_t)c];
            uint32_t start[256];
            uint32_t sum = 0;
            for (int i = 0; i < 256; ++i) { start[i] = sum; sum += count[i]; }
            uint32_t seen[256] = {};
            for (size_t i = 0; i < n; ++i) {
                uint8_t c = (uint8_t)ll[i];
                link[start[c] + seen[c]++] = (uint32_t)i;
            }
        }
        // Walk the ring emitting bytes, undoing randomisation (flip bit 0
        // at table gaps, counting every BWT byte incl. RLE1 count bytes),
        // then RLE1: 4 equal bytes are followed by a repeat count byte.
        computedCrc = 0xFFFFFFFFu;
        stopped = false;
        int rCounter = 0, rPos = 0;
        const int16_t* rNums = RNums();
        uint32_t idx = n ? link[origPtr] : 0;
        int runByte = -1, runLen = 0;
        bool expectCount = false;
        auto emitCrc = [&](uint8_t byte) -> bool {
            computedCrc = CrcUpdate(computedCrc, &byte, 1);
            if (!emit(byte)) { stopped = true; return false; }
            return true;
        };
        for (size_t i = 0; i < n; ++i) {
            uint8_t byte = (uint8_t)ll[idx];
            idx = link[idx];
            if (randomised) {
                if (rCounter == 0) rCounter = rNums[rPos++ & 511];
                --rCounter;
                if (rCounter == 1) byte ^= 1;
            }
            if (expectCount) {
                expectCount = false;
                for (int k = 0; k < byte; ++k)
                    if (!emitCrc((uint8_t)runByte)) return true;
                runByte = -1;
                runLen = 0;
                continue;
            }
            if (!emitCrc(byte)) return true;
            if (byte == runByte) {
                if (++runLen == 4) expectCount = true;
            } else {
                runByte = byte;
                runLen = 1;
            }
        }
        if (expectCount) return false;   // block ends inside an RLE1 run
        computedCrc ^= 0xFFFFFFFFu;
        (void)storedCrc;
        return true;
    }
    // Decode a whole bzip2 stream (possibly several concatenated streams).
    // Trailing garbage after the final stream is ignored only if it cannot
    // be another stream header. `stopped` = sink asked to stop early.
    bool Decode(const uint8_t* data, size_t length, const Fmt478Sink& sink,
                bool& stopped) {
        d = data; len = length; bitPos = 0; error = false;
        stopped = false;
        bool anyStream = false;
        std::string chunk;
        chunk.reserve(65536);
        auto flushChunk = [&]() -> bool {
            if (chunk.empty()) return true;
            bool ok = sink((const uint8_t*)chunk.data(), chunk.size());
            chunk.clear();
            return ok;
        };
        while (bitPos / 8 + 4 <= len) {
            size_t byteAt = bitPos / 8;
            // Streams are byte-aligned; skip padding bits of previous one.
            if (bitPos % 8) bitPos += 8 - (bitPos % 8);
            byteAt = bitPos / 8;
            if (byteAt + 4 > len) break;
            if (memcmp(d + byteAt, "BZh", 3) != 0 ||
                d[byteAt + 3] < '1' || d[byteAt + 3] > '9') {
                break;   // not another stream
            }
            int blockSize100k = d[byteAt + 3] - '0';
            bitPos += 32;
            uint32_t combinedCrc = 0;
            for (;;) {
                uint64_t magic = 0;
                for (int i = 0; i < 48; ++i) magic = (magic << 1) | (uint64_t)Bit();
                if (error) return false;
                if (magic == 0x177245385090ULL) {   // end-of-stream
                    uint32_t storedCombined = Bits(32);
                    if (error) return false;
                    if (storedCombined != combinedCrc) return false;
                    anyStream = true;
                    break;
                }
                if (magic != 0x314159265359ULL) return false;
                uint32_t storedCrc = Bits(32);
                uint32_t computedCrc = 0;
                bool blockStopped = false;
                auto emit = [&](uint8_t byte) -> bool {
                    chunk.push_back((char)byte);
                    if (chunk.size() >= 65536) return flushChunk();
                    return true;
                };
                if (!DecodeBlock(blockSize100k, storedCrc, emit,
                                 computedCrc, blockStopped))
                    return false;
                if (blockStopped || !flushChunk()) {
                    stopped = true;
                    return true;
                }
                if (computedCrc != storedCrc) return false;
                combinedCrc = ((combinedCrc << 1) | (combinedCrc >> 31)) ^
                              storedCrc;
            }
        }
        if (!flushChunk()) stopped = true;
        return anyStream;
    }
};
static bool Fmt478Bzip2Decode(const uint8_t* data, size_t len,
                              const Fmt478Sink& sink, bool& stopped) {
    Fmt478Bzip2 bz;
    return bz.Decode(data, len, sink, stopped);
}
static bool Fmt478Bzip2DecodeToString(const uint8_t* data, size_t len,
                                      std::string& out, size_t cap) {
    out.clear();
    bool stopped = false;
    bool ok = Fmt478Bzip2Decode(data, len,
        [&](const uint8_t* buf, size_t n) {
            if (out.size() + n > cap) return false;
            out.append((const char*)buf, n);
            return true;
        }, stopped);
    return ok && !stopped;
}

// ------------------------------------------------------------------ BCJ
// x86 branch filter (single stream), decode direction: absolute operands
// written by the encoder become relative again. Two dialects exist:
//  - 7z BCJ (coder 03 03 01 03): every E8/E9 with 4 following bytes is
//    converted, operand += startPos + pos + 5 on encode.
//  - XZ x86 filter (id 0x04): same conversion but a mask of recent E8/E9
//    bytes suppresses conversion inside a just-converted operand, and an
//    optional start offset property applies.
// Both are handled by Fmt478BcjX86Decode with the xzDialect flag; the
// buffer is converted in place and may be a whole folder/file image
// (conversion is position-dependent, so partial buffers need startPos set
// to the absolute position of buf[0]).
static void Fmt478BcjX86Decode(uint8_t* buf, size_t len, uint32_t startPos,
                               bool xzDialect) {
    if (len < 5) return;
    auto rd32 = [&](size_t at) -> uint32_t {
        return (uint32_t)buf[at] | ((uint32_t)buf[at+1] << 8) |
               ((uint32_t)buf[at+2] << 16) | ((uint32_t)buf[at+3] << 24);
    };
    auto wr32 = [&](size_t at, uint32_t v) {
        for (int i = 0; i < 4; ++i) buf[at+i] = (uint8_t)(v >> (8*i));
    };
    if (!xzDialect) {
        for (size_t i = 0; i + 5 <= len; ++i) {
            if (buf[i] == 0xE8 || buf[i] == 0xE9) {
                uint32_t absAddr = rd32(i + 1);
                wr32(i + 1, absAddr - (startPos + (uint32_t)i + 5));
                i += 4;
            }
        }
        return;
    }
    // XZ dialect (liblzma x86 filter): prev_mask tracks E8/E9 in the last
    // three bytes; conversion is allowed only for certain mask patterns,
    // which keeps operands containing E8/E9 bytes from being re-converted.
    static const bool kMaskAllowed[8] = {
        true, true, true, false, true, false, false, false };
    static const int kMaskBitNum[8] = { 0, 1, 2, 2, 3, 3, 3, 3 };
    uint32_t prevMask = 0;
    size_t prevPos = (size_t)-1;
    for (size_t i = 0; i + 5 <= len; ++i) {
        if ((buf[i] & 0xFE) == 0xE8 &&
            (prevMask == 0 || kMaskAllowed[prevMask])) {
            // The encoder only converts when the previous E8/E9 is not too
            // close in a way the mask cannot describe; mirror that check.
            if (prevPos != (size_t)-1 &&
                i - prevPos <= (size_t)kMaskBitNum[prevMask]) {
                // Not converted by the encoder; fall through to mask update.
            } else {
                uint32_t absAddr = rd32(i + 1);
                wr32(i + 1, absAddr - (startPos + (uint32_t)i + 5));
                prevPos = i;
                prevMask = 0;
                i += 4;
                continue;
            }
        }
        prevMask = ((prevMask << 1) |
                    ((buf[i] == 0xE8 || buf[i] == 0xE9) ? 1u : 0u)) & 7u;
    }
}

// BCJ2 (7z coder 03 03 01 1B): four input streams (main, call, jump, rc),
// one output. Operands removed by the encoder are re-inserted: after an
// E8 / E9 / 0F 8x opcode in the main stream, one range-coded bit decides
// whether a 4-byte big-endian absolute target follows from the call (E8)
// or jump (E9, 0F 8x) stream; it is written little-endian relative to the
// output position after the operand. Probability models: 0F 8x -> 0,
// E9 -> 1, E8 -> 2 + byte before the E8. Output size is known from the
// folder. Note the candidate check also applies when the opcode is the
// last main-stream byte (the encoder still emits a 0 bit then), and a
// converted operand whose last byte is 0F followed by 8x in main counts
// as a conditional-jump candidate (prevByte tracking handles both).
static bool Fmt478Bcj2Decode(const uint8_t* mainStream, size_t mainLen,
                             const uint8_t* callStream, size_t callLen,
                             const uint8_t* jumpStream, size_t jumpLen,
                             const uint8_t* rcStream, size_t rcLen,
                             uint64_t outSize, const Fmt478Sink& sink,
                             bool& stopped) {
    stopped = false;
    if (rcLen < 5 || rcStream[0] != 0) return false;
    uint32_t range = 0xFFFFFFFFu;
    uint32_t code = ((uint32_t)rcStream[1] << 24) |
                    ((uint32_t)rcStream[2] << 16) |
                    ((uint32_t)rcStream[3] << 8) | rcStream[4];
    if (code == 0xFFFFFFFFu) return false;
    size_t rcPos = 5;
    uint16_t probs[258];
    for (int i = 0; i < 258; ++i) probs[i] = 1024;
    auto decodeBit = [&](int probIdx, int& bit) -> bool {
        uint32_t bound = (range >> 11) * probs[probIdx];
        if (code < bound) {
            range = bound;
            probs[probIdx] =
                (uint16_t)(probs[probIdx] + ((2048 - probs[probIdx]) >> 5));
            bit = 0;
        } else {
            code -= bound;
            range -= bound;
            probs[probIdx] =
                (uint16_t)(probs[probIdx] - (probs[probIdx] >> 5));
            bit = 1;
        }
        if (range < 0x01000000u) {
            if (rcPos >= rcLen) return false;
            range <<= 8;
            code = (code << 8) | rcStream[rcPos++];
        }
        return true;
    };
    size_t mainPos = 0, callPos = 0, jumpPos = 0;
    uint64_t ip = 0;              // output position
    int prevByte = 0;             // last output byte before the current one
    std::string chunk;
    chunk.reserve(65536);
    auto flush = [&]() -> bool {
        if (chunk.empty()) return true;
        bool ok = sink((const uint8_t*)chunk.data(), chunk.size());
        chunk.clear();
        if (!ok) stopped = true;
        return ok;
    };
    while (ip < outSize) {
        if (mainPos >= mainLen) return false;
        uint8_t b = mainStream[mainPos++];
        int before = prevByte;
        chunk.push_back((char)b);
        ++ip;
        prevByte = b;
        if (chunk.size() >= 65536 && !flush()) return true;
        bool isCall = b == 0xE8;
        bool isJump = b == 0xE9;
        bool isCond = before == 0x0F && (b & 0xF0) == 0x80;
        if (!isCall && !isJump && !isCond) continue;
        if (ip >= outSize && mainPos >= mainLen) {
            // Trailing candidate at end of output: encoder still coded a
            // bit; consume it for stream validation but emit nothing.
            int bit = 0;
            if (!decodeBit(isCall ? 2 + before : (isJump ? 1 : 0), bit))
                return false;
            if (bit) return false;
            break;
        }
        int bit = 0;
        if (!decodeBit(isCall ? 2 + before : (isJump ? 1 : 0), bit))
            return false;
        if (!bit) continue;
        const uint8_t* src;
        size_t* srcPos;
        size_t srcLen;
        if (isCall) { src = callStream; srcPos = &callPos; srcLen = callLen; }
        else { src = jumpStream; srcPos = &jumpPos; srcLen = jumpLen; }
        if (*srcPos + 4 > srcLen) return false;
        uint32_t absAddr = ((uint32_t)src[*srcPos] << 24) |
                           ((uint32_t)src[*srcPos + 1] << 16) |
                           ((uint32_t)src[*srcPos + 2] << 8) |
                           src[*srcPos + 3];
        *srcPos += 4;
        if (ip + 4 > outSize) return false;
        uint32_t rel = absAddr - (uint32_t)(ip + 4);
        for (int i = 0; i < 4; ++i) {
            uint8_t ob = (uint8_t)(rel >> (8 * i));
            chunk.push_back((char)ob);
            ++ip;
            prevByte = ob;
        }
        if (chunk.size() >= 65536 && !flush()) return true;
    }
    return flush() || stopped;
}

// ------------------------------------------------------------------ 7zAES
// 7zAES coder (06 F1 07 01) properties: byte 0 bits 0-5 =
// NumCyclesPower, bit 7 = salt-size high bit, bit 6 = IV-size high bit;
// byte 1 high nibble = salt-size low bits, low nibble = IV-size low bits;
// then salt bytes, then IV bytes (zero-padded to 16). 7-Zip's own writer
// uses no salt and a 16-byte IV (props = 53 0F + IV at the default 19
// cycles), verified against a real 7z fixture.
// Key derivation: one running SHA-256 over 2^NumCyclesPower repetitions
// of (salt || password-as-UTF-16LE || round counter as u64le), counter
// starting at 0. NumCyclesPower == 0x3F is the special "no hashing" form:
// key = salt || password, zero-padded/truncated to 32 bytes.
// Encryption is AES-256-CBC, no padding removal (packed size is a
// multiple of 16; the folder unpack size trims the tail).
struct Fmt4787zAesProps {
    int numCyclesPower = 0;
    std::string salt;
    std::string iv;   // always expanded to 16 bytes
};
static bool Fmt4787zAesParseProps(const std::vector<uint8_t>& props,
                                  Fmt4787zAesProps& out) {
    if (props.empty()) return false;
    uint8_t b0 = props[0];
    out.numCyclesPower = b0 & 0x3F;
    if (out.numCyclesPower != 0x3F && out.numCyclesPower > 24)
        return false;   // unreasonable KDF cost; real writers use <= 24
    size_t saltSize = 0, ivSize = 0;
    size_t headerLen = 1;
    if (b0 & 0xC0) {
        if (props.size() < 2) return false;
        headerLen = 2;
        saltSize = ((b0 >> 7) & 1) + (props[1] >> 4);
        ivSize = ((b0 >> 6) & 1) + (props[1] & 0x0F);
    }
    if (headerLen + saltSize + ivSize != props.size()) return false;
    out.salt.assign((const char*)props.data() + headerLen, saltSize);
    out.iv.assign(16, '\0');
    if (ivSize)
        memcpy(&out.iv[0], props.data() + headerLen + saltSize,
               ivSize < 16 ? ivSize : 16);
    return true;
}
// passwordUtf16le: password encoded UTF-16LE without BOM/terminator.
static std::string Fmt4787zAesKey(const std::string& passwordUtf16le,
                                  const Fmt4787zAesProps& props) {
    if (props.numCyclesPower == 0x3F) {
        std::string key = (props.salt + passwordUtf16le).substr(0, 32);
        key.resize(32, '\0');
        return key;
    }
    Fmt478Sha256 sha;
    uint64_t rounds = 1ULL << props.numCyclesPower;
    std::string piece = props.salt + passwordUtf16le;
    for (uint64_t i = 0; i < rounds; ++i) {
        sha.Update(piece);
        uint8_t ctr[8];
        for (int k = 0; k < 8; ++k) ctr[k] = (uint8_t)(i >> (8 * k));
        sha.Update(ctr, 8);
    }
    return sha.Final();
}

// ------------------------------------------------------------------ LZX
// Microsoft LZX as used in CAB folders (window 2^15..2^21). The decoder is
// stateful across CFDATA frames: feed each frame's compressed bytes with
// its uncompressed size (32768 except the last). Bit order: 16-bit
// little-endian words, bits consumed most-significant first; the bit
// stream re-aligns to a 16-bit boundary at each frame end. Huffman trees
// are canonical, max code length 16, lengths delta-coded against the
// previous block's lengths via a 20-symbol pretree (delta = prev - code
// mod 17, the implementation behaviour). Aligned-offset blocks carry the
// 8-element aligned tree before the main/length trees (implementation
// order; the 1997 spec text lists it after), and aligned bits are used
// whenever the footer has at least 3 bits. Intel E8 reverse translation
// is applied per frame when the header flag is set. A headerless mode
// (WIM-style chunks: no E8 header, reset per chunk) is available via
// Reset(windowBits, false, true) and is host-tested against wimlib LZX
// chunks (WIM block header: 3-bit type, then a 1-bit full-32K flag or a
// 16-bit block size, instead of CAB's 24-bit block length).
struct Fmt478Lzx {
    int windowBits = 15;
    int numSlots = 30;
    bool cabHeader = true;      // first frame starts with the E8 header bit
    bool wimMode = false;       // WIM chunk block-header variant
    bool headerRead = false;
    bool intelE8 = false;
    uint32_t intelFileSize = 0;
    uint64_t totalOut = 0;      // uncompressed bytes produced (folder-wide)
    uint32_t r0 = 1, r1 = 1, r2 = 1;
    std::string window;         // recent history (translated bytes)
    std::vector<uint8_t> mainLens, lenLens;   // delta base for next block
    int blockType = 0;          // 1 verbatim, 2 aligned, 3 uncompressed
    uint32_t blockLeft = 0;     // uncompressed bytes left in block
    bool inRawBlock = false;    // uncompressed block started (R regs read)
    uint32_t rawBlockTotal = 0; // for odd-length pad at raw block end
    struct Huff {
        int count[17] = {};
        int firstCode[17] = {};
        int firstSym[17] = {};
        std::vector<int> syms;
        int maxLen = 0;
        bool Build(const std::vector<uint8_t>& lengths) {
            memset(count, 0, sizeof(count));
            maxLen = 0;
            for (uint8_t l : lengths) {
                if (l > 16) return false;
                if (l) { ++count[l]; if (l > maxLen) maxLen = l; }
            }
            if (maxLen == 0) return false;
            int code = 0, idx = 0;
            for (int l = 1; l <= 16; ++l) {
                firstCode[l] = code;
                firstSym[l] = idx;
                idx += count[l];
                code = (code + count[l]) << 1;
                if (code > (1 << (l + 1))) return false;
            }
            syms.clear();
            for (int l = 1; l <= 16; ++l)
                for (size_t s = 0; s < lengths.size(); ++s)
                    if (lengths[s] == l) syms.push_back((int)s);
            return true;
        }
    };
    Huff mainTree, lenTree, alignedTree;
    const uint8_t* in = nullptr;
    size_t inLen = 0;
    size_t bitPos = 0;          // absolute bit position in frame
    bool error = false;
    int Bit() {
        size_t bytePos = (bitPos >> 4) * 2 + (1 - ((bitPos >> 3) & 1));
        if (bytePos >= inLen) { error = true; return 0; }
        int v = (in[bytePos] >> (7 - (bitPos & 7))) & 1;
        ++bitPos;
        return v;
    }
    uint32_t Bits(int n) {
        uint32_t v = 0;
        for (int i = 0; i < n; ++i) v = (v << 1) | (uint32_t)Bit();
        return v;
    }
    int DecodeSym(const Huff& h) {
        int code = 0;
        for (int l = 1; l <= h.maxLen; ++l) {
            code = (code << 1) | Bit();
            if (error) return -1;
            int idx = code - h.firstCode[l];
            if (idx >= 0 && idx < h.count[l])
                return h.syms[h.firstSym[l] + idx];
        }
        error = true;
        return -1;
    }
    static int SlotsForWindow(int bits) {
        // Implementation table: 32K=30, 64K=32, 128K=34, 256K=36, 512K=38,
        // 1M=42, 2M=50 (first slot whose base >= window size).
        static const int kSlots[7] = { 30, 32, 34, 36, 38, 42, 50 };
        if (bits < 15 || bits > 21) return 0;
        return kSlots[bits - 15];
    }
    static void SlotBaseExtra(int slot, uint32_t& base, int& extra) {
        uint32_t b = 0;
        int e = 0;
        for (int s = 0; s <= slot; ++s) {
            if (s == slot) { base = b; extra = e; return; }
            b += 1u << e;
            if (s < 3) e = 0;
            else if (s == 3) e = 1;
            else if ((s & 1) == 1 && e < 17) ++e;
        }
    }
    void Reset(int windowBits_, bool cabHeader_, bool wimMode_ = false) {
        windowBits = windowBits_;
        numSlots = SlotsForWindow(windowBits_);
        cabHeader = cabHeader_;
        wimMode = wimMode_;
        headerRead = false;
        intelE8 = false;
        intelFileSize = 0;
        totalOut = 0;
        r0 = r1 = r2 = 1;
        window.clear();
        mainLens.assign(256 + (size_t)numSlots * 8, 0);
        lenLens.assign(249, 0);
        blockType = 0;
        blockLeft = 0;
        inRawBlock = false;
        error = false;
    }
    bool ReadLengths(std::vector<uint8_t>& lens, size_t start, size_t count) {
        std::vector<uint8_t> preLens(20);
        for (int i = 0; i < 20; ++i) preLens[i] = (uint8_t)Bits(4);
        if (error) return false;
        Huff pre;
        if (!pre.Build(preLens)) return false;
        size_t i = 0;
        while (i < count) {
            int sym = DecodeSym(pre);
            if (sym < 0) return false;
            if (sym < 17) {
                int v = (int)lens[start + i] - sym;
                if (v < 0) v += 17;
                lens[start + i] = (uint8_t)v;
                ++i;
            } else if (sym == 17) {
                size_t run = 4 + Bits(4);
                if (i + run > count) return false;
                while (run--) lens[start + i++] = 0;
            } else if (sym == 18) {
                size_t run = 20 + Bits(5);
                if (i + run > count) return false;
                while (run--) lens[start + i++] = 0;
            } else {   // 19: run of one delta-coded length
                size_t run = 4 + Bits(1);
                int sym2 = DecodeSym(pre);
                if (sym2 < 0 || sym2 >= 17) return false;
                int v = (int)lens[start + i] - sym2;
                if (v < 0) v += 17;
                if (i + run > count) return false;
                while (run--) lens[start + i++] = (uint8_t)v;
            }
            if (error) return false;
        }
        return true;
    }
    bool ReadBlockHeader() {
        blockType = (int)Bits(3);
        if (blockType < 1 || blockType > 3) return false;
        if (wimMode) {
            blockLeft = Bits(1) ? 32768 : Bits(16);
        } else {
            uint32_t hi = Bits(16);
            uint32_t lo = Bits(8);
            blockLeft = (hi << 8) | lo;
        }
        if (error || blockLeft == 0) return false;
        if (blockType == 3) {
            rawBlockTotal = blockLeft;
            inRawBlock = false;   // R registers not yet read
            return true;
        }
        if (blockType == 2) {
            std::vector<uint8_t> aLens(8);
            for (int i = 0; i < 8; ++i) aLens[i] = (uint8_t)Bits(3);
            if (error || !alignedTree.Build(aLens)) return false;
        }
        if (!ReadLengths(mainLens, 0, 256)) return false;
        if (!ReadLengths(mainLens, 256, mainLens.size() - 256)) return false;
        if (!ReadLengths(lenLens, 0, lenLens.size())) return false;
        if (!mainTree.Build(mainLens)) return false;
        if (!lenTree.Build(lenLens)) return false;
        return true;
    }
    // Decode one frame: `len` compressed bytes -> exactly `outSize`
    // uncompressed bytes to the sink. False = corrupt; sink stop sets
    // *stopped and returns true.
    bool DecodeFrame(const uint8_t* data, size_t len, size_t outSize,
                     const Fmt478Sink& sink, bool& stopped) {
        stopped = false;
        if (numSlots == 0) return false;
        in = data; inLen = len; bitPos = 0; error = false;
        std::string frame;
        frame.reserve(outSize);
        if (cabHeader && !headerRead) {
            headerRead = true;
            intelE8 = Bit() != 0;
            if (intelE8) {
                uint32_t hi = Bits(16);
                uint32_t lo = Bits(16);
                intelFileSize = (hi << 16) | lo;
            }
            if (error) return false;
        }
        while (frame.size() < outSize) {
            if (blockLeft == 0 && !inRawBlock) {
                if (!ReadBlockHeader()) return false;
            }
            if (blockType == 3) {
                size_t bytePos;
                if (!inRawBlock) {
                    // Align to 16-bit boundary; R0/R1/R2 u32le, then raw.
                    bytePos = ((bitPos + 15) / 16) * 2;
                    if (bytePos + 12 > inLen) return false;
                    auto rd32 = [&](size_t at) {
                        return (uint32_t)in[at] | ((uint32_t)in[at+1] << 8) |
                               ((uint32_t)in[at+2] << 16) |
                               ((uint32_t)in[at+3] << 24);
                    };
                    r0 = rd32(bytePos);
                    r1 = rd32(bytePos + 4);
                    r2 = rd32(bytePos + 8);
                    bytePos += 12;
                    inRawBlock = true;
                } else {
                    bytePos = bitPos / 8;   // resumed raw block: frame start
                }
                size_t take = blockLeft;
                if (take > outSize - frame.size())
                    take = outSize - frame.size();
                if (bytePos + take > inLen) return false;
                frame.append((const char*)in + bytePos, take);
                blockLeft -= (uint32_t)take;
                bytePos += take;
                if (blockLeft == 0) {
                    inRawBlock = false;
                    if (rawBlockTotal & 1) ++bytePos;   // pad to even
                    if (bytePos & 1) return false;      // cannot re-sync
                    bitPos = bytePos * 8;
                } else {
                    bitPos = 0;   // next frame resumes raw at its start
                }
                continue;
            }
            int sym = DecodeSym(mainTree);
            if (sym < 0 || error) return false;
            if (sym < 256) {
                frame.push_back((char)sym);
                --blockLeft;
                continue;
            }
            int lenHeader = (sym - 256) & 7;
            int slot = (sym - 256) >> 3;
            uint32_t matchLen;
            if (lenHeader == 7) {
                int footer = DecodeSym(lenTree);
                if (footer < 0) return false;
                matchLen = (uint32_t)footer + 9;
            } else {
                matchLen = (uint32_t)lenHeader + 2;
            }
            uint32_t offset;
            if (slot == 0) {
                offset = r0;
            } else if (slot == 1) {
                offset = r1;
                r1 = r0; r0 = offset;
            } else if (slot == 2) {
                offset = r2;
                r2 = r0; r0 = offset;
            } else {
                uint32_t base;
                int extra;
                SlotBaseExtra(slot, base, extra);
                uint32_t footer = 0;
                if (blockType == 2 && extra >= 3) {
                    if (extra > 3) footer = Bits(extra - 3) << 3;
                    int aligned = DecodeSym(alignedTree);
                    if (aligned < 0) return false;
                    footer |= (uint32_t)aligned;
                } else if (extra > 0) {
                    footer = Bits(extra);
                }
                if (error) return false;
                offset = base + footer - 2;
                r2 = r1; r1 = r0; r0 = offset;
            }
            if (offset == 0 || offset > window.size() + frame.size())
                return false;
            if (matchLen > blockLeft) return false;
            size_t histSize = window.size() + frame.size();
            size_t from = histSize - offset;
            for (uint32_t i = 0; i < matchLen; ++i) {
                size_t at = from + i;
                char c = at < window.size() ? window[at]
                                            : frame[at - window.size()];
                frame.push_back(c);
            }
            blockLeft -= matchLen;
            if (frame.size() > outSize) return false;
        }
        if (frame.size() != outSize) return false;
        window += frame;
        size_t windowSize = (size_t)1 << windowBits;
        if (window.size() > windowSize)
            window.erase(0, window.size() - windowSize);
        std::string out = frame;
        if (intelE8 && totalOut < 0x40000000ULL && out.size() > 6) {
            // No translation on the last 6 bytes of the frame.
            for (size_t i = 0; i < out.size() - 6; ++i) {
                if ((uint8_t)out[i] != 0xE8) continue;
                int32_t stored = (int32_t)((uint32_t)(uint8_t)out[i+1] |
                    ((uint32_t)(uint8_t)out[i+2] << 8) |
                    ((uint32_t)(uint8_t)out[i+3] << 16) |
                    ((uint32_t)(uint8_t)out[i+4] << 24));
                int64_t curPos = (int64_t)(totalOut + i);
                int64_t rel;
                if (stored >= 0 && (uint32_t)stored < intelFileSize)
                    rel = (int64_t)stored - curPos;
                else if (stored < 0 && (int64_t)stored >= -curPos)
                    rel = (int64_t)stored + intelFileSize;
                else
                    continue;
                uint32_t v = (uint32_t)(int32_t)rel;
                for (int k = 0; k < 4; ++k)
                    out[i + 1 + k] = (char)(v >> (8 * k));
            }
        }
        totalOut += outSize;
        if (!sink((const uint8_t*)out.data(), out.size())) stopped = true;
        return true;
    }
};
