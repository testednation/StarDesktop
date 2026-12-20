// ============================================================================
// 4.78.0 AirBridge slice C: PWA + Web Push, drag-evidence v2, HTTPS SAN cert
// + downloadable cert, mDNS responder, Windows service host mode, and the
// Chrome extension token API. Clean-room native code; no upstream code used.
//
// Included at the END of feat_v477_airbridge.h (which is included after
// feat_v476_airbridge.h). The Ab478* hooks used earlier are forward-declared
// at the top of feat_v476_airbridge.h.
//
// Layout: a pure std-only section first (SHA-256/HMAC/HKDF, P-256 ECDSA +
// ECDH, AES-128-GCM, RFC 8291 aes128gcm Web Push encryption, mDNS packet
// build/parse, SAN/manifest/service-worker builders, extension token logic).
// It compiles standalone with -DAB478_PURE_ONLY for host tests and is
// exercised by Ab478PureSelfTest() from SelfTest477AirBridge. The Windows
// section after it wires routes, commands, threads and the service host.
//
// Honest limits: PWA install + Web Push need a secure context (HTTPS :8976
// with the self-signed cert accepted, or localhost); plain-HTTP LAN origins
// cannot register a service worker in Chrome/Android, and iOS requires the
// PWA to be added to the Home Screen (16.4+) before push works and still has
// no navigator.vibrate. mDNS may contend with the Windows DNS Client cache
// service on UDP 5353. Drag detection remains a heuristic (no public OLE
// drag-start event; UIA Drag pattern events are not raised by Explorer).
// ============================================================================
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>
#include <algorithm>

// ---- pure: base64 / base64url / hex ----------------------------------------
static std::string Ab478B64UrlEncode(const std::string& in) {
    static const char* T = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    std::string out;
    for (size_t i = 0; i < in.size(); i += 3) {
        unsigned a = (unsigned char)in[i];
        unsigned b = i + 1 < in.size() ? (unsigned char)in[i + 1] : 0;
        unsigned c = i + 2 < in.size() ? (unsigned char)in[i + 2] : 0;
        out += T[a >> 2];
        out += T[((a & 3) << 4) | (b >> 4)];
        if (i + 1 < in.size()) out += T[((b & 15) << 2) | (c >> 6)];
        if (i + 2 < in.size()) out += T[c & 63];
    }
    return out;
}
// Accepts standard and URL-safe alphabets, with or without padding.
static bool Ab478B64Decode(const std::string& in, std::string& out) {
    out.clear();
    int val = 0, bits = -8;
    for (char ch : in) {
        int d;
        if (ch >= 'A' && ch <= 'Z') d = ch - 'A';
        else if (ch >= 'a' && ch <= 'z') d = ch - 'a' + 26;
        else if (ch >= '0' && ch <= '9') d = ch - '0' + 52;
        else if (ch == '+' || ch == '-') d = 62;
        else if (ch == '/' || ch == '_') d = 63;
        else if (ch == '=') break;
        else if (ch == ' ' || ch == '\r' || ch == '\n' || ch == '\t') continue;
        else return false;
        val = (val << 6) | d;
        bits += 6;
        if (bits >= 0) {
            out.push_back((char)((val >> bits) & 0xFF));
            val &= (1 << bits) - 1;
            bits -= 8;
        }
    }
    return true;
}
static std::string Ab478HexEncode(const std::string& in) {
    static const char* H = "0123456789abcdef";
    std::string o;
    for (unsigned char c : in) { o += H[c >> 4]; o += H[c & 15]; }
    return o;
}
static bool Ab478HexDecode(const std::string& in, std::string& out) {
    if (in.size() % 2) return false;
    out.clear();
    auto hv = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    };
    for (size_t i = 0; i < in.size(); i += 2) {
        int a = hv(in[i]), b = hv(in[i + 1]);
        if (a < 0 || b < 0) return false;
        out.push_back((char)(a * 16 + b));
    }
    return true;
}
static bool Ab478ConstTimeEq(const std::string& a, const std::string& b) {
    size_t n = a.size() > b.size() ? a.size() : b.size();
    unsigned diff = (unsigned)(a.size() ^ b.size());
    for (size_t i = 0; i < n; ++i) {
        unsigned ca = i < a.size() ? (unsigned char)a[i] : 0;
        unsigned cb = i < b.size() ? (unsigned char)b[i] : 0;
        diff |= ca ^ cb;
    }
    return diff == 0;
}

// ---- pure: SHA-256 (FIPS 180-4), HMAC + HKDF (RFC 2104 / 5869) ------------
static std::string Ab478Sha256(const std::string& in) {
    static const uint32_t K[64] = {
        0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
        0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
        0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
        0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
        0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
        0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
        0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
        0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2 };
    uint32_t h[8] = { 0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,
                      0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19 };
    std::string msg = in;
    uint64_t bits = (uint64_t)in.size() * 8;
    msg.push_back((char)0x80);
    while (msg.size() % 64 != 56) msg.push_back('\0');
    for (int i = 7; i >= 0; --i) msg.push_back((char)(bits >> (i * 8)));
    auto rotr = [](uint32_t v, int n) { return (v >> n) | (v << (32 - n)); };
    for (size_t off = 0; off < msg.size(); off += 64) {
        uint32_t w[64];
        for (int i = 0; i < 16; ++i)
            w[i] = ((uint32_t)(unsigned char)msg[off + i * 4] << 24) |
                   ((uint32_t)(unsigned char)msg[off + i * 4 + 1] << 16) |
                   ((uint32_t)(unsigned char)msg[off + i * 4 + 2] << 8) |
                   (uint32_t)(unsigned char)msg[off + i * 4 + 3];
        for (int i = 16; i < 64; ++i) {
            uint32_t s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
            uint32_t s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }
        uint32_t a=h[0],b=h[1],c=h[2],d=h[3],e=h[4],f=h[5],g=h[6],hh=h[7];
        for (int i = 0; i < 64; ++i) {
            uint32_t S1 = rotr(e,6) ^ rotr(e,11) ^ rotr(e,25);
            uint32_t ch = (e & f) ^ (~e & g);
            uint32_t t1 = hh + S1 + ch + K[i] + w[i];
            uint32_t S0 = rotr(a,2) ^ rotr(a,13) ^ rotr(a,22);
            uint32_t mj = (a & b) ^ (a & c) ^ (b & c);
            uint32_t t2 = S0 + mj;
            hh=g; g=f; f=e; e=d+t1; d=c; c=b; b=a; a=t1+t2;
        }
        h[0]+=a; h[1]+=b; h[2]+=c; h[3]+=d; h[4]+=e; h[5]+=f; h[6]+=g; h[7]+=hh;
    }
    std::string out;
    for (int i = 0; i < 8; ++i)
        for (int s = 24; s >= 0; s -= 8) out.push_back((char)(h[i] >> s));
    return out;
}
static std::string Ab478HmacSha256(const std::string& key, const std::string& msg) {
    std::string k = key.size() > 64 ? Ab478Sha256(key) : key;
    k.resize(64, '\0');
    std::string ipad(64, '\0'), opad(64, '\0');
    for (int i = 0; i < 64; ++i) { ipad[i] = (char)(k[i] ^ 0x36); opad[i] = (char)(k[i] ^ 0x5c); }
    return Ab478Sha256(opad + Ab478Sha256(ipad + msg));
}
static std::string Ab478HkdfExpand(const std::string& prk, const std::string& info, size_t len) {
    std::string out, t;
    unsigned char counter = 1;
    while (out.size() < len) {
        t = Ab478HmacSha256(prk, t + info + std::string(1, (char)counter++));
        out += t;
    }
    out.resize(len);
    return out;
}
static std::string Ab478Hkdf(const std::string& salt, const std::string& ikm,
                             const std::string& info, size_t len) {
    std::string s = salt.empty() ? std::string(32, '\0') : salt;
    return Ab478HkdfExpand(Ab478HmacSha256(s, ikm), info, len);
}

// ---- pure: 256-bit modular arithmetic + P-256 (FIPS 186-4 / SEC 2) --------
// 8x32-bit limbs, little-endian. mulmod is double-and-add: slower than
// Barrett but small and obviously correct; a scalar multiplication is a few
// tens of milliseconds, fine for VAPID signing / per-push ECDH.
struct Ab478Bn { uint32_t v[8]; };
static Ab478Bn Ab478BnZero() { Ab478Bn r = {}; return r; }
static bool Ab478BnIsZero(const Ab478Bn& a) {
    uint32_t o = 0; for (int i = 0; i < 8; ++i) o |= a.v[i]; return o == 0;
}
static int Ab478BnCmp(const Ab478Bn& a, const Ab478Bn& b) {
    for (int i = 7; i >= 0; --i) if (a.v[i] != b.v[i]) return a.v[i] > b.v[i] ? 1 : -1;
    return 0;
}
static Ab478Bn Ab478BnAddRaw(const Ab478Bn& a, const Ab478Bn& b, uint32_t* carryOut = nullptr) {
    Ab478Bn r; uint64_t carry = 0;
    for (int i = 0; i < 8; ++i) {
        uint64_t s = (uint64_t)a.v[i] + b.v[i] + carry;
        r.v[i] = (uint32_t)s; carry = s >> 32;
    }
    if (carryOut) *carryOut = (uint32_t)carry;
    return r;
}
static Ab478Bn Ab478BnSubRaw(const Ab478Bn& a, const Ab478Bn& b) {  // requires a >= b
    Ab478Bn r; int64_t borrow = 0;
    for (int i = 0; i < 8; ++i) {
        int64_t d = (int64_t)a.v[i] - b.v[i] - borrow;
        r.v[i] = (uint32_t)d; borrow = d < 0 ? 1 : 0;
    }
    return r;
}
static Ab478Bn Ab478BnAddMod(const Ab478Bn& a, const Ab478Bn& b, const Ab478Bn& mod) {
    uint32_t carry = 0;
    Ab478Bn r = Ab478BnAddRaw(a, b, &carry);
    if (carry || Ab478BnCmp(r, mod) >= 0) r = Ab478BnSubRaw(r, mod);
    return r;
}
static Ab478Bn Ab478BnSubMod(const Ab478Bn& a, const Ab478Bn& b, const Ab478Bn& mod) {
    if (Ab478BnCmp(a, b) >= 0) return Ab478BnSubRaw(a, b);
    return Ab478BnSubRaw(Ab478BnAddRaw(a, mod), b);
}
static Ab478Bn Ab478BnMulMod(const Ab478Bn& a, const Ab478Bn& b, const Ab478Bn& mod) {
    Ab478Bn r = Ab478BnZero();
    for (int i = 255; i >= 0; --i) {
        r = Ab478BnAddMod(r, r, mod);
        if ((b.v[i >> 5] >> (i & 31)) & 1) r = Ab478BnAddMod(r, a, mod);
    }
    return r;
}
static Ab478Bn Ab478BnPowMod(const Ab478Bn& a, const Ab478Bn& e, const Ab478Bn& mod) {
    Ab478Bn r = Ab478BnZero(); r.v[0] = 1;
    for (int i = 255; i >= 0; --i) {
        r = Ab478BnMulMod(r, r, mod);
        if ((e.v[i >> 5] >> (i & 31)) & 1) r = Ab478BnMulMod(r, a, mod);
    }
    return r;
}
static Ab478Bn Ab478BnFromBytes(const unsigned char* p, size_t n) {  // big-endian, n <= 32
    Ab478Bn r = Ab478BnZero();
    for (size_t i = 0; i < n; ++i) {
        size_t fromLsb = n - 1 - i;
        r.v[fromLsb >> 2] |= (uint32_t)p[i] << ((fromLsb & 3) * 8);
    }
    return r;
}
static Ab478Bn Ab478BnFromHex(const char* hex) {
    std::string raw; Ab478HexDecode(hex, raw);
    return Ab478BnFromBytes((const unsigned char*)raw.data(), raw.size());
}
static std::string Ab478BnToBytes(const Ab478Bn& a) {  // 32 bytes big-endian
    std::string out(32, '\0');
    for (int i = 0; i < 32; ++i) {
        size_t fromLsb = 31 - (size_t)i;
        out[i] = (char)(a.v[fromLsb >> 2] >> ((fromLsb & 3) * 8));
    }
    return out;
}
struct Ab478P256 {
    Ab478Bn p, b, gx, gy, n;
    Ab478P256() {
        p  = Ab478BnFromHex("ffffffff00000001000000000000000000000000ffffffffffffffffffffffff");
        b  = Ab478BnFromHex("5ac635d8aa3a93e7b3ebbd55769886bc651d06b0cc53b0f63bce3c3e27d2604b");
        gx = Ab478BnFromHex("6b17d1f2e12c4247f8bce6e563a440f277037d812deb33a0f4a13945d898c296");
        gy = Ab478BnFromHex("4fe342e2fe1a7f9b8ee7eb4a7c0f9e162bce33576b315ececbb6406837bf51f5");
        n  = Ab478BnFromHex("ffffffff00000000ffffffffffffffffbce6faada7179e84f3b9cac2fc632551");
    }
};
static const Ab478P256& Ab478Curve() { static Ab478P256 c; return c; }
// Jacobian point (X : Y : Z), affine x = X/Z^2, y = Y/Z^3.
struct Ab478Pt { Ab478Bn x, y, z; bool inf = true; };
static Ab478Pt Ab478PtAffine(const Ab478Bn& x, const Ab478Bn& y) {
    Ab478Pt pt; pt.x = x; pt.y = y; pt.z = Ab478BnZero(); pt.z.v[0] = 1; pt.inf = false;
    return pt;
}
static Ab478Pt Ab478PtDouble(const Ab478Pt& pt) {
    const Ab478Bn& p = Ab478Curve().p;
    if (pt.inf || Ab478BnIsZero(pt.y)) return Ab478Pt();
    auto mul = [&](const Ab478Bn& a, const Ab478Bn& b2) { return Ab478BnMulMod(a, b2, p); };
    auto add = [&](const Ab478Bn& a, const Ab478Bn& b2) { return Ab478BnAddMod(a, b2, p); };
    auto sub = [&](const Ab478Bn& a, const Ab478Bn& b2) { return Ab478BnSubMod(a, b2, p); };
    Ab478Bn delta = mul(pt.z, pt.z);
    Ab478Bn gamma = mul(pt.y, pt.y);
    Ab478Bn beta = mul(pt.x, gamma);
    Ab478Bn alpha = mul(sub(pt.x, delta), add(pt.x, delta));
    alpha = add(add(alpha, alpha), alpha);                       // 3*(X-delta)*(X+delta), a = -3
    Ab478Bn beta2 = add(beta, beta), beta4 = add(beta2, beta2), beta8 = add(beta4, beta4);
    Ab478Pt r; r.inf = false;
    r.x = sub(mul(alpha, alpha), beta8);
    Ab478Bn yz = add(pt.y, pt.z);
    r.z = sub(sub(mul(yz, yz), gamma), delta);                   // 2*Y*Z
    Ab478Bn gamma2 = mul(gamma, gamma);
    Ab478Bn g2 = add(gamma2, gamma2), g4 = add(g2, g2), g8 = add(g4, g4);
    r.y = sub(mul(alpha, sub(beta4, r.x)), g8);
    return r;
}
static Ab478Pt Ab478PtAdd(const Ab478Pt& p1, const Ab478Pt& p2) {
    const Ab478Bn& p = Ab478Curve().p;
    if (p1.inf) return p2;
    if (p2.inf) return p1;
    auto mul = [&](const Ab478Bn& a, const Ab478Bn& b2) { return Ab478BnMulMod(a, b2, p); };
    auto add = [&](const Ab478Bn& a, const Ab478Bn& b2) { return Ab478BnAddMod(a, b2, p); };
    auto sub = [&](const Ab478Bn& a, const Ab478Bn& b2) { return Ab478BnSubMod(a, b2, p); };
    Ab478Bn z1z1 = mul(p1.z, p1.z), z2z2 = mul(p2.z, p2.z);
    Ab478Bn u1 = mul(p1.x, z2z2), u2 = mul(p2.x, z1z1);
    Ab478Bn s1 = mul(mul(p1.y, p2.z), z2z2), s2 = mul(mul(p2.y, p1.z), z1z1);
    Ab478Bn h = sub(u2, u1);
    if (Ab478BnIsZero(h)) {
        if (Ab478BnCmp(s1, s2) != 0) return Ab478Pt();           // P + (-P)
        return Ab478PtDouble(p1);
    }
    Ab478Bn h2 = add(h, h);
    Ab478Bn i = mul(h2, h2);
    Ab478Bn j = mul(h, i);
    Ab478Bn r0 = sub(s2, s1); r0 = add(r0, r0);
    Ab478Bn v = mul(u1, i);
    Ab478Pt r; r.inf = false;
    r.x = sub(sub(mul(r0, r0), j), add(v, v));
    Ab478Bn s1j = mul(s1, j); s1j = add(s1j, s1j);
    r.y = sub(mul(r0, sub(v, r.x)), s1j);
    Ab478Bn zz = add(p1.z, p2.z);
    r.z = mul(sub(sub(mul(zz, zz), z1z1), z2z2), h);
    return r;
}
static Ab478Pt Ab478PtMul(const Ab478Bn& scalar, const Ab478Pt& pt) {
    Ab478Pt r;  // infinity
    for (int i = 255; i >= 0; --i) {
        r = Ab478PtDouble(r);
        if ((scalar.v[i >> 5] >> (i & 31)) & 1) r = Ab478PtAdd(r, pt);
    }
    return r;
}
static bool Ab478PtToAffine(const Ab478Pt& pt, Ab478Bn& x, Ab478Bn& y) {
    if (pt.inf || Ab478BnIsZero(pt.z)) return false;
    const Ab478Bn& p = Ab478Curve().p;
    Ab478Bn pm2 = Ab478BnSubRaw(p, [] { Ab478Bn t = Ab478BnZero(); t.v[0] = 2; return t; }());
    Ab478Bn zinv = Ab478BnPowMod(pt.z, pm2, p);
    Ab478Bn zinv2 = Ab478BnMulMod(zinv, zinv, p);
    x = Ab478BnMulMod(pt.x, zinv2, p);
    y = Ab478BnMulMod(pt.y, Ab478BnMulMod(zinv2, zinv, p), p);
    return true;
}
static bool Ab478OnCurve(const Ab478Bn& x, const Ab478Bn& y) {
    const Ab478P256& c = Ab478Curve();
    if (Ab478BnCmp(x, c.p) >= 0 || Ab478BnCmp(y, c.p) >= 0) return false;
    Ab478Bn lhs = Ab478BnMulMod(y, y, c.p);
    Ab478Bn x3 = Ab478BnMulMod(Ab478BnMulMod(x, x, c.p), x, c.p);
    Ab478Bn x3m3x = Ab478BnSubMod(x3, Ab478BnAddMod(Ab478BnAddMod(x, x, c.p), x, c.p), c.p);
    Ab478Bn rhs = Ab478BnAddMod(x3m3x, c.b, c.p);
    return Ab478BnCmp(lhs, rhs) == 0;
}
// Parse an uncompressed point 0x04||X||Y (65 bytes). Validates on-curve.
static bool Ab478ParsePubKey(const std::string& pub, Ab478Bn& x, Ab478Bn& y) {
    if (pub.size() != 65 || (unsigned char)pub[0] != 0x04) return false;
    x = Ab478BnFromBytes((const unsigned char*)pub.data() + 1, 32);
    y = Ab478BnFromBytes((const unsigned char*)pub.data() + 33, 32);
    return Ab478OnCurve(x, y);
}
static bool Ab478PrivValid(const Ab478Bn& d) {
    return !Ab478BnIsZero(d) && Ab478BnCmp(d, Ab478Curve().n) < 0;
}
// Public key (65 bytes) for a 32-byte private scalar. Empty on invalid key.
static std::string Ab478PubFromPriv(const std::string& priv32) {
    if (priv32.size() != 32) return "";
    Ab478Bn d = Ab478BnFromBytes((const unsigned char*)priv32.data(), 32);
    if (!Ab478PrivValid(d)) return "";
    Ab478Pt q = Ab478PtMul(d, Ab478PtAffine(Ab478Curve().gx, Ab478Curve().gy));
    Ab478Bn x, y;
    if (!Ab478PtToAffine(q, x, y)) return "";
    return std::string(1, (char)0x04) + Ab478BnToBytes(x) + Ab478BnToBytes(y);
}
// ECDH shared secret (32-byte X coordinate). Empty on invalid input.
static std::string Ab478Ecdh(const std::string& priv32, const std::string& pub65) {
    if (priv32.size() != 32) return "";
    Ab478Bn d = Ab478BnFromBytes((const unsigned char*)priv32.data(), 32);
    Ab478Bn qx, qy;
    if (!Ab478PrivValid(d) || !Ab478ParsePubKey(pub65, qx, qy)) return "";
    Ab478Pt s = Ab478PtMul(d, Ab478PtAffine(qx, qy));
    Ab478Bn x, y;
    if (!Ab478PtToAffine(s, x, y)) return "";
    return Ab478BnToBytes(x);
}
// RFC 6979 deterministic k (HMAC-SHA256, qlen=256). Exposed for self-tests.
static Ab478Bn Ab478Rfc6979K(const Ab478Bn& d, const std::string& hash32) {
    const Ab478Bn& n = Ab478Curve().n;
    Ab478Bn z = Ab478BnFromBytes((const unsigned char*)hash32.data(), 32);
    if (Ab478BnCmp(z, n) >= 0) z = Ab478BnSubRaw(z, n);          // bits2octets
    std::string bx = Ab478BnToBytes(d) + Ab478BnToBytes(z);
    std::string v(32, (char)0x01), k(32, (char)0x00);
    k = Ab478HmacSha256(k, v + std::string(1, (char)0x00) + bx);
    v = Ab478HmacSha256(k, v);
    k = Ab478HmacSha256(k, v + std::string(1, (char)0x01) + bx);
    v = Ab478HmacSha256(k, v);
    for (;;) {
        v = Ab478HmacSha256(k, v);
        Ab478Bn cand = Ab478BnFromBytes((const unsigned char*)v.data(), 32);
        if (Ab478PrivValid(cand)) return cand;
        k = Ab478HmacSha256(k, v + std::string(1, (char)0x00));
        v = Ab478HmacSha256(k, v);
    }
}
// ECDSA sign SHA-256 digest -> raw r||s (64 bytes), low-s. Empty on bad key.
static std::string Ab478EcdsaSignHash(const std::string& priv32, const std::string& hash32) {
    if (priv32.size() != 32 || hash32.size() != 32) return "";
    const Ab478Bn& n = Ab478Curve().n;
    Ab478Bn d = Ab478BnFromBytes((const unsigned char*)priv32.data(), 32);
    if (!Ab478PrivValid(d)) return "";
    Ab478Bn z = Ab478BnFromBytes((const unsigned char*)hash32.data(), 32);
    if (Ab478BnCmp(z, n) >= 0) z = Ab478BnSubRaw(z, n);
    Ab478Bn k = Ab478Rfc6979K(d, hash32);
    Ab478Pt kg = Ab478PtMul(k, Ab478PtAffine(Ab478Curve().gx, Ab478Curve().gy));
    Ab478Bn kx, ky;
    if (!Ab478PtToAffine(kg, kx, ky)) return "";
    Ab478Bn r = kx;
    if (Ab478BnCmp(r, n) >= 0) r = Ab478BnSubRaw(r, n);
    if (Ab478BnIsZero(r)) return "";
    Ab478Bn nm2 = Ab478BnSubRaw(n, [] { Ab478Bn t = Ab478BnZero(); t.v[0] = 2; return t; }());
    Ab478Bn kinv = Ab478BnPowMod(k, nm2, n);
    Ab478Bn s = Ab478BnMulMod(kinv, Ab478BnAddMod(z, Ab478BnMulMod(r, d, n), n), n);
    if (Ab478BnIsZero(s)) return "";
    Ab478Bn half = n;  // n >> 1
    for (int i = 0; i < 7; ++i) half.v[i] = (half.v[i] >> 1) | (half.v[i + 1] << 31);
    half.v[7] >>= 1;
    if (Ab478BnCmp(s, half) > 0) s = Ab478BnSubRaw(n, s);        // low-s
    return Ab478BnToBytes(r) + Ab478BnToBytes(s);
}
static bool Ab478EcdsaVerifyHash(const std::string& pub65, const std::string& hash32,
                                 const std::string& sig64) {
    if (hash32.size() != 32 || sig64.size() != 64) return false;
    const Ab478Bn& n = Ab478Curve().n;
    Ab478Bn qx, qy;
    if (!Ab478ParsePubKey(pub65, qx, qy)) return false;
    Ab478Bn r = Ab478BnFromBytes((const unsigned char*)sig64.data(), 32);
    Ab478Bn s = Ab478BnFromBytes((const unsigned char*)sig64.data() + 32, 32);
    if (Ab478BnIsZero(r) || Ab478BnIsZero(s) ||
        Ab478BnCmp(r, n) >= 0 || Ab478BnCmp(s, n) >= 0) return false;
    Ab478Bn z = Ab478BnFromBytes((const unsigned char*)hash32.data(), 32);
    if (Ab478BnCmp(z, n) >= 0) z = Ab478BnSubRaw(z, n);
    Ab478Bn nm2 = Ab478BnSubRaw(n, [] { Ab478Bn t = Ab478BnZero(); t.v[0] = 2; return t; }());
    Ab478Bn w = Ab478BnPowMod(s, nm2, n);
    Ab478Bn u1 = Ab478BnMulMod(z, w, n);
    Ab478Bn u2 = Ab478BnMulMod(r, w, n);
    Ab478Pt pt = Ab478PtAdd(Ab478PtMul(u1, Ab478PtAffine(Ab478Curve().gx, Ab478Curve().gy)),
                            Ab478PtMul(u2, Ab478PtAffine(qx, qy)));
    Ab478Bn x, y;
    if (!Ab478PtToAffine(pt, x, y)) return false;
    if (Ab478BnCmp(x, n) >= 0) x = Ab478BnSubRaw(x, n);
    return Ab478BnCmp(x, r) == 0;
}

// ---- pure: AES-128 (FIPS 197) + GCM (NIST SP 800-38D) ----------------------
// S-box generated from GF(2^8) inversion + affine transform (no table to
// transcribe wrongly); validated against the FIPS 197 example in self-tests.
static unsigned char Ab478GfMul(unsigned char a, unsigned char b) {
    unsigned char r = 0;
    while (b) {
        if (b & 1) r ^= a;
        a = (a & 0x80) ? (unsigned char)((a << 1) ^ 0x1b) : (unsigned char)(a << 1);
        b >>= 1;
    }
    return r;
}
static const unsigned char* Ab478AesSbox() {
    static unsigned char sbox[256];
    static bool init = false;
    if (!init) {
        init = true;
        for (int i = 0; i < 256; ++i) {
            unsigned char inv = 0;
            if (i) {  // brute-force inverse; runs once
                for (int j = 1; j < 256; ++j)
                    if (Ab478GfMul((unsigned char)i, (unsigned char)j) == 1) { inv = (unsigned char)j; break; }
            }
            unsigned char s = inv;
            s ^= (unsigned char)((inv << 1) | (inv >> 7));
            s ^= (unsigned char)((inv << 2) | (inv >> 6));
            s ^= (unsigned char)((inv << 3) | (inv >> 5));
            s ^= (unsigned char)((inv << 4) | (inv >> 4));
            sbox[i] = (unsigned char)(s ^ 0x63);
        }
    }
    return sbox;
}
struct Ab478Aes128 { unsigned char rk[11][16]; };
static void Ab478AesKeyExpand(const unsigned char key[16], Ab478Aes128& a) {
    const unsigned char* sbox = Ab478AesSbox();
    static const unsigned char rcon[10] = { 1,2,4,8,16,32,64,128,0x1b,0x36 };
    memcpy(a.rk[0], key, 16);
    for (int round = 1; round <= 10; ++round) {
        unsigned char* prev = a.rk[round - 1];
        unsigned char* cur = a.rk[round];
        unsigned char t[4] = { sbox[prev[13]], sbox[prev[14]], sbox[prev[15]], sbox[prev[12]] };
        t[0] ^= rcon[round - 1];
        for (int i = 0; i < 4; ++i) cur[i] = prev[i] ^ t[i];
        for (int i = 4; i < 16; ++i) cur[i] = prev[i] ^ cur[i - 4];
    }
}
static void Ab478AesEncryptBlock(const Ab478Aes128& a, const unsigned char in[16], unsigned char out[16]) {
    const unsigned char* sbox = Ab478AesSbox();
    unsigned char s[16];
    for (int i = 0; i < 16; ++i) s[i] = in[i] ^ a.rk[0][i];
    for (int round = 1; round <= 10; ++round) {
        unsigned char t[16];
        for (int i = 0; i < 16; ++i) t[i] = sbox[s[i]];          // SubBytes
        // ShiftRows: state is column-major, index = row + 4*col
        for (int row = 0; row < 4; ++row)
            for (int col = 0; col < 4; ++col)
                s[row + 4 * col] = t[row + 4 * ((col + row) & 3)];
        if (round < 10) {                                        // MixColumns
            for (int col = 0; col < 4; ++col) {
                unsigned char* c = s + 4 * col;
                unsigned char x0=c[0],x1=c[1],x2=c[2],x3=c[3];
                c[0] = Ab478GfMul(x0,2) ^ Ab478GfMul(x1,3) ^ x2 ^ x3;
                c[1] = x0 ^ Ab478GfMul(x1,2) ^ Ab478GfMul(x2,3) ^ x3;
                c[2] = x0 ^ x1 ^ Ab478GfMul(x2,2) ^ Ab478GfMul(x3,3);
                c[3] = Ab478GfMul(x0,3) ^ x1 ^ x2 ^ Ab478GfMul(x3,2);
            }
        }
        for (int i = 0; i < 16; ++i) s[i] ^= a.rk[round][i];
    }
    memcpy(out, s, 16);
}
static void Ab478GhashMul(const unsigned char x[16], const unsigned char y[16], unsigned char z[16]) {
    unsigned char v[16]; memcpy(v, y, 16);
    memset(z, 0, 16);
    for (int i = 0; i < 128; ++i) {
        if ((x[i >> 3] >> (7 - (i & 7))) & 1)
            for (int j = 0; j < 16; ++j) z[j] ^= v[j];
        bool lsb = (v[15] & 1) != 0;
        for (int j = 15; j > 0; --j) v[j] = (unsigned char)((v[j] >> 1) | (v[j - 1] << 7));
        v[0] >>= 1;
        if (lsb) v[0] ^= 0xe1;                                   // R = 11100001 || 0^120
    }
}
static void Ab478Ghash(const unsigned char h[16], const std::string& data, unsigned char out[16]) {
    memset(out, 0, 16);
    for (size_t off = 0; off < data.size(); off += 16) {
        unsigned char block[16] = {};
        size_t n = data.size() - off < 16 ? data.size() - off : 16;
        memcpy(block, data.data() + off, n);
        for (int i = 0; i < 16; ++i) block[i] ^= out[i];
        Ab478GhashMul(block, h, out);
    }
}
// AES-128-GCM encrypt, 12-byte nonce, no AAD. Returns ciphertext||tag(16).
static std::string Ab478AesGcmEncrypt(const std::string& key16, const std::string& nonce12,
                                      const std::string& plain) {
    if (key16.size() != 16 || nonce12.size() != 12) return "";
    Ab478Aes128 aes; Ab478AesKeyExpand((const unsigned char*)key16.data(), aes);
    unsigned char h[16], zero[16] = {};
    Ab478AesEncryptBlock(aes, zero, h);
    unsigned char j0[16] = {};
    memcpy(j0, nonce12.data(), 12); j0[15] = 1;
    std::string cipher = plain;
    unsigned char counter[16]; memcpy(counter, j0, 16);
    for (size_t off = 0; off < plain.size(); off += 16) {
        uint32_t c = ((uint32_t)counter[12] << 24) | ((uint32_t)counter[13] << 16) |
                     ((uint32_t)counter[14] << 8) | counter[15];
        ++c;
        counter[12] = (unsigned char)(c >> 24); counter[13] = (unsigned char)(c >> 16);
        counter[14] = (unsigned char)(c >> 8); counter[15] = (unsigned char)c;
        unsigned char ks[16];
        Ab478AesEncryptBlock(aes, counter, ks);
        size_t n = plain.size() - off < 16 ? plain.size() - off : 16;
        for (size_t i = 0; i < n; ++i) cipher[off + i] = (char)(plain[off + i] ^ ks[i]);
    }
    std::string gdata = cipher;
    while (gdata.size() % 16) gdata.push_back('\0');
    std::string lenBlock(16, '\0');                              // AAD bits = 0, cipher bits
    uint64_t cbits = (uint64_t)cipher.size() * 8;
    for (int i = 0; i < 8; ++i) lenBlock[15 - i] = (char)(cbits >> (i * 8));
    gdata += lenBlock;
    unsigned char s[16], ej0[16];
    Ab478Ghash(h, gdata, s);
    Ab478AesEncryptBlock(aes, j0, ej0);
    for (int i = 0; i < 16; ++i) cipher.push_back((char)(s[i] ^ ej0[i]));
    return cipher;
}
// AES-128-GCM decrypt+verify ciphertext||tag. False on tag mismatch.
// (Used by self-tests and to prove the encrypt path round-trips.)
static bool Ab478AesGcmDecrypt(const std::string& key16, const std::string& nonce12,
                               const std::string& cipherAndTag, std::string& plainOut) {
    plainOut.clear();
    if (key16.size() != 16 || nonce12.size() != 12 || cipherAndTag.size() < 16) return false;
    std::string cipher = cipherAndTag.substr(0, cipherAndTag.size() - 16);
    std::string tag = cipherAndTag.substr(cipherAndTag.size() - 16);
    Ab478Aes128 aes; Ab478AesKeyExpand((const unsigned char*)key16.data(), aes);
    unsigned char h[16], zero[16] = {};
    Ab478AesEncryptBlock(aes, zero, h);
    unsigned char j0[16] = {};
    memcpy(j0, nonce12.data(), 12); j0[15] = 1;
    std::string gdata = cipher;
    while (gdata.size() % 16) gdata.push_back('\0');
    std::string lenBlock(16, '\0');
    uint64_t cbits = (uint64_t)cipher.size() * 8;
    for (int i = 0; i < 8; ++i) lenBlock[15 - i] = (char)(cbits >> (i * 8));
    gdata += lenBlock;
    unsigned char s[16], ej0[16];
    Ab478Ghash(h, gdata, s);
    Ab478AesEncryptBlock(aes, j0, ej0);
    std::string expect;
    for (int i = 0; i < 16; ++i) expect.push_back((char)(s[i] ^ ej0[i]));
    if (!Ab478ConstTimeEq(expect, tag)) return false;
    plainOut = cipher;
    unsigned char counter[16]; memcpy(counter, j0, 16);
    for (size_t off = 0; off < cipher.size(); off += 16) {
        uint32_t c = ((uint32_t)counter[12] << 24) | ((uint32_t)counter[13] << 16) |
                     ((uint32_t)counter[14] << 8) | counter[15];
        ++c;
        counter[12] = (unsigned char)(c >> 24); counter[13] = (unsigned char)(c >> 16);
        counter[14] = (unsigned char)(c >> 8); counter[15] = (unsigned char)c;
        unsigned char ks[16];
        Ab478AesEncryptBlock(aes, counter, ks);
        size_t n = cipher.size() - off < 16 ? cipher.size() - off : 16;
        for (size_t i = 0; i < n; ++i) plainOut[off + i] = (char)(cipher[off + i] ^ ks[i]);
    }
    return true;
}

// ---- pure: Web Push aes128gcm content encoding (RFC 8291 + RFC 8188) -------
// Single record (payloads here are small JSON, far under the 4096 record
// size). Deterministic given the ephemeral key + salt so tests can pin it;
// the Windows sender supplies fresh randomness per message.
static bool Ab478WebPushKeys(const std::string& ecdhSecret, const std::string& authSecret,
                             const std::string& uaPub65, const std::string& asPub65,
                             const std::string& salt16, std::string& cekOut, std::string& nonceOut) {
    if (ecdhSecret.size() != 32 || authSecret.size() != 16 || salt16.size() != 16) return false;
    std::string prk = Ab478HmacSha256(authSecret, ecdhSecret);
    std::string keyInfo = std::string("WebPush: info") + std::string(1, '\0') + uaPub65 + asPub65;
    std::string ikm = Ab478HkdfExpand(prk, keyInfo, 32);
    std::string prk2 = Ab478HmacSha256(salt16, ikm);
    cekOut = Ab478HkdfExpand(prk2, std::string("Content-Encoding: aes128gcm") + std::string(1, '\0'), 16);
    nonceOut = Ab478HkdfExpand(prk2, std::string("Content-Encoding: nonce") + std::string(1, '\0'), 12);
    return true;
}
// Returns the full aes128gcm body: salt(16)||rs(4 BE)||idlen(1)||asPub(65)||
// AES-GCM(plaintext||0x02). Empty on invalid input / oversize payload.
static std::string Ab478WebPushEncrypt(const std::string& uaPub65, const std::string& authSecret,
                                       const std::string& plain, const std::string& asPriv32,
                                       const std::string& salt16) {
    const uint32_t rs = 4096;
    if (plain.size() + 17 > rs) return "";                       // one record only
    std::string asPub = Ab478PubFromPriv(asPriv32);
    std::string secret = Ab478Ecdh(asPriv32, uaPub65);
    if (asPub.empty() || secret.empty()) return "";
    std::string cek, nonce;
    if (!Ab478WebPushKeys(secret, authSecret, uaPub65, asPub, salt16, cek, nonce)) return "";
    std::string record = plain + std::string(1, (char)0x02);     // last-record delimiter
    std::string body = salt16;
    body.push_back((char)(rs >> 24)); body.push_back((char)(rs >> 16));
    body.push_back((char)(rs >> 8)); body.push_back((char)rs);
    body.push_back((char)asPub.size());
    body += asPub;
    body += Ab478AesGcmEncrypt(cek, nonce, record);
    return body;
}
// Inverse of the above (self-test / verification only; the server never
// receives pushes). uaPriv32 is the subscription private key.
static bool Ab478WebPushDecrypt(const std::string& uaPriv32, const std::string& authSecret,
                                const std::string& body, std::string& plainOut) {
    plainOut.clear();
    if (body.size() < 16 + 4 + 1 + 65 + 16) return false;
    std::string salt = body.substr(0, 16);
    size_t idlen = (unsigned char)body[20];
    if (idlen != 65 || body.size() < 21 + idlen + 16) return false;
    std::string asPub = body.substr(21, idlen);
    std::string uaPub = Ab478PubFromPriv(uaPriv32);
    std::string secret = Ab478Ecdh(uaPriv32, asPub);
    if (uaPub.empty() || secret.empty()) return false;
    std::string cek, nonce;
    if (!Ab478WebPushKeys(secret, authSecret, uaPub, asPub, salt, cek, nonce)) return false;
    std::string record;
    if (!Ab478AesGcmDecrypt(cek, nonce, body.substr(21 + idlen), record)) return false;
    // Strip padding zeros, then the 0x02 last-record delimiter.
    size_t end = record.size();
    while (end > 0 && record[end - 1] == '\0') --end;
    if (end == 0 || record[end - 1] != (char)0x02) return false;
    plainOut = record.substr(0, end - 1);
    return true;
}

// ---- pure: JSON string field extraction (subscription / ext payloads) -------
static std::string Ab478JsonGetStr(const std::string& js, const std::string& key) {
    std::string pat = "\"" + key + "\"";
    size_t p = js.find(pat);
    if (p == std::string::npos) return "";
    size_t col = js.find(':', p + pat.size());
    if (col == std::string::npos) return "";
    size_t q = js.find('"', col + 1);
    if (q == std::string::npos) return "";
    std::string out;
    for (size_t i = q + 1; i < js.size(); ++i) {
        char c = js[i];
        if (c == '\\' && i + 1 < js.size()) {
            char e = js[++i];
            if (e == 'n') out += '\n';
            else if (e == 't') out += '\t';
            else if (e == 'r') out += '\r';
            else if (e == 'u' && i + 4 < js.size()) {
                unsigned cp = (unsigned)strtoul(js.substr(i + 1, 4).c_str(), nullptr, 16);
                i += 4;
                if (cp >= 0xD800 && cp <= 0xDBFF && i + 6 < js.size() &&
                    js[i + 1] == '\\' && js[i + 2] == 'u') {
                    unsigned lo = (unsigned)strtoul(js.substr(i + 3, 4).c_str(), nullptr, 16);
                    if (lo >= 0xDC00 && lo <= 0xDFFF) { cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00); i += 6; }
                }
                // UTF-8 encode (pure: no WideChar dependency)
                if (cp < 0x80) out += (char)cp;
                else if (cp < 0x800) {
                    out += (char)(0xC0 | (cp >> 6)); out += (char)(0x80 | (cp & 63));
                } else if (cp < 0x10000) {
                    out += (char)(0xE0 | (cp >> 12)); out += (char)(0x80 | ((cp >> 6) & 63));
                    out += (char)(0x80 | (cp & 63));
                } else {
                    out += (char)(0xF0 | (cp >> 18)); out += (char)(0x80 | ((cp >> 12) & 63));
                    out += (char)(0x80 | ((cp >> 6) & 63)); out += (char)(0x80 | (cp & 63));
                }
            } else out += e;
            continue;
        }
        if (c == '"') break;
        out += c;
    }
    return out;
}
static std::string Ab478JsonEsc(const std::string& s) {
    std::string o;
    for (unsigned char c : s) {
        if (c == '"' || c == '\\') { o += '\\'; o += (char)c; }
        else if (c == '\n') o += "\\n";
        else if (c == '\r') o += "\\r";
        else if (c == '\t') o += "\\t";
        else if (c < 32) { char b[8]; snprintf(b, sizeof(b), "\\u%04x", c); o += b; }
        else o += (char)c;
    }
    return o;
}
// Origin (scheme://host[:port]) of an https push endpoint, for the VAPID
// "aud" claim. Empty unless the endpoint is https with a host.
static std::string Ab478PushAud(const std::string& endpoint) {
    const std::string pre = "https://";
    if (endpoint.compare(0, pre.size(), pre) != 0) return "";
    size_t slash = endpoint.find('/', pre.size());
    std::string origin = endpoint.substr(0, slash);
    if (origin.size() <= pre.size()) return "";
    for (size_t i = pre.size(); i < origin.size(); ++i) {
        char c = origin[i];
        bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                  (c >= '0' && c <= '9') || c == '.' || c == '-' || c == ':' ||
                  c == '[' || c == ']';
        if (!ok) return "";
    }
    return origin;
}
// VAPID (RFC 8292) ES256 JWT. sub is a mailto:/https: contact URI.
static std::string Ab478VapidJwt(const std::string& priv32, const std::string& aud,
                                 long long expUnix, const std::string& sub) {
    std::string header = "{\"typ\":\"JWT\",\"alg\":\"ES256\"}";
    std::string claims = "{\"aud\":\"" + Ab478JsonEsc(aud) + "\",\"exp\":" +
                         std::to_string(expUnix) + ",\"sub\":\"" + Ab478JsonEsc(sub) + "\"}";
    std::string signing = Ab478B64UrlEncode(header) + "." + Ab478B64UrlEncode(claims);
    std::string sig = Ab478EcdsaSignHash(priv32, Ab478Sha256(signing));
    if (sig.empty()) return "";
    return signing + "." + Ab478B64UrlEncode(sig);
}
struct Ab478PushSub { std::string devId, endpoint, p256dhB64, authB64; };
// Parse a PushSubscription JSON ({endpoint, keys:{p256dh, auth}}).
static bool Ab478ParsePushSub(const std::string& json, Ab478PushSub& out) {
    out.endpoint = Ab478JsonGetStr(json, "endpoint");
    out.p256dhB64 = Ab478JsonGetStr(json, "p256dh");
    out.authB64 = Ab478JsonGetStr(json, "auth");
    if (Ab478PushAud(out.endpoint).empty()) return false;
    std::string pub, auth;
    if (!Ab478B64Decode(out.p256dhB64, pub) || pub.size() != 65) return false;
    Ab478Bn x, y;
    if (!Ab478ParsePubKey(pub, x, y)) return false;
    if (!Ab478B64Decode(out.authB64, auth) || auth.size() != 16) return false;
    return true;
}

// ---- pure: extension bearer token -------------------------------------------
// Same construction as the 4.76 session cookie (devId.expiry.HMAC-SHA256 hex)
// so the server can verify with AbSessionVerify; pinned by a cross-check in
// SelfTest477AirBridge. Longer expiry than a browser session (paired device).
static std::string Ab478TokenMake(const std::string& secret, const std::string& devId, long long expiry) {
    std::string body = devId + "." + std::to_string(expiry);
    return body + "." + Ab478HexEncode(Ab478HmacSha256(secret, body));
}
static bool Ab478TokenVerify(const std::string& secret, const std::string& token,
                             long long now, std::string& devIdOut) {
    size_t p1 = token.find('.');
    if (p1 == std::string::npos) return false;
    size_t p2 = token.find('.', p1 + 1);
    if (p2 == std::string::npos) return false;
    std::string dev = token.substr(0, p1);
    long long exp = atoll(token.substr(p1 + 1, p2 - p1 - 1).c_str());
    if (dev.empty() || exp <= now) return false;
    std::string expect = Ab478HexEncode(Ab478HmacSha256(secret, token.substr(0, p2)));
    if (!Ab478ConstTimeEq(expect, token.substr(p2 + 1))) return false;
    devIdOut = dev;
    return true;
}
// Extension send kinds + URL scheme gate (no javascript:/data: smuggling).
static bool Ab478ExtKindValid(const std::string& kind) {
    return kind == "page" || kind == "link" || kind == "selection" ||
           kind == "image" || kind == "clipboard" || kind == "text";
}
static bool Ab478ExtUrlValid(const std::string& url) {
    if (url.size() > 8192) return false;
    return url.compare(0, 7, "http://") == 0 || url.compare(0, 8, "https://") == 0;
}
// Drag-apps allow/deny matching: entries are exe basenames or window class
// names, case-insensitive. Pure so the command + gather share one rule.
static std::string Ab478LowerAscii(std::string s) {
    for (auto& c : s) if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
    return s;
}
static bool Ab478DragAppMatch(const std::vector<std::string>& list, const std::string& exe,
                              const std::string& cls, const std::string& rootCls) {
    std::string e = Ab478LowerAscii(exe), c = Ab478LowerAscii(cls), r = Ab478LowerAscii(rootCls);
    size_t slash = e.find_last_of("\\/");
    if (slash != std::string::npos) e = e.substr(slash + 1);
    for (const std::string& raw : list) {
        std::string item = Ab478LowerAscii(raw);
        if (!item.empty() && (item == e || item == c || item == r)) return true;
    }
    return false;
}

// ---- pure: SAN list builder (HTTPS cert) ------------------------------------
struct Ab478San { bool isIp = false; std::string value; };  // DNS name or dotted IPv4
static bool Ab478IsIpv4(const std::string& s, unsigned char out4[4] = nullptr) {
    unsigned parts[4] = { 0, 0, 0, 0 };
    size_t pos = 0;
    for (int i = 0; i < 4; ++i) {
        if (pos >= s.size() || s[pos] < '0' || s[pos] > '9') return false;
        unsigned v = 0; int digits = 0;
        while (pos < s.size() && s[pos] >= '0' && s[pos] <= '9' && digits < 4) {
            v = v * 10 + (unsigned)(s[pos] - '0'); ++pos; ++digits;
        }
        if (v > 255 || digits > 3) return false;
        parts[i] = v;
        if (i < 3) { if (pos >= s.size() || s[pos] != '.') return false; ++pos; }
    }
    if (pos != s.size()) return false;
    if (out4) for (int i = 0; i < 4; ++i) out4[i] = (unsigned char)parts[i];
    return true;
}
static bool Ab478DnsNameValid(const std::string& s) {
    if (s.empty() || s.size() > 253) return false;
    size_t labelStart = 0;
    for (size_t i = 0; i <= s.size(); ++i) {
        if (i == s.size() || s[i] == '.') {
            size_t len = i - labelStart;
            if (len == 0 || len > 63) return false;
            if (s[labelStart] == '-' || s[i - 1] == '-') return false;
            labelStart = i + 1;
        } else {
            char c = s[i];
            bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                      (c >= '0' && c <= '9') || c == '-' || c == '_';
            if (!ok) return false;
        }
    }
    return true;
}
// SANs for the self-signed cert: LAN IP, airbridge.local, localhost, host
// name (+ host.local). Deduplicated, DNS lower-cased, invalid entries dropped.
static std::vector<Ab478San> Ab478SanList(const std::string& lanIp, const std::string& hostname) {
    std::vector<Ab478San> out;
    auto add = [&](bool isIp, const std::string& v) {
        std::string val = isIp ? v : Ab478LowerAscii(v);
        if (isIp ? !Ab478IsIpv4(val) : !Ab478DnsNameValid(val)) return;
        for (auto& e : out) if (e.isIp == isIp && e.value == val) return;
        out.push_back({ isIp, val });
    };
    add(true, lanIp);
    add(false, "airbridge.local");
    add(false, "localhost");
    add(true, "127.0.0.1");
    if (!hostname.empty()) {
        add(false, hostname);
        if (hostname.find('.') == std::string::npos) add(false, hostname + ".local");
    }
    return out;
}

// ---- pure: mDNS (RFC 6762) packet build/parse -------------------------------
struct Ab478DnsQuestion { std::string name; uint16_t qtype = 0, qclass = 0; bool unicast = false; };
static bool Ab478DnsDecodeName(const std::string& pkt, size_t& pos, std::string& nameOut) {
    nameOut.clear();
    size_t p = pos;
    bool jumped = false;
    size_t jumpEnd = 0;
    int guard = 0;
    while (true) {
        if (p >= pkt.size() || ++guard > 128) return false;
        unsigned len = (unsigned char)pkt[p];
        if (len == 0) { ++p; break; }
        if ((len & 0xC0) == 0xC0) {
            if (p + 1 >= pkt.size()) return false;
            size_t target = ((len & 0x3F) << 8) | (unsigned char)pkt[p + 1];
            if (!jumped) { jumped = true; jumpEnd = p + 2; }
            if (target >= pkt.size()) return false;
            p = target;
            continue;
        }
        if (len & 0xC0) return false;
        if (p + 1 + len > pkt.size() || len > 63) return false;
        if (!nameOut.empty()) nameOut += '.';
        nameOut += pkt.substr(p + 1, len);
        if (nameOut.size() > 253) return false;
        p += 1 + len;
    }
    pos = jumped ? jumpEnd : p;
    return true;
}
static bool Ab478MdnsParseQuery(const std::string& pkt, uint16_t& idOut,
                                std::vector<Ab478DnsQuestion>& questions) {
    questions.clear();
    if (pkt.size() < 12) return false;
    auto u16 = [&](size_t off) {
        return (uint16_t)(((unsigned char)pkt[off] << 8) | (unsigned char)pkt[off + 1]);
    };
    idOut = u16(0);
    uint16_t flags = u16(2);
    if (flags & 0x8000) return false;                            // response, not query
    uint16_t qd = u16(4);
    if (qd > 16) return false;
    size_t pos = 12;
    for (int i = 0; i < qd; ++i) {
        Ab478DnsQuestion q;
        if (!Ab478DnsDecodeName(pkt, pos, q.name)) return false;
        if (pos + 4 > pkt.size()) return false;
        q.qtype = u16(pos);
        q.qclass = u16(pos + 2);
        q.unicast = (q.qclass & 0x8000) != 0;                    // QU bit
        q.qclass &= 0x7FFF;
        pos += 4;
        questions.push_back(q);
    }
    return true;
}
static void Ab478DnsEncodeName(std::string& out, const std::string& name) {
    size_t pos = 0;
    while (pos < name.size()) {
        size_t dot = name.find('.', pos);
        std::string label = name.substr(pos, dot == std::string::npos ? std::string::npos : dot - pos);
        if (label.size() > 63) label.resize(63);
        out.push_back((char)label.size());
        out += label;
        if (dot == std::string::npos) break;
        pos = dot + 1;
    }
    out.push_back('\0');
}
struct Ab478DnsRecord { std::string name; uint16_t type = 0; uint32_t ttl = 120; std::string rdata; };
static std::string Ab478DnsRdataA(const unsigned char ip4[4]) {
    return std::string((const char*)ip4, 4);
}
static std::string Ab478DnsRdataName(const std::string& name) {
    std::string out; Ab478DnsEncodeName(out, name); return out;
}
static std::string Ab478DnsRdataSrv(uint16_t port, const std::string& target) {
    std::string out;
    out.push_back('\0'); out.push_back('\0');                    // priority
    out.push_back('\0'); out.push_back('\0');                    // weight
    out.push_back((char)(port >> 8)); out.push_back((char)port);
    Ab478DnsEncodeName(out, target);
    return out;
}
static std::string Ab478DnsRdataTxt(const std::vector<std::string>& pairs) {
    std::string out;
    if (pairs.empty()) { out.push_back('\0'); return out; }
    for (std::string p : pairs) {
        if (p.size() > 255) p.resize(255);
        out.push_back((char)p.size());
        out += p;
    }
    return out;
}
// DNS-SD instance label from the room name (single label, no dots).
static std::string Ab478MdnsInstanceLabel(const std::string& roomUtf8) {
    std::string out;
    for (char c : roomUtf8) {
        if (c == '.' || (unsigned char)c < 32) out += ' ';
        else out += c;
        if (out.size() >= 40) break;
    }
    while (!out.empty() && out.back() == ' ') out.pop_back();
    if (out.empty()) out = "StarDesktop AirBridge";
    return out;
}
// Build a response packet for the questions we own; false when none match.
// ttl=0 builds a goodbye packet. unicastWanted set when any matched question
// had the QU bit (caller may reply unicast instead of multicast).
static bool Ab478MdnsBuildResponse(const std::string& queryPkt, const unsigned char ip4[4],
                                   const std::string& roomUtf8, uint16_t port, uint32_t ttl,
                                   std::string& outPkt, bool& unicastWanted) {
    outPkt.clear();
    unicastWanted = false;
    uint16_t id = 0;
    std::vector<Ab478DnsQuestion> qs;
    if (!Ab478MdnsParseQuery(queryPkt, id, qs)) return false;
    const std::string host = "airbridge.local";
    const std::string service = "_http._tcp.local";
    const std::string instance = Ab478MdnsInstanceLabel(roomUtf8) + "._http._tcp.local";
    std::vector<Ab478DnsRecord> answers, additional;
    auto want = [](const Ab478DnsQuestion& q, uint16_t type) {
        return q.qtype == type || q.qtype == 255;                // ANY
    };
    bool matched = false;
    for (auto& q : qs) {
        if (q.qclass != 1 && q.qclass != 255) continue;          // IN / ANY only
        std::string name = Ab478LowerAscii(q.name);
        bool hit = false;
        if (name == host && (want(q, 1) || want(q, 28))) {      // A (AAAA: no v6 answer)
            if (want(q, 1)) answers.push_back({ host, 1, ttl, Ab478DnsRdataA(ip4) });
            hit = true;
        } else if (name == service && want(q, 12)) {             // PTR
            answers.push_back({ service, 12, ttl, Ab478DnsRdataName(instance) });
            additional.push_back({ instance, 33, ttl, Ab478DnsRdataSrv(port, host) });
            additional.push_back({ instance, 16, ttl,
                Ab478DnsRdataTxt({ "room=" + roomUtf8, "path=/", "app=StarDesktop AirBridge" }) });
            additional.push_back({ host, 1, ttl, Ab478DnsRdataA(ip4) });
            hit = true;
        } else if (name == Ab478LowerAscii(instance) && (want(q, 33) || want(q, 16))) {
            if (want(q, 33)) answers.push_back({ instance, 33, ttl, Ab478DnsRdataSrv(port, host) });
            if (want(q, 16)) answers.push_back({ instance, 16, ttl,
                Ab478DnsRdataTxt({ "room=" + roomUtf8, "path=/", "app=StarDesktop AirBridge" }) });
            additional.push_back({ host, 1, ttl, Ab478DnsRdataA(ip4) });
            hit = true;
        } else if (name == "_services._dns-sd._udp.local" && want(q, 12)) {
            answers.push_back({ "_services._dns-sd._udp.local", 12, ttl, Ab478DnsRdataName(service) });
            hit = true;
        }
        if (hit) { matched = true; if (q.unicast) unicastWanted = true; }
    }
    if (!matched) return false;
    auto put16 = [&](uint16_t v) {
        outPkt.push_back((char)(v >> 8)); outPkt.push_back((char)v);
    };
    put16(id);
    put16(0x8400);                                               // response + authoritative
    put16(0);                                                    // QDCOUNT (mDNS responses omit questions)
    put16((uint16_t)answers.size());
    put16(0);                                                    // NSCOUNT
    put16((uint16_t)additional.size());
    auto putRecord = [&](const Ab478DnsRecord& r) {
        Ab478DnsEncodeName(outPkt, r.name);
        put16(r.type);
        put16(0x8001);                                           // IN + cache-flush
        outPkt.push_back((char)(r.ttl >> 24)); outPkt.push_back((char)(r.ttl >> 16));
        outPkt.push_back((char)(r.ttl >> 8)); outPkt.push_back((char)r.ttl);
        put16((uint16_t)r.rdata.size());
        outPkt += r.rdata;
    };
    for (auto& r : answers) putRecord(r);
    for (auto& r : additional) putRecord(r);
    return true;
}
// Unsolicited announcement (also used with ttl=0 as goodbye): a synthetic
// query for our PTR + A names run through the response builder.
static std::string Ab478MdnsAnnounce(const unsigned char ip4[4], const std::string& roomUtf8,
                                     uint16_t port, uint32_t ttl) {
    std::string query;
    query.append(12, '\0');
    query[5] = 2;                                                // QDCOUNT = 2
    Ab478DnsEncodeName(query, "_http._tcp.local");
    query.push_back('\0'); query.push_back(12);                  // PTR
    query.push_back('\0'); query.push_back(1);                   // IN
    Ab478DnsEncodeName(query, "airbridge.local");
    query.push_back('\0'); query.push_back(1);                   // A
    query.push_back('\0'); query.push_back(1);
    std::string out; bool unicast = false;
    Ab478MdnsBuildResponse(query, ip4, roomUtf8, port, ttl, out, unicast);
    return out;
}

// ---- pure: PWA manifest + service worker ------------------------------------
static std::string Ab478PwaManifest(const std::string& roomUtf8, const std::string& accentHex) {
    std::string name = roomUtf8.empty() ? "StarDesktop AirBridge" : roomUtf8;
    std::string theme = accentHex.empty() ? "#0d1117" : accentHex;
    return "{\"name\":\"" + Ab478JsonEsc(name) + "\",\"short_name\":\"AirBridge\","
           "\"description\":\"StarDesktop AirBridge room: vault, clipboard, chat\","
           "\"start_url\":\"/\",\"scope\":\"/\",\"display\":\"standalone\","
           "\"background_color\":\"#0d1117\",\"theme_color\":\"" + Ab478JsonEsc(theme) + "\","
           "\"icons\":["
           "{\"src\":\"/icon-192.png\",\"sizes\":\"192x192\",\"type\":\"image/png\",\"purpose\":\"any\"},"
           "{\"src\":\"/icon-512.png\",\"sizes\":\"512x512\",\"type\":\"image/png\",\"purpose\":\"any\"},"
           "{\"src\":\"/icon-512.png\",\"sizes\":\"512x512\",\"type\":\"image/png\",\"purpose\":\"maskable\"}]}";
}
// Offline shell only: the room itself is live data, so /api and /ws are
// network-only. Push events show a notification and vibrate where supported.
static std::string Ab478ServiceWorkerJs() {
    return std::string(R"ABSW(// StarDesktop AirBridge service worker: offline shell + Web Push.
const CACHE='airbridge-shell-v1';
const SHELL=['/','/manifest.webmanifest','/icon-192.png','/icon-512.png'];
self.addEventListener('install',e=>{
  e.waitUntil(caches.open(CACHE).then(c=>c.addAll(SHELL)).then(()=>self.skipWaiting()));
});
self.addEventListener('activate',e=>{
  e.waitUntil(caches.keys().then(ks=>Promise.all(
    ks.filter(k=>k!==CACHE).map(k=>caches.delete(k)))).then(()=>self.clients.claim()));
});
self.addEventListener('fetch',e=>{
  const u=new URL(e.request.url);
  if(e.request.method!=='GET'||u.pathname.startsWith('/api/')||u.pathname==='/ws')return;
  if(u.pathname==='/'||u.pathname==='/index.html'){
    // Network-first for the shell so web UI updates land; cache is the
    // offline fallback only.
    e.respondWith(fetch(e.request).then(r=>{
      const copy=r.clone();
      caches.open(CACHE).then(c=>c.put('/',copy));
      return r;
    }).catch(()=>caches.match('/')));
  }else if(SHELL.includes(u.pathname)){
    e.respondWith(caches.match(e.request).then(hit=>hit||fetch(e.request)));
  }
});
self.addEventListener('push',e=>{
  let d={title:'AirBridge',body:'',tag:'airbridge'};
  try{if(e.data)Object.assign(d,e.data.json())}catch(err){if(e.data)d.body=e.data.text()}
  e.waitUntil(self.registration.showNotification(d.title,{
    body:d.body,tag:d.tag,icon:'/icon-192.png',badge:'/icon-192.png',
    vibrate:d.find?[400,150,400,150,900]:[200,100,200],
    renotify:true,data:{url:'/'}
  }));
});
self.addEventListener('notificationclick',e=>{
  e.notification.close();
  e.waitUntil(clients.matchAll({type:'window',includeUncontrolled:true}).then(cs=>{
    for(const c of cs){if('focus'in c)return c.focus()}
    return clients.openWindow('/');
  }));
});
)ABSW");
}

// ---- pure self-test (host-compilable; called from SelfTest477AirBridge) -----
static void Ab478PureSelfTest(int& checks, int& fails) {
    auto ok = [&](bool cond) { ++checks; if (!cond) ++fails; };
    auto unhex = [](const char* h) { std::string s; Ab478HexDecode(h, s); return s; };
    // SHA-256 / HMAC / HKDF vectors
    ok(Ab478HexEncode(Ab478Sha256("abc")) ==
       "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    ok(Ab478HexEncode(Ab478Sha256("")) ==
       "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    ok(Ab478HexEncode(Ab478HmacSha256(std::string(20, (char)0x0b), "Hi There")) ==
       "b0344c61d8db38535ca8afceaf0bf12b881dc200c9833da726e9376c2e32cff7");
    ok(Ab478HexEncode(Ab478Hkdf(unhex("000102030405060708090a0b0c"),
                                std::string(22, (char)0x0b),
                                unhex("f0f1f2f3f4f5f6f7f8f9"), 42)) ==
       "3cb25f25faacd57a90434f64d0362f2a2d2d0a90cf1a5a4c5db02d56ecc4c5bf34007208d5b887185865");
    // base64url round-trip + known value
    ok(Ab478B64UrlEncode("foobar") == "Zm9vYmFy");
    { std::string d; ok(Ab478B64Decode("Zm9vYmFy", d) && d == "foobar"); }
    { std::string d; ok(Ab478B64Decode("-_8", d) && d.size() == 2 &&
                         (unsigned char)d[0] == 0xfb && (unsigned char)d[1] == 0xff); }
    ok(!Ab478B64Decode("!!", *(new std::string())));
    // P-256 group law: G on curve, n*G = infinity
    {
        const Ab478P256& c = Ab478Curve();
        ok(Ab478OnCurve(c.gx, c.gy));
        Ab478Pt ng = Ab478PtMul(c.n, Ab478PtAffine(c.gx, c.gy));
        ok(ng.inf);
    }
    // RFC 6979 A.2.5 (P-256, SHA-256, "sample"): deterministic k + signature
    {
        std::string priv = unhex("c9afa9d845ba75166b5c215767b1d6934e50c3db36e89b127b8a622b120f6721");
        std::string hash = Ab478Sha256("sample");
        Ab478Bn d = Ab478BnFromBytes((const unsigned char*)priv.data(), 32);
        Ab478Bn k = Ab478Rfc6979K(d, hash);
        ok(Ab478HexEncode(Ab478BnToBytes(k)) ==
           "a6e3c57dd01abe90086538398355dd4c3b17aa873382b0f24d6129493d8aad60");
        std::string sig = Ab478EcdsaSignHash(priv, hash);
        ok(sig.size() == 64);
        ok(Ab478HexEncode(sig.substr(0, 32)) ==
           "efd48b2aacb6a8fd1140dd9cd45e81d69d2c877b56aaf991c34d0ea84eaf3716");
        std::string sHex = Ab478HexEncode(sig.substr(32));
        ok(sHex == "f7cb1c942d657c41d436c7a1b6e29f65f3e900dbb9aff4064dc4ab2f843acda8" ||
           sHex == "0834e36ad29a83bf2bc9385e491d6099c8fdf9d1ed67aa7ea5f51f93782857a9");  // low-s twin
        std::string pub = Ab478PubFromPriv(priv);
        ok(pub.size() == 65);
        ok(Ab478EcdsaVerifyHash(pub, hash, sig));
        std::string bad = sig; bad[10] ^= 1;
        ok(!Ab478EcdsaVerifyHash(pub, hash, bad));
        ok(!Ab478EcdsaVerifyHash(pub, Ab478Sha256("test"), sig));
    }
    // ECDH symmetry + invalid peer key rejection
    {
        std::string aPriv = unhex("1111111111111111111111111111111111111111111111111111111111111111");
        std::string bPriv = unhex("2222222222222222222222222222222222222222222222222222222222222222");
        std::string aPub = Ab478PubFromPriv(aPriv), bPub = Ab478PubFromPriv(bPriv);
        std::string s1 = Ab478Ecdh(aPriv, bPub), s2 = Ab478Ecdh(bPriv, aPub);
        ok(s1.size() == 32 && s1 == s2);
        std::string offCurve = bPub; offCurve[40] ^= 1;
        ok(Ab478Ecdh(aPriv, offCurve).empty());
        ok(Ab478PubFromPriv(std::string(32, '\0')).empty());
    }
    // AES-128 FIPS 197 example + GCM NIST cases 1/2
    {
        Ab478Aes128 aes;
        std::string key = unhex("000102030405060708090a0b0c0d0e0f");
        std::string pt = unhex("00112233445566778899aabbccddeeff");
        Ab478AesKeyExpand((const unsigned char*)key.data(), aes);
        unsigned char out[16];
        Ab478AesEncryptBlock(aes, (const unsigned char*)pt.data(), out);
        ok(Ab478HexEncode(std::string((const char*)out, 16)) == "69c4e0d86a7b0430d8cdb78070b4c55a");
        std::string zkey(16, '\0'), znonce(12, '\0');
        ok(Ab478HexEncode(Ab478AesGcmEncrypt(zkey, znonce, "")) ==
           "58e2fccefa7e3061367f1d57a4e7455a");
        ok(Ab478HexEncode(Ab478AesGcmEncrypt(zkey, znonce, std::string(16, '\0'))) ==
           "0388dace60b6a392f328c2b971b2fe78ab6e47d42cec13bdf53a67b21257bddf");
        std::string plain;
        std::string sealed = Ab478AesGcmEncrypt(zkey, znonce, "hello airbridge");
        ok(Ab478AesGcmDecrypt(zkey, znonce, sealed, plain) && plain == "hello airbridge");
        sealed[3] ^= 1;
        ok(!Ab478AesGcmDecrypt(zkey, znonce, sealed, plain));
    }
    // Web Push aes128gcm round-trip (deterministic ephemeral key + salt)
    {
        std::string uaPriv = unhex("3333333333333333333333333333333333333333333333333333333333333333");
        std::string asPriv = unhex("4444444444444444444444444444444444444444444444444444444444444444");
        std::string uaPub = Ab478PubFromPriv(uaPriv);
        std::string auth = unhex("00112233445566778899aabbccddeeff");
        std::string salt = unhex("ffeeddccbbaa99887766554433221100");
        std::string payload = "{\"title\":\"Find my phone\",\"find\":true}";
        std::string body = Ab478WebPushEncrypt(uaPub, auth, payload, asPriv, salt);
        ok(body.size() == 16 + 4 + 1 + 65 + payload.size() + 1 + 16);
        ok(body.substr(0, 16) == salt);
        ok((unsigned char)body[20] == 65);
        std::string back;
        ok(Ab478WebPushDecrypt(uaPriv, auth, body, back) && back == payload);
        std::string tampered = body; tampered[tampered.size() - 1] ^= 1;
        ok(!Ab478WebPushDecrypt(uaPriv, auth, tampered, back));
        ok(Ab478WebPushEncrypt(uaPub, auth, std::string(5000, 'x'), asPriv, salt).empty());
    }
    // VAPID JWT structure + signature verifies against the public key
    {
        std::string priv = unhex("5555555555555555555555555555555555555555555555555555555555555555");
        std::string jwt = Ab478VapidJwt(priv, "https://push.example.com", 1893456000,
                                        "mailto:airbridge@localhost");
        size_t d1 = jwt.find('.'), d2 = jwt.find('.', d1 + 1);
        ok(d1 != std::string::npos && d2 != std::string::npos);
        std::string header, claims, sig;
        ok(Ab478B64Decode(jwt.substr(0, d1), header) && header.find("\"ES256\"") != std::string::npos);
        ok(Ab478B64Decode(jwt.substr(d1 + 1, d2 - d1 - 1), claims) &&
           claims.find("\"aud\":\"https://push.example.com\"") != std::string::npos &&
           claims.find("\"exp\":1893456000") != std::string::npos);
        ok(Ab478B64Decode(jwt.substr(d2 + 1), sig) && sig.size() == 64);
        ok(Ab478EcdsaVerifyHash(Ab478PubFromPriv(priv),
                                Ab478Sha256(jwt.substr(0, d2)), sig));
        ok(Ab478PushAud("https://fcm.googleapis.com/fcm/send/abc") == "https://fcm.googleapis.com");
        ok(Ab478PushAud("http://insecure.example/x").empty());
        ok(Ab478PushAud("https:///x").empty());
    }
    // Push subscription parsing
    {
        std::string uaPub = Ab478PubFromPriv(
            unhex("6666666666666666666666666666666666666666666666666666666666666666"));
        std::string json = "{\"endpoint\":\"https://push.example.com/sub/1\",\"keys\":{\"p256dh\":\"" +
                           Ab478B64UrlEncode(uaPub) + "\",\"auth\":\"" +
                           Ab478B64UrlEncode(std::string(16, (char)7)) + "\"}}";
        Ab478PushSub sub;
        ok(Ab478ParsePushSub(json, sub) && sub.endpoint == "https://push.example.com/sub/1");
        ok(!Ab478ParsePushSub("{\"endpoint\":\"http://x/y\",\"keys\":{}}", sub));
        ok(!Ab478ParsePushSub("not json", sub));
    }
    // Extension token make/verify + expiry + tamper
    {
        std::string tok = Ab478TokenMake("secret", "abc123", 2000000000);
        std::string dev;
        ok(Ab478TokenVerify("secret", tok, 1900000000, dev) && dev == "abc123");
        ok(!Ab478TokenVerify("secret", tok, 2000000001, dev));
        ok(!Ab478TokenVerify("wrong", tok, 1900000000, dev));
        std::string bad = tok; bad[bad.size() - 1] ^= 1;
        ok(!Ab478TokenVerify("secret", bad, 1900000000, dev));
        ok(Ab478ExtKindValid("page") && Ab478ExtKindValid("clipboard") && !Ab478ExtKindValid("exec"));
        ok(Ab478ExtUrlValid("https://example.com/x") && !Ab478ExtUrlValid("javascript:alert(1)"));
        ok(Ab478DragAppMatch({ "explorer.exe", "CabinetWClass" }, "C:\\Windows\\explorer.exe", "x", "y"));
        ok(Ab478DragAppMatch({ "cabinetwclass" }, "other.exe", "x", "CabinetWClass"));
        ok(!Ab478DragAppMatch({ "explorer.exe" }, "chrome.exe", "Chrome_WidgetWin_1", "Chrome_WidgetWin_1"));
    }
    // SAN list builder
    {
        auto sans = Ab478SanList("192.168.1.50", "DESKTOP-ABC");
        ok(sans.size() == 6);
        ok(sans[0].isIp && sans[0].value == "192.168.1.50");
        bool hasLocal = false, hasHost = false, hasHostLocal = false, hasLoop = false;
        for (auto& s : sans) {
            if (!s.isIp && s.value == "airbridge.local") hasLocal = true;
            if (!s.isIp && s.value == "desktop-abc") hasHost = true;
            if (!s.isIp && s.value == "desktop-abc.local") hasHostLocal = true;
            if (s.isIp && s.value == "127.0.0.1") hasLoop = true;
        }
        ok(hasLocal && hasHost && hasHostLocal && hasLoop);
        auto bad = Ab478SanList("999.1.1.1", "bad host!");
        ok(bad.size() == 3);  // airbridge.local, localhost, 127.0.0.1 only
        ok(Ab478IsIpv4("10.0.0.1") && !Ab478IsIpv4("10.0.0") && !Ab478IsIpv4("10.0.0.256"));
        ok(Ab478DnsNameValid("a-b.example.local") && !Ab478DnsNameValid("-bad.local") &&
           !Ab478DnsNameValid("bad..local"));
    }
    // mDNS query parse (incl. compression pointer) + response build
    {
        std::string query;
        query.append(12, '\0');
        query[0] = 0x12; query[1] = 0x34;                        // id
        query[5] = 2;                                            // QDCOUNT
        Ab478DnsEncodeName(query, "airbridge.local");
        query.push_back('\0'); query.push_back(1);               // A
        query.push_back((char)0x80); query.push_back(1);         // IN + QU bit
        // second question: pointer to offset 12, PTR _http._tcp.local is a
        // different name, so encode it fully and add a compressed repeat
        Ab478DnsEncodeName(query, "_http._tcp.local");
        query.push_back('\0'); query.push_back(12);              // PTR
        query.push_back('\0'); query.push_back(1);
        uint16_t id = 0;
        std::vector<Ab478DnsQuestion> qs;
        ok(Ab478MdnsParseQuery(query, id, qs) && id == 0x1234 && qs.size() == 2);
        ok(qs[0].name == "airbridge.local" && qs[0].qtype == 1 && qs[0].unicast);
        ok(qs[1].name == "_http._tcp.local" && qs[1].qtype == 12 && !qs[1].unicast);
        unsigned char ip[4] = { 192, 168, 1, 50 };
        std::string resp; bool unicast = false;
        ok(Ab478MdnsBuildResponse(query, ip, "My Room", 8974, 120, resp, unicast));
        ok(unicast);
        ok(resp.size() > 12 && (unsigned char)resp[2] == 0x84);  // response+AA
        ok(resp.find(std::string((const char*)ip, 4)) != std::string::npos);
        ok(resp.find("My Room") != std::string::npos);           // instance label in PTR/SRV/TXT
        ok(resp.find("room=My Room") != std::string::npos);
        // SRV port bytes present
        ok(resp.find(std::string("\x23\x0e", 2)) != std::string::npos);  // 8974 = 0x230E
        // Unrelated query -> no response; garbage -> no crash
        std::string other;
        other.append(12, '\0'); other[5] = 1;
        Ab478DnsEncodeName(other, "printer.local");
        other.push_back('\0'); other.push_back(1);
        other.push_back('\0'); other.push_back(1);
        ok(!Ab478MdnsBuildResponse(other, ip, "My Room", 8974, 120, resp, unicast));
        ok(!Ab478MdnsBuildResponse("x", ip, "My Room", 8974, 120, resp, unicast));
        ok(!Ab478MdnsBuildResponse(std::string(12, (char)0xff), ip, "R", 8974, 120, resp, unicast));
        // Announcement + goodbye TTL
        std::string ann = Ab478MdnsAnnounce(ip, "My Room", 8974, 120);
        ok(!ann.empty());
        std::string bye = Ab478MdnsAnnounce(ip, "My Room", 8974, 0);
        ok(!bye.empty() && bye.size() == ann.size());
        ok(Ab478MdnsInstanceLabel("a.b") == "a b");
        ok(Ab478MdnsInstanceLabel("") == "StarDesktop AirBridge");
    }
    // PWA manifest + service worker content
    {
        std::string man = Ab478PwaManifest("My \"Room\"", "#58a6ff");
        ok(man.find("\"name\":\"My \\\"Room\\\"\"") != std::string::npos);
        ok(man.find("\"start_url\":\"/\"") != std::string::npos);
        ok(man.find("192x192") != std::string::npos && man.find("512x512") != std::string::npos);
        ok(man.find("\"theme_color\":\"#58a6ff\"") != std::string::npos);
        std::string sw = Ab478ServiceWorkerJs();
        ok(sw.find("addEventListener('push'") != std::string::npos);
        ok(sw.find("showNotification") != std::string::npos);
        ok(sw.find("startsWith('/api/')") != std::string::npos);
        ok(sw.find("airbridge-shell-v1") != std::string::npos);
    }
}

#ifndef AB478_PURE_ONLY
// ============================================================================
// Windows section: settings, routes, push sender, mDNS, drag evidence,
// SAN cert helpers, service host, commands. Included after 4.76 + 4.77, so
// Ab*/Ab477* helpers and state above are all visible.
// ============================================================================

// ---- 4.78 settings -----------------------------------------------------------
struct Ab478Settings {
    bool mdns = false;                       // opt-in, default OFF
    std::vector<std::wstring> dragAllow;     // exe basenames / window classes
    std::vector<std::wstring> dragDeny;
};
static Ab478Settings g_ab478Set;
static volatile LONG g_ab478Loaded = 0;
static void Ab478EnsureSettings() {
    if (InterlockedCompareExchange(&g_ab478Loaded, 1, 0) != 0) return;
    g_ab478Set.mdns = RegGetDword(L"AbMdns", 0) != 0;
    g_ab478Set.dragAllow = RegGetMulti(L"AbDragAllow");
    g_ab478Set.dragDeny = RegGetMulti(L"AbDragDeny");
}
static void Ab478SaveSettings() {
    RegSetDword(L"AbMdns", g_ab478Set.mdns ? 1 : 0);
    RegSetMulti(L"AbDragAllow", g_ab478Set.dragAllow);
    RegSetMulti(L"AbDragDeny", g_ab478Set.dragDeny);
}
static std::vector<std::string> Ab478WideListToUtf8(const std::vector<std::wstring>& in) {
    std::vector<std::string> out;
    for (auto& w : in) out.push_back(StToUtf8(w));
    return out;
}
static std::wstring Ab478Hostname() {
    wchar_t buf[256] = {};
    DWORD n = 256;
    if (GetComputerNameExW(ComputerNameDnsHostname, buf, &n) && buf[0]) return buf;
    n = 256;
    if (GetComputerNameW(buf, &n) && buf[0]) return buf;
    return L"";
}
static std::string Ab478RandomBytes(int n) {
    std::string hex = AbRandomHex(n);        // RtlGenRandom-backed (4.76)
    std::string out;
    Ab478HexDecode(hex, out);
    return out;
}

// ---- PWA icons (embedded; generated from assets/StarDesktop-512.png) --------
// icon-192.png (3148 bytes, resized+quantized from assets/StarDesktop-512.png)
static const char kAb478Icon192B64[] =
    "iVBORw0KGgoAAAANSUhEUgAAAMAAAADACAMAAABlApw1AAADAFBMVEUaGRosLC/+iwAAAABdXWXm5ub+kgAiIB0OFiBEREphYWk7"
    "O0HZfARqSSKRWA6qYwo+Pj5/f39DQ0tAQEcKCxA0NDlSUllVVVVRNRJCNyrn4NcgHh1BQUjy8vJCQko7O0M+PkWwsLFwRxI9PkdA"
    "QEg4OEMAAH8bJDQ+PkUsLDRBQUc6Oj42PU1BLhVmUT1ycnPhfgNYRTJ8UReYmJirrbHdgQPIyMnd3Nvl3dQAAD8AAFUAAP8fHz8u"
    "LkU/PwBgPxV/fwCTYyaiXgnzmSj///8AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA"
    "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA"
    "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA"
    "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA"
    "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA"
    "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA"
    "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA"
    "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAABZzPOBAAABAHRSTlP+/v4A"
    "///+/v79//7+///+BQKrfv/+/wP/////i//QL1P//3NTFgL/hg0sJ6v///////////////8EAwEICwT/Av///wEAAAAAAAAAAAAA"
    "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";
// icon-512.png (6634 bytes, resized+quantized from assets/StarDesktop-512.png)
static const char kAb478Icon512B64[] =
    "iVBORw0KGgoAAAANSUhEUgAAAgAAAAIACAMAAADDpiTIAAADAFBMVEUaGhr+iwAsLC8AAABdXWXm5uZCQkk+PkX+lACPVhEnIhwz"
    "MjQDChRiYmobJDMQFyA0NDQ2Nkg+PkUhHBja2trm4NpVVVU9PUVXORT19fY+PkW7awh8fH09PUXGcghRUVdAQEhGRk1BQUg8PEUA"
    "AFU+PkWDTgzBbgcnJ09AQEdnQRIqKjVCQkpnRyN/f3+pqaqdZCMzM2aDg4Szs7NVVQBiPhVJLxFAQEa+cAleQyWlaCJAP0R/f4Ca"
    "YheAfn36pUH7yoLhxqYAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA"
    "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA"
    "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA"
    "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA"
    "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA"
    "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA"
    "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA"
    "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAACC6e7HAAABAHRSTlP///8A"
    "///++v//////////BQ5+////A0n//7X//4X//7YOfj0DwP//Bkb/CYT/Av//Bf//A///wv////r///////8AAAAAAAAAAAAAAAAA"
    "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";
static const std::string& Ab478IconPng(int size) {
    static std::string icon192, icon512;
    std::string& slot = size == 192 ? icon192 : icon512;
    if (slot.empty()) Ab478B64Decode(size == 192 ? kAb478Icon192B64 : kAb478Icon512B64, slot);
    return slot;
}

// ---- Web Push: VAPID keys + subscriptions + sender ---------------------------
// VAPID private key and subscriptions live in the same per-user registry
// store as the room PIN (HKCU\Software\StarDesktop). In service mode they
// are read/written under the HKLM service snapshot key instead (see service
// section), because LocalSystem has no access to the user's HKCU.
static const wchar_t* AB478_SVC_REGKEY = L"Software\\StarDesktop\\AirBridgeService";
static std::wstring Ab478SvcRegGetStr(const wchar_t* name) {
    HKEY k; std::wstring out;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, AB478_SVC_REGKEY, 0, KEY_READ, &k) == ERROR_SUCCESS) {
        DWORD t = 0, sz = 0;
        if (RegQueryValueExW(k, name, nullptr, &t, nullptr, &sz) == ERROR_SUCCESS &&
            t == REG_SZ && sz >= 2) {
            std::vector<wchar_t> buf(sz / 2 + 2, 0);
            if (RegQueryValueExW(k, name, nullptr, &t, (LPBYTE)buf.data(), &sz) == ERROR_SUCCESS)
                out = buf.data();
        }
        RegCloseKey(k);
    }
    return out;
}
static bool Ab478SvcRegSetStr(const wchar_t* name, const std::wstring& v) {
    HKEY k;
    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, AB478_SVC_REGKEY, 0, nullptr, 0,
                        KEY_WRITE, nullptr, &k, nullptr) != ERROR_SUCCESS) return false;
    LONG r = RegSetValueExW(k, name, 0, REG_SZ, (const BYTE*)v.c_str(),
                            (DWORD)((v.size() + 1) * sizeof(wchar_t)));
    RegCloseKey(k);
    return r == ERROR_SUCCESS;
}
static std::vector<std::wstring> Ab478SvcRegGetMulti(const wchar_t* name) {
    std::vector<std::wstring> out; HKEY k;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, AB478_SVC_REGKEY, 0, KEY_READ, &k) != ERROR_SUCCESS)
        return out;
    DWORD t = 0, sz = 0;
    if (RegQueryValueExW(k, name, nullptr, &t, nullptr, &sz) == ERROR_SUCCESS &&
        t == REG_MULTI_SZ && sz >= 2) {
        std::vector<wchar_t> buf(sz / 2 + 2, 0);
        if (RegQueryValueExW(k, name, nullptr, &t, (LPBYTE)buf.data(), &sz) == ERROR_SUCCESS) {
            const wchar_t* p = buf.data();
            while (*p) { out.push_back(p); p += wcslen(p) + 1; }
        }
    }
    RegCloseKey(k);
    return out;
}
static bool Ab478SvcRegSetMulti(const wchar_t* name, const std::vector<std::wstring>& v) {
    std::vector<wchar_t> buf;
    for (auto& s : v) { buf.insert(buf.end(), s.begin(), s.end()); buf.push_back(L'\0'); }
    buf.push_back(L'\0');
    if (buf.size() < 2) buf.push_back(L'\0');
    HKEY k;
    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, AB478_SVC_REGKEY, 0, nullptr, 0,
                        KEY_WRITE, nullptr, &k, nullptr) != ERROR_SUCCESS) return false;
    LONG r = RegSetValueExW(k, name, 0, REG_MULTI_SZ, (const BYTE*)buf.data(),
                            (DWORD)(buf.size() * sizeof(wchar_t)));
    RegCloseKey(k);
    return r == ERROR_SUCCESS;
}
static CRITICAL_SECTION g_ab478PushCs; static bool g_ab478PushCsInit = false;
static std::vector<Ab478PushSub> g_ab478Subs;
static bool g_ab478SubsLoaded = false;
static std::string g_ab478VapidPriv;         // 32 raw bytes, empty until ensured
static void Ab478PushEnsureCs() {
    if (!g_ab478PushCsInit) { InitializeCriticalSection(&g_ab478PushCs); g_ab478PushCsInit = true; }
}
static void Ab478SubsLoadLocked() {
    if (g_ab478SubsLoaded) return;
    g_ab478SubsLoaded = true;
    std::vector<std::wstring> lines = Ab478ServiceMode()
        ? Ab478SvcRegGetMulti(L"AbPushSubs") : RegGetMulti(L"AbPushSubs");
    for (auto& lineW : lines) {
        std::string line = StToUtf8(lineW);
        // devId \t endpoint \t p256dh \t auth
        std::vector<std::string> parts;
        size_t pos = 0;
        while (pos <= line.size()) {
            size_t tab = line.find('\t', pos);
            parts.push_back(line.substr(pos, tab == std::string::npos ? std::string::npos : tab - pos));
            if (tab == std::string::npos) break;
            pos = tab + 1;
        }
        if (parts.size() != 4) continue;
        Ab478PushSub sub;
        sub.devId = parts[0]; sub.endpoint = parts[1];
        sub.p256dhB64 = parts[2]; sub.authB64 = parts[3];
        std::string pub, auth;
        if (Ab478PushAud(sub.endpoint).empty()) continue;
        if (!Ab478B64Decode(sub.p256dhB64, pub) || pub.size() != 65) continue;
        if (!Ab478B64Decode(sub.authB64, auth) || auth.size() != 16) continue;
        g_ab478Subs.push_back(sub);
        if (g_ab478Subs.size() >= 64) break;
    }
}
static void Ab478SubsSaveLocked() {
    std::vector<std::wstring> lines;
    for (auto& s : g_ab478Subs)
        lines.push_back(StFromUtf8(s.devId + "\t" + s.endpoint + "\t" + s.p256dhB64 + "\t" + s.authB64));
    if (Ab478ServiceMode()) Ab478SvcRegSetMulti(L"AbPushSubs", lines);
    else RegSetMulti(L"AbPushSubs", lines);
}
// Ensure the VAPID keypair exists (generated once, then persisted).
// Returns the raw 65-byte public key, empty on failure.
static std::string Ab478EnsureVapid() {
    Ab478PushEnsureCs();
    EnterCriticalSection(&g_ab478PushCs);
    if (g_ab478VapidPriv.empty()) {
        std::wstring hex = Ab478ServiceMode() ? Ab478SvcRegGetStr(L"AbVapidPriv")
                                              : RegGetStr(L"AbVapidPriv");
        std::string priv;
        if (Ab478HexDecode(StToUtf8(hex), priv) && priv.size() == 32 &&
            !Ab478PubFromPriv(priv).empty()) {
            g_ab478VapidPriv = priv;
        } else {
            for (int attempt = 0; attempt < 64 && g_ab478VapidPriv.empty(); ++attempt) {
                std::string cand = Ab478RandomBytes(32);
                if (cand.size() == 32 && !Ab478PubFromPriv(cand).empty()) {
                    g_ab478VapidPriv = cand;
                    std::wstring hexW = StFromUtf8(Ab478HexEncode(cand));
                    if (Ab478ServiceMode()) Ab478SvcRegSetStr(L"AbVapidPriv", hexW);
                    else RegSetStr(L"AbVapidPriv", hexW);
                }
            }
        }
    }
    std::string pub = g_ab478VapidPriv.empty() ? "" : Ab478PubFromPriv(g_ab478VapidPriv);
    LeaveCriticalSection(&g_ab478PushCs);
    return pub;
}
static int Ab478PushSubCount() {
    Ab478PushEnsureCs();
    EnterCriticalSection(&g_ab478PushCs);
    Ab478SubsLoadLocked();
    int n = (int)g_ab478Subs.size();
    LeaveCriticalSection(&g_ab478PushCs);
    return n;
}
struct Ab478PushJob {
    Ab478PushSub sub;
    std::string payload;                     // JSON
    bool find = false;
};
// One HTTPS POST to the push service (WinINet). Prunes the subscription on
// 404/410 (gone). Runs on its own thread; never blocks the room server.
static DWORD WINAPI Ab478PushSendThread(LPVOID lp) {
    Ab478PushJob* job = (Ab478PushJob*)lp;
    std::string uaPub, auth;
    Ab478B64Decode(job->sub.p256dhB64, uaPub);
    Ab478B64Decode(job->sub.authB64, auth);
    std::string vapidPub = Ab478EnsureVapid();
    std::string priv;
    {
        Ab478PushEnsureCs();
        EnterCriticalSection(&g_ab478PushCs);
        priv = g_ab478VapidPriv;
        LeaveCriticalSection(&g_ab478PushCs);
    }
    std::string aud = Ab478PushAud(job->sub.endpoint);
    std::string jwt = (priv.empty() || aud.empty()) ? ""
        : Ab478VapidJwt(priv, aud, (long long)time(nullptr) + 12 * 3600,
                        "mailto:airbridge@localhost");
    std::string body = Ab478WebPushEncrypt(uaPub, auth, job->payload,
                                           Ab478RandomBytes(32), Ab478RandomBytes(16));
    if (jwt.empty() || body.empty() || vapidPub.empty()) { delete job; return 0; }
    std::wstring urlW = StFromUtf8(job->sub.endpoint);
    wchar_t host[512] = {}, path[4096] = {};
    URL_COMPONENTSW comp = {};
    comp.dwStructSize = sizeof(comp);
    comp.lpszHostName = host; comp.dwHostNameLength = 512;
    comp.lpszUrlPath = path; comp.dwUrlPathLength = 4096;
    DWORD status = 0;
    HINTERNET inet = InternetOpenW(L"StarDesktop AirBridge", INTERNET_OPEN_TYPE_PRECONFIG,
                                   nullptr, nullptr, 0);
    if (inet && InternetCrackUrlW(urlW.c_str(), 0, 0, &comp) &&
        comp.nScheme == INTERNET_SCHEME_HTTPS) {
        DWORD timeout = 10000;
        InternetSetOptionW(inet, INTERNET_OPTION_CONNECT_TIMEOUT, &timeout, sizeof(timeout));
        InternetSetOptionW(inet, INTERNET_OPTION_SEND_TIMEOUT, &timeout, sizeof(timeout));
        InternetSetOptionW(inet, INTERNET_OPTION_RECEIVE_TIMEOUT, &timeout, sizeof(timeout));
        HINTERNET conn = InternetConnectW(inet, host,
            comp.nPort ? comp.nPort : INTERNET_DEFAULT_HTTPS_PORT,
            nullptr, nullptr, INTERNET_SERVICE_HTTP, 0, 0);
        if (conn) {
            const wchar_t* accept[] = { L"*/*", nullptr };
            HINTERNET req = HttpOpenRequestW(conn, L"POST", path[0] ? path : L"/",
                nullptr, nullptr, accept,
                INTERNET_FLAG_SECURE | INTERNET_FLAG_NO_CACHE_WRITE | INTERNET_FLAG_RELOAD, 0);
            if (req) {
                std::wstring headers =
                    L"Authorization: vapid t=" + StFromUtf8(jwt) +
                    L", k=" + StFromUtf8(Ab478B64UrlEncode(vapidPub)) + L"\r\n"
                    L"Content-Encoding: aes128gcm\r\n"
                    L"Content-Type: application/octet-stream\r\n"
                    L"TTL: " + std::wstring(job->find ? L"120" : L"3600") + L"\r\n"
                    L"Urgency: " + std::wstring(job->find ? L"high" : L"normal") + L"\r\n";
                if (HttpSendRequestW(req, headers.c_str(), (DWORD)headers.size(),
                                     (LPVOID)body.data(), (DWORD)body.size())) {
                    DWORD sz = sizeof(status);
                    HttpQueryInfoW(req, HTTP_QUERY_STATUS_CODE | HTTP_QUERY_FLAG_NUMBER,
                                   &status, &sz, nullptr);
                }
                InternetCloseHandle(req);
            }
            InternetCloseHandle(conn);
        }
    }
    if (inet) InternetCloseHandle(inet);
    if (status == 404 || status == 410) {    // subscription gone: prune
        Ab478PushEnsureCs();
        EnterCriticalSection(&g_ab478PushCs);
        Ab478SubsLoadLocked();
        g_ab478Subs.erase(std::remove_if(g_ab478Subs.begin(), g_ab478Subs.end(),
            [&](const Ab478PushSub& s) { return s.endpoint == job->sub.endpoint; }),
            g_ab478Subs.end());
        Ab478SubsSaveLocked();
        LeaveCriticalSection(&g_ab478PushCs);
    }
    delete job;
    return 0;
}
// Queue a Web Push to every subscription of one device ("host" for the host
// browser). Returns how many sends were queued (0 = no subscription).
static int Ab478PushToDevice(const std::string& devId, const std::string& title,
                             const std::string& body, bool find) {
    Ab478PushEnsureCs();
    std::vector<Ab478PushSub> targets;
    EnterCriticalSection(&g_ab478PushCs);
    Ab478SubsLoadLocked();
    for (auto& s : g_ab478Subs)
        if (s.devId == devId && targets.size() < 8) targets.push_back(s);
    LeaveCriticalSection(&g_ab478PushCs);
    std::string payload = "{\"title\":\"" + Ab478JsonEsc(title) + "\",\"body\":\"" +
                          Ab478JsonEsc(body) + "\",\"tag\":\"" +
                          (find ? "findphone" : "airbridge") + "\",\"find\":" +
                          (find ? "true" : "false") + "}";
    int queued = 0;
    for (auto& sub : targets) {
        Ab478PushJob* job = new Ab478PushJob{ sub, payload, find };
        HANDLE th = CreateThread(nullptr, 0, Ab478PushSendThread, job, 0, nullptr);
        if (th) { CloseHandle(th); queued++; }
        else delete job;
    }
    return queued;
}

// ---- HTTPS SAN cert helpers (used by Ab477EnsureCert + /cert routes) --------
// Encoded CERT_ALT_NAME_INFO extension value for the current LAN IP +
// hostname. Empty on encode failure (caller falls back to no extension).
static std::string Ab478BuildSanExtension() {
    std::vector<Ab478San> sans = Ab478SanList(StToUtf8(DropGetLanIp()), StToUtf8(Ab478Hostname()));
    std::vector<CERT_ALT_NAME_ENTRY> entries(sans.size());
    std::vector<std::wstring> dnsNames(sans.size());
    std::vector<std::string> ipBytes(sans.size());
    for (size_t i = 0; i < sans.size(); ++i) {
        if (sans[i].isIp) {
            unsigned char ip4[4] = {};
            Ab478IsIpv4(sans[i].value, ip4);
            ipBytes[i].assign((const char*)ip4, 4);
            entries[i].dwAltNameChoice = CERT_ALT_NAME_IP_ADDRESS;
            entries[i].IPAddress.cbData = 4;
            entries[i].IPAddress.pbData = (BYTE*)ipBytes[i].data();
        } else {
            dnsNames[i] = StFromUtf8(sans[i].value);
            entries[i].dwAltNameChoice = CERT_ALT_NAME_DNS_NAME;
            entries[i].pwszDNSName = (LPWSTR)dnsNames[i].c_str();
        }
    }
    CERT_ALT_NAME_INFO info = {};
    info.cAltEntry = (DWORD)entries.size();
    info.rgAltEntry = entries.data();
    BYTE* encoded = nullptr;
    DWORD cb = 0;
    if (!CryptEncodeObjectEx(X509_ASN_ENCODING, X509_ALTERNATE_NAME, &info,
                             CRYPT_ENCODE_ALLOC_FLAG, nullptr, &encoded, &cb) || !encoded)
        return "";
    std::string out((const char*)encoded, cb);
    LocalFree(encoded);
    return out;
}
static std::wstring Ab478CertSansText() {
    std::vector<Ab478San> sans = Ab478SanList(StToUtf8(DropGetLanIp()), StToUtf8(Ab478Hostname()));
    std::wstring out;
    for (auto& s : sans) {
        if (!out.empty()) out += L", ";
        out += StFromUtf8(s.value);
    }
    return out;
}
// Does this cert carry a SAN extension covering the current LAN IP and
// airbridge.local? (Old 4.77 certs have no SANs and get replaced.)
static bool Ab478CertHasSans(const void* certCtx) {
    PCCERT_CONTEXT cert = (PCCERT_CONTEXT)certCtx;
    if (!cert || !cert->pCertInfo) return false;
    PCERT_EXTENSION ext = CertFindExtension(szOID_SUBJECT_ALT_NAME2,
                                            cert->pCertInfo->cExtension,
                                            cert->pCertInfo->rgExtension);
    if (!ext) return false;
    CERT_ALT_NAME_INFO* info = nullptr;
    DWORD cb = 0;
    if (!CryptDecodeObjectEx(X509_ASN_ENCODING, X509_ALTERNATE_NAME,
                             ext->Value.pbData, ext->Value.cbData,
                             CRYPT_DECODE_ALLOC_FLAG, nullptr, &info, &cb) || !info)
        return false;
    std::string lanIp = StToUtf8(DropGetLanIp());
    unsigned char wantIp[4] = {};
    bool wantIpOk = Ab478IsIpv4(lanIp, wantIp);
    bool hasIp = !wantIpOk, hasLocal = false;
    for (DWORD i = 0; i < info->cAltEntry; ++i) {
        CERT_ALT_NAME_ENTRY& e = info->rgAltEntry[i];
        if (e.dwAltNameChoice == CERT_ALT_NAME_IP_ADDRESS &&
            e.IPAddress.cbData == 4 && memcmp(e.IPAddress.pbData, wantIp, 4) == 0)
            hasIp = true;
        if (e.dwAltNameChoice == CERT_ALT_NAME_DNS_NAME && e.pwszDNSName &&
            _wcsicmp(e.pwszDNSName, L"airbridge.local") == 0)
            hasLocal = true;
    }
    LocalFree(info);
    return hasIp && hasLocal;
}
// DER bytes of the current HTTPS cert (ensures it exists). Empty on failure.
static std::string Ab478CertDer() {
    if (!Ab477EnsureCert() || !g_ab477Cert) return "";
    return std::string((const char*)g_ab477Cert->pbCertEncoded,
                       g_ab477Cert->cbCertEncoded);
}
static std::wstring Ab478CertFingerprintText() {
    if (g_ab477Fingerprint.empty()) Ab477EnsureCert();
    return g_ab477Fingerprint;
}

// ---- mDNS responder (opt-in; UDP 5353 multicast) -----------------------------
// Answers A for airbridge.local and DNS-SD PTR/SRV/TXT for _http._tcp so
// phones/computers can reach http://airbridge.local:8974 without the IP.
// Partial: the Windows DNS Client service also uses 5353; SO_REUSEADDR +
// multicast join usually coexists, but some networks/firewalls block it.
static volatile LONG g_ab478MdnsThreadRunning = 0;
static std::wstring g_ab478MdnsErr;
static DWORD WINAPI Ab478MdnsThread(LPVOID) {
    WSADATA wd = {};
    if (WSAStartup(MAKEWORD(2, 2), &wd) != 0) {
        InterlockedExchange(&g_ab478MdnsThreadRunning, 0);
        return 0;
    }
    SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s == INVALID_SOCKET) {
        WSACleanup();
        InterlockedExchange(&g_ab478MdnsThreadRunning, 0);
        return 0;
    }
    int opt = 1;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, (const char*)&opt, sizeof(opt));
    sockaddr_in addr = {};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = INADDR_ANY;
    addr.sin_port = htons(5353);
    std::string lanIp = StToUtf8(DropGetLanIp());
    unsigned char ip4[4] = { 127, 0, 0, 1 };
    Ab478IsIpv4(lanIp, ip4);
    bool bound = bind(s, (sockaddr*)&addr, sizeof(addr)) != SOCKET_ERROR;
    if (bound) {
        ip_mreq mreq = {};
        mreq.imr_multiaddr.s_addr = inet_addr("224.0.0.251");
        mreq.imr_interface.s_addr = inet_addr(lanIp.c_str());
        setsockopt(s, IPPROTO_IP, IP_ADD_MEMBERSHIP, (const char*)&mreq, sizeof(mreq));
        in_addr iface = {};
        iface.s_addr = inet_addr(lanIp.c_str());
        setsockopt(s, IPPROTO_IP, IP_MULTICAST_IF, (const char*)&iface, sizeof(iface));
        unsigned char ttl = 255;
        setsockopt(s, IPPROTO_IP, IP_MULTICAST_TTL, (const char*)&ttl, sizeof(ttl));
        int loop = 1;
        setsockopt(s, IPPROTO_IP, IP_MULTICAST_LOOP, (const char*)&loop, sizeof(loop));
        g_ab478MdnsErr.clear();
    } else {
        g_ab478MdnsErr = L"could not bind UDP 5353 (Windows DNS Client may hold it)";
    }
    sockaddr_in group = {};
    group.sin_family = AF_INET;
    group.sin_addr.s_addr = inet_addr("224.0.0.251");
    group.sin_port = htons(5353);
    auto sendPkt = [&](const std::string& pkt, const sockaddr_in* to) {
        if (!pkt.empty())
            sendto(s, pkt.data(), (int)pkt.size(), 0,
                   (const sockaddr*)to, sizeof(*to));
    };
    if (bound) {
        EnterCriticalSection(&g_abCs);
        std::string room = StToUtf8(g_abSet.room);
        LeaveCriticalSection(&g_abCs);
        sendPkt(Ab478MdnsAnnounce(ip4, room, 8974, 120), &group);
    }
    std::vector<char> buf(4096);
    while (bound && AirBridgeRunning() && g_ab478Set.mdns) {
        fd_set rf; FD_ZERO(&rf); FD_SET(s, &rf);
        timeval tv = { 0, 500000 };
        if (select(0, &rf, nullptr, nullptr, &tv) <= 0) continue;
        sockaddr_in from = {};
        int flen = sizeof(from);
        int r = recvfrom(s, buf.data(), (int)buf.size(), 0, (sockaddr*)&from, &flen);
        if (r <= 0) continue;
        char fromIp[64] = {};
        inet_ntop(AF_INET, &from.sin_addr, fromIp, sizeof(fromIp));
        if (!AbIsPrivateIp(fromIp)) continue;                    // LAN only
        // Refresh LAN IP per query (DHCP changes) for the A record.
        lanIp = StToUtf8(DropGetLanIp());
        Ab478IsIpv4(lanIp, ip4);
        EnterCriticalSection(&g_abCs);
        std::string room = StToUtf8(g_abSet.room);
        LeaveCriticalSection(&g_abCs);
        std::string resp; bool unicast = false;
        if (!Ab478MdnsBuildResponse(std::string(buf.data(), (size_t)r), ip4, room,
                                    8974, 120, resp, unicast))
            continue;
        if (unicast || ntohs(from.sin_port) != 5353) sendPkt(resp, &from);
        else sendPkt(resp, &group);
    }
    if (bound) {                                                 // goodbye
        EnterCriticalSection(&g_abCs);
        std::string room = StToUtf8(g_abSet.room);
        LeaveCriticalSection(&g_abCs);
        sendPkt(Ab478MdnsAnnounce(ip4, room, 8974, 0), &group);
        ip_mreq mreq = {};
        mreq.imr_multiaddr.s_addr = inet_addr("224.0.0.251");
        mreq.imr_interface.s_addr = inet_addr(lanIp.c_str());
        setsockopt(s, IPPROTO_IP, IP_DROP_MEMBERSHIP, (const char*)&mreq, sizeof(mreq));
    }
    closesocket(s);
    WSACleanup();
    InterlockedExchange(&g_ab478MdnsThreadRunning, 0);
    return 0;
}
static void Ab478MdnsSync() {
    Ab478EnsureSettings();
    if (!g_ab478Set.mdns || !AirBridgeRunning()) return;  // also runs in service mode
    if (InterlockedCompareExchange(&g_ab478MdnsThreadRunning, 1, 0) != 0) return;
    HANDLE th = CreateThread(nullptr, 0, Ab478MdnsThread, nullptr, 0, nullptr);
    if (th) CloseHandle(th);
    else InterlockedExchange(&g_ab478MdnsThreadRunning, 0);
}

// ---- drag evidence v2 (gathered on the 4.77 drag thread) ---------------------
// Expands 4.77 evidence: any registered drag-image window class (not just
// SysDragImage), layered/transparent drag-image-like windows following the
// cursor, cursor-shape transition during the drag, source exe/class
// allow+deny lists, and file-surface vs generic-window distinction so the
// decision can demand stronger CF_HDROP-capable evidence.
struct Ab478DragScan {
    POINT cur = {};
    HWND flyWnd = nullptr;
    bool strongImage = false;        // known drag-image class
    bool layeredImage = false;       // layered+transparent+toolwindow at cursor
};
static BOOL CALLBACK Ab478DragEnumProc(HWND h, LPARAM lp) {
    Ab478DragScan* scan = (Ab478DragScan*)lp;
    if (!IsWindowVisible(h) || h == scan->flyWnd) return TRUE;
    wchar_t cls[128] = {};
    GetClassNameW(h, cls, 128);
    static const wchar_t* const kDragImageClasses[] = {
        L"SysDragImage",             // shell IDragSourceHelper (Explorer etc.)
        L"DragImage",                // some app frameworks
        L"QtDragImage",              // Qt (best effort)
    };
    for (auto* known : kDragImageClasses) {
        if (wcscmp(cls, known) == 0) { scan->strongImage = true; return FALSE; }
    }
    if (wcscmp(cls, L"tooltips_class32") == 0) return TRUE;
    LONG ex = GetWindowLongW(h, GWL_EXSTYLE);
    if ((ex & WS_EX_LAYERED) && (ex & WS_EX_TRANSPARENT) && (ex & WS_EX_TOOLWINDOW)) {
        RECT rc = {};
        if (GetWindowRect(h, &rc) &&
            rc.right - rc.left > 8 && rc.right - rc.left <= 640 &&
            rc.bottom - rc.top > 8 && rc.bottom - rc.top <= 640 &&
            scan->cur.x >= rc.left - 8 && scan->cur.x <= rc.right + 8 &&
            scan->cur.y >= rc.top - 8 && scan->cur.y <= rc.bottom + 8) {
            scan->layeredImage = true;
        }
    }
    return TRUE;
}
static int Ab478CursorKindOf(HCURSOR cur) {
    if (!cur) return AB477_CUR_ARROW;
    if (cur == LoadCursorW(nullptr, IDC_IBEAM)) return AB477_CUR_IBEAM;
    if (cur == LoadCursorW(nullptr, IDC_NO)) return AB477_CUR_NODROP;
    if (cur == LoadCursorW(nullptr, IDC_SIZEALL) ||
        cur == LoadCursorW(nullptr, IDC_SIZENWSE) ||
        cur == LoadCursorW(nullptr, IDC_SIZENESW) ||
        cur == LoadCursorW(nullptr, IDC_SIZEWE) ||
        cur == LoadCursorW(nullptr, IDC_SIZENS)) return AB477_CUR_SIZE;
    if (cur == LoadCursorW(nullptr, IDC_ARROW)) return AB477_CUR_ARROW;
    if (cur == LoadCursorW(nullptr, IDC_HAND)) return AB477_CUR_HAND;
    return AB477_CUR_OTHER;          // app-defined (OLE copy/move cursors land here)
}
// Fill evidence fields of `in` (button/moved/held already set by caller).
// firstCursor tracks the cursor handle first seen this drag (in/out).
static void Ab477DragGather(Ab477DragInputs& in, POINT down, POINT cur, HCURSOR& firstCursor) {
    Ab478EnsureSettings();
    Ab478DragScan scan;
    scan.cur = cur;
    scan.flyWnd = g_abFlyWnd;
    EnumWindows(Ab478DragEnumProc, (LPARAM)&scan);
    in.dragImage = scan.strongImage;
    in.layeredDragImage = scan.layeredImage;
    HWND src = WindowFromPoint(down);
    HWND root = src ? GetAncestor(src, GA_ROOT) : nullptr;
    wchar_t cls[128] = {}, rootCls[128] = {};
    if (src) GetClassNameW(src, cls, 128);
    if (root) GetClassNameW(root, rootCls, 128);
    // Strong file surfaces: controls that actually start CF_HDROP drags.
    static const wchar_t* const kFileSurface[] = {
        L"SysListView32", L"SysTreeView32", L"DirectUIHWND", L"SHELLDLL_DefView",
        L"Progman", L"WorkerW", L"StarDesktopDesktop"
    };
    // Generic containers: may contain file surfaces but also drag windows,
    // tabs and text; evidence from these alone must be stronger.
    static const wchar_t* const kGeneric[] = {
        L"CabinetWClass", L"ExploreWClass", L"#32770"
    };
    static const wchar_t* const kNever[] = {
        L"StarDesktopTaskbar", L"StarDesktopStartMenu", L"StarDesktopAirFlyout",
        L"Shell_TrayWnd", L"Shell_SecondaryTrayWnd"
    };
    bool never = Ab477ClassIs(rootCls, kNever, sizeof(kNever) / sizeof(kNever[0])) ||
                 (root && root == g_abFlyWnd);
    in.sourceDenied = never;
    in.sourceFileSurface = !never &&
        (Ab477ClassIs(cls, kFileSurface, sizeof(kFileSurface) / sizeof(kFileSurface[0])) ||
         Ab477ClassIs(rootCls, kFileSurface, sizeof(kFileSurface) / sizeof(kFileSurface[0])));
    in.sourceAllowlisted = in.sourceFileSurface || (!never &&
        (Ab477ClassIs(cls, kGeneric, sizeof(kGeneric) / sizeof(kGeneric[0])) ||
         Ab477ClassIs(rootCls, kGeneric, sizeof(kGeneric) / sizeof(kGeneric[0]))));
    // Source exe for user allow/deny lists.
    std::wstring exe;
    if (root) {
        DWORD pid = 0;
        GetWindowThreadProcessId(root, &pid);
        if (pid && pid != GetCurrentProcessId()) {
            HANDLE proc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
            if (proc) {
                wchar_t path[MAX_PATH * 2] = {};
                DWORD n = MAX_PATH * 2;
                if (QueryFullProcessImageNameW(proc, 0, path, &n)) exe = FileNameOf(path);
                CloseHandle(proc);
            }
        } else if (pid == GetCurrentProcessId()) {
            exe = L"StarDesktop.exe";
        }
    }
    std::string exe8 = StToUtf8(exe), cls8 = StToUtf8(cls), rootCls8 = StToUtf8(rootCls);
    if (Ab478DragAppMatch(Ab478WideListToUtf8(g_ab478Set.dragDeny), exe8, cls8, rootCls8))
        in.sourceDenied = true;
    in.sourceUserAllowed = !in.sourceDenied &&
        Ab478DragAppMatch(Ab478WideListToUtf8(g_ab478Set.dragAllow), exe8, cls8, rootCls8);
    if (root && !never) {
        DWORD_PTR hit = 0;
        if (SendMessageTimeoutW(root, WM_NCHITTEST, 0, MAKELPARAM(down.x, down.y),
                                SMTO_ABORTIFHUNG | SMTO_BLOCK, 20, &hit))
            in.onCaption = hit == HTCAPTION || hit == HTSYSMENU ||
                           hit == HTMINBUTTON || hit == HTMAXBUTTON || hit == HTCLOSE;
    }
    CURSORINFO ci = { sizeof(ci) };
    if (GetCursorInfo(&ci) && ci.hCursor) {
        if (!firstCursor) firstCursor = ci.hCursor;
        in.cursorKind = Ab478CursorKindOf(ci.hCursor);
        // Cursor changed shape mid-drag to a non-text/non-size cursor:
        // classic OLE feedback (no-drop / copy / move) transition.
        in.cursorTransition = ci.hCursor != firstCursor &&
                              in.cursorKind != AB477_CUR_IBEAM &&
                              in.cursorKind != AB477_CUR_SIZE;
    }
}

// ---- recursive delete without shell UI (service mode) ------------------------
static bool Ab478DeletePath(const std::wstring& path) {
    DWORD attr = GetFileAttributesW(path.c_str());
    if (attr == INVALID_FILE_ATTRIBUTES) return false;
    if (!(attr & FILE_ATTRIBUTE_DIRECTORY)) {
        SetFileAttributesW(path.c_str(), FILE_ATTRIBUTE_NORMAL);
        return DeleteFileW(path.c_str()) != 0;
    }
    WIN32_FIND_DATAW fd = {};
    HANDLE h = FindFirstFileW((path + L"\\*").c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            std::wstring name = fd.cFileName;
            if (name == L"." || name == L"..") continue;
            Ab478DeletePath(path + L"\\" + name);
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    return RemoveDirectoryW(path.c_str()) != 0;
}

// ---- extension bearer auth ----------------------------------------------------
// Authorization: Bearer <token from /api/ext-pair>. Same HMAC session format
// as the browser cookie, longer expiry; device must exist + be approved.
static bool Ab478ExtAuth(const std::string& head, const std::string& ip, std::string& devIdOut) {
    std::string auth = AbHeaderVal(head, "authorization");
    const std::string pre = "Bearer ";
    if (auth.compare(0, pre.size(), pre) != 0) return false;
    std::string token = auth.substr(pre.size());
    AbEnsureInit();
    std::string devId;
    if (!AbSessionVerify(g_abSecret, token, (long long)time(nullptr), devId)) return false;
    EnterCriticalSection(&g_abCs);
    auto it = g_abDevices.find(devId);
    bool ok = it != g_abDevices.end() && !it->second.kicked && it->second.approved;
    if (ok) { it->second.lastSeen = GetTickCount64(); it->second.ip = ip; }
    LeaveCriticalSection(&g_abCs);
    if (ok) devIdOut = devId;
    return ok;
}

// ---- 4.78 routes (called from AbConnThread before the 4.76 route chain) -----
// Returns true when handled. PWA shell + cert download are pre-join (no room
// data); push/ext endpoints enforce auth/PIN exactly like the 4.76 API.
static bool Ab478HandleRoute(SOCKET s, const std::string& method, const std::string& path,
                             const std::string& target, const std::string& head,
                             const std::string& ip, bool isHost, bool authed,
                             const std::string& devId,
                             const std::function<std::string(long long)>& readBody) {
    (void)target;
    if (method == "OPTIONS" && path.compare(0, 5, "/api/") == 0) {
        std::string origin = AbHeaderVal(head, "origin");
        if (origin.compare(0, 19, "chrome-extension://") != 0 &&
            origin.compare(0, 16, "moz-extension://") != 0)
            return false;
        std::string h = "HTTP/1.1 204 No Content\r\nContent-Length: 0\r\nConnection: close\r\n"
                        "Access-Control-Allow-Origin: " + origin + "\r\n"
                        "Access-Control-Allow-Methods: GET, POST, OPTIONS\r\n"
                        "Access-Control-Allow-Headers: Authorization, Content-Type\r\n"
                        "Access-Control-Max-Age: 600\r\n\r\n";
        AbSendAll(s, h.data(), h.size());
        return true;
    }
    if (method == "GET" && path == "/manifest.webmanifest") {
        AbEnsureInit();
        EnterCriticalSection(&g_abCs);
        std::string room = StToUtf8(g_abSet.room);
        LeaveCriticalSection(&g_abCs);
        AbRespond(s, 200, "application/manifest+json",
                  Ab478PwaManifest(room, Ab477HexColor(Ab477GetTheme().accent)),
                  "Cache-Control: no-cache\r\n");
        return true;
    }
    if (method == "GET" && path == "/sw.js") {
        AbRespond(s, 200, "application/javascript; charset=utf-8", Ab478ServiceWorkerJs(),
                  "Service-Worker-Allowed: /\r\nCache-Control: no-cache\r\n");
        return true;
    }
    if (method == "GET" && (path == "/icon-192.png" || path == "/icon-512.png")) {
        AbRespond(s, 200, "image/png", Ab478IconPng(path == "/icon-192.png" ? 192 : 512),
                  "Cache-Control: public, max-age=86400\r\n");
        return true;
    }
    if (method == "GET" && path == "/cert.cer") {
        Ab477EnsureSettings();
        if (!g_ab477Set.https && !isHost) {
            AbRespond(s, 409, "text/plain; charset=utf-8",
                      "HTTPS is off. Run :airbridge https on on the host first.\n");
            return true;
        }
        std::string der = Ab478CertDer();
        if (der.empty()) {
            AbRespond(s, 500, "text/plain; charset=utf-8",
                      "Certificate could not be created. See :airbridge status.\n");
            return true;
        }
        AbRespond(s, 200, "application/x-x509-ca-cert", der,
                  "Content-Disposition: attachment; filename=\"airbridge.cer\"\r\n");
        return true;
    }
    if (method == "GET" && path == "/cert") {
        Ab477EnsureSettings();
        std::wstring fp = (g_ab477Set.https || isHost) ? Ab478CertFingerprintText() : L"";
        std::string ip8 = StToUtf8(DropGetLanIp());
        auto esc = [](const std::string& v) {
            std::string o;
            for (char c : v) {
                if (c == '&') o += "&amp;";
                else if (c == '<') o += "&lt;";
                else if (c == '>') o += "&gt;";
                else if (c == '"') o += "&quot;";
                else o += c;
            }
            return o;
        };
        std::string html =
            "<!DOCTYPE html><html><head><meta charset=\"utf-8\">"
            "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
            "<title>AirBridge certificate</title><style>"
            "body{margin:0;background:#0d1117;color:#f0f6fc;font-family:-apple-system,Segoe UI,Roboto,sans-serif}"
            "main{max-width:720px;margin:0 auto;padding:20px}"
            ".card{background:#161b22;border:1px solid #30363d;border-radius:14px;padding:16px;margin-bottom:14px}"
            "a.btn{display:inline-block;background:#238636;color:#fff;padding:10px 16px;border-radius:10px;text-decoration:none}"
            "code{word-break:break-all;color:#58a6ff}.muted{color:#8b949e}</style></head><body><main>"
            "<h1>AirBridge HTTPS certificate</h1>"
            "<div class=\"card\"><p>The room's HTTPS address is "
            "<code>https://" + esc(ip8) + ":8976/</code> (also "
            "<code>https://airbridge.local:8976/</code> when mDNS is on). "
            "It uses a self-signed certificate, so your browser warns until you "
            "install the certificate below as a trusted root <b>or</b> accept the "
            "warning once per device.</p>"
            "<p>SHA-1 fingerprint (check it matches <code>:airbridge status</code> on the host):<br>"
            "<code>" + esc(fp.empty() ? std::string("(HTTPS is off — run :airbridge https on)") : StToUtf8(fp)) + "</code></p>"
            "<p class=\"muted\">Names covered (SANs): " + esc(StToUtf8(Ab478CertSansText())) + "</p>"
            "<p><a class=\"btn\" href=\"/cert.cer\">Download airbridge.cer</a></p></div>"
            "<div class=\"card\"><h2>Android</h2><ol>"
            "<li>Download <b>airbridge.cer</b> above.</li>"
            "<li>Settings → Security → Encryption &amp; credentials → Install a certificate → CA certificate.</li>"
            "<li>Pick the downloaded file and confirm. Chrome then trusts the HTTPS room "
            "(needed for Install app / push notifications).</li></ol>"
            "<p class=\"muted\">Some Android versions warn that a user CA is installed; that is expected "
            "for a self-signed LAN certificate. Remove it any time in the same settings screen.</p></div>"
            "<div class=\"card\"><h2>iPhone / iPad</h2><ol>"
            "<li>Open this page in Safari and download <b>airbridge.cer</b>; allow the profile.</li>"
            "<li>Settings → General → VPN &amp; Device Management → install the profile.</li>"
            "<li>Settings → General → About → Certificate Trust Settings → enable full trust for it.</li>"
            "<li>Open the HTTPS room, then Share → Add to Home Screen. Push notifications need "
            "iOS 16.4+ and only work from the Home Screen app; iOS has no vibration API, so "
            "find-my-phone rings with a notification instead.</li></ol></div>"
            "<div class=\"card\"><h2>Windows</h2><ol>"
            "<li>Download <b>airbridge.cer</b>, double-click it → Install Certificate.</li>"
            "<li>Current User → Place all certificates in: Trusted Root Certification Authorities.</li>"
            "<li>Restart the browser; the HTTPS room loads without a warning.</li></ol></div>"
            "<p class=\"muted\">Only install this if the fingerprint above matches the host. "
            "Anyone on your Wi-Fi could otherwise impersonate the room.</p>"
            "</main></body></html>";
        AbRespond(s, 200, "text/html; charset=utf-8", html);
        return true;
    }
    if (method == "GET" && path == "/api/push-key") {
        if (!authed) { AbJson(s, 401, "{\"error\":\"join required\"}"); return true; }
        std::string pub = Ab478EnsureVapid();
        if (pub.empty()) AbJson(s, 500, "{\"error\":\"vapid key unavailable\"}");
        else AbJson(s, 200, "{\"key\":\"" + Ab478B64UrlEncode(pub) + "\"}");
        return true;
    }
    if (method == "POST" && path == "/api/push-subscribe") {
        if (!authed) { AbJson(s, 401, "{\"error\":\"join required\"}"); return true; }
        std::string body = readBody(65536);
        Ab478PushSub sub;
        sub.devId = devId.empty() ? "host" : devId;
        if (!Ab478ParsePushSub(body, sub)) {
            AbJson(s, 400, "{\"error\":\"bad push subscription (https endpoint + keys required)\"}");
            return true;
        }
        sub.devId = devId.empty() ? "host" : devId;
        Ab478PushEnsureCs();
        EnterCriticalSection(&g_ab478PushCs);
        Ab478SubsLoadLocked();
        g_ab478Subs.erase(std::remove_if(g_ab478Subs.begin(), g_ab478Subs.end(),
            [&](const Ab478PushSub& e) { return e.endpoint == sub.endpoint; }),
            g_ab478Subs.end());
        if (g_ab478Subs.size() >= 64) g_ab478Subs.erase(g_ab478Subs.begin());
        g_ab478Subs.push_back(sub);
        Ab478SubsSaveLocked();
        LeaveCriticalSection(&g_ab478PushCs);
        AbJson(s, 200, "{\"ok\":true}");
        return true;
    }
    if (method == "POST" && path == "/api/push-unsubscribe") {
        if (!authed) { AbJson(s, 401, "{\"error\":\"join required\"}"); return true; }
        std::string body = readBody(65536);
        std::string endpoint = AbJsonGetStr(body, "endpoint");
        std::string me = devId.empty() ? "host" : devId;
        Ab478PushEnsureCs();
        EnterCriticalSection(&g_ab478PushCs);
        Ab478SubsLoadLocked();
        g_ab478Subs.erase(std::remove_if(g_ab478Subs.begin(), g_ab478Subs.end(),
            [&](const Ab478PushSub& e) { return e.endpoint == endpoint && e.devId == me; }),
            g_ab478Subs.end());
        Ab478SubsSaveLocked();
        LeaveCriticalSection(&g_ab478PushCs);
        AbJson(s, 200, "{\"ok\":true}");
        return true;
    }
    if (method == "POST" && path == "/api/ext-pair") {
        // Chrome extension pairing: room PIN (same lockout as /api/join)
        // exchanged for a 30-day bearer token. LAN-only like everything else
        // (enforced at accept time in AbServerThread/Ab477HttpsThread).
        std::string body = readBody(65536);
        std::string pin = AbJsonGetStr(body, "pin");
        std::string name = AbJsonGetStr(body, "name");
        if (name.empty()) name = "Chrome extension";
        if (name.size() > 48) name.resize(48);
        AbEnsureInit();
        EnterCriticalSection(&g_abCs);
        bool pinOk = g_abSet.pin.empty() || AbConstTimeEq(pin, StToUtf8(g_abSet.pin));
        int verdict = AbPinAttempt(g_abPinRates[ip], pinOk, GetTickCount64());
        if (verdict < 0) {
            LeaveCriticalSection(&g_abCs);
            AbJson(s, 429, "{\"error\":\"Too many PIN attempts — wait and retry\"}");
            return true;
        }
        if (verdict == 0) {
            LeaveCriticalSection(&g_abCs);
            AbJson(s, 401, "{\"error\":\"Wrong PIN\"}");
            return true;
        }
        std::string id = AbRandomHex(8);
        bool approved = !g_abSet.whitelist || isHost;
        AbAdmit admit = AbRoomAdmit(g_abSet.capacity, AbOnlineCountLocked(),
                                    g_abSet.whitelist, approved, false, false);
        if (admit == AB_ADMIT_FULL) {
            LeaveCriticalSection(&g_abCs);
            AbJson(s, 403, "{\"error\":\"Room is full\"}");
            return true;
        }
        AbDevice d; d.id = id; d.name = name; d.ip = ip;
        d.approved = approved; d.lastSeen = GetTickCount64();
        g_abDevices[id] = d;
        long long exp = (long long)time(nullptr) + 30LL * 24 * 3600;
        std::string token = AbSessionMake(g_abSecret, id, exp);
        std::string room = StToUtf8(g_abSet.room);
        LeaveCriticalSection(&g_abCs);
        Ab477PresenceChanged();
        std::string j = "{\"ok\":true,\"token\":\"" + token + "\",\"id\":\"" + id +
                        "\",\"room\":\"" + JsonEsc(room) + "\",\"approved\":" +
                        (approved ? "true" : "false") + "}";
        if (admit == AB_ADMIT_PENDING)
            AbJson(s, 403, "{\"error\":\"Waiting for host approval\",\"token\":\"" + token +
                           "\",\"room\":\"" + JsonEsc(room) + "\"}");
        else AbJson(s, 200, j);
        return true;
    }
    if (method == "POST" && path == "/api/ext-send") {
        if (!authed) { AbJson(s, 401, "{\"error\":\"pairing required\"}"); return true; }
        std::string body = readBody(1 << 20);
        std::string kind = AbJsonGetStr(body, "kind");
        std::string title = AbJsonGetStr(body, "title");
        std::string url = AbJsonGetStr(body, "url");
        std::string text = AbJsonGetStr(body, "text");
        if (!Ab478ExtKindValid(kind)) {
            AbJson(s, 400, "{\"error\":\"kind must be page|link|selection|image|clipboard|text\"}");
            return true;
        }
        if ((kind == "page" || kind == "link" || kind == "image") && !Ab478ExtUrlValid(url)) {
            AbJson(s, 400, "{\"error\":\"http(s) url required\"}");
            return true;
        }
        if (title.size() > 512) title.resize(512);
        if (text.size() > 262144) text.resize(262144);
        AbEnsureInit();
        std::string from = "Host";
        bool chatOn, uploadsOn, clipOn;
        EnterCriticalSection(&g_abCs);
        auto dit = g_abDevices.find(devId);
        if (dit != g_abDevices.end()) from = dit->second.name;
        chatOn = g_abSet.chat; uploadsOn = g_abSet.uploads; clipOn = g_abSet.clipSync;
        LeaveCriticalSection(&g_abCs);
        bool didChat = false, didFile = false, didClip = false;
        std::string fileName;
        if (kind == "clipboard" || kind == "text") {
            if (text.empty()) { AbJson(s, 400, "{\"error\":\"text required\"}"); return true; }
            std::string hash = AbHex(AbSha256Raw(text));
            long long seq = 0;
            EnterCriticalSection(&g_abCs);
            if (AbClipPeerShouldApply(g_abClipState, hash)) {
                g_abClipState.lastAppliedHash = hash;
                g_abClipText = text; g_abClipFrom = from; seq = ++g_abClipSeq;
            }
            LeaveCriticalSection(&g_abCs);
            didClip = true;
            if (seq) {
                if (clipOn && !isHost) AbSetHostClipboard(StFromUtf8(text));
                bool trunc = text.size() > 65536;
                Ab477Broadcast("{\"type\":\"clip\",\"seq\":" + std::to_string(seq) +
                               ",\"from\":\"" + JsonEsc(from) + "\",\"truncated\":" +
                               (trunc ? "true" : "false") + ",\"text\":\"" +
                               JsonEsc(trunc ? text.substr(0, 65536) : text) + "\"}");
            }
        } else {
            std::string msg;
            if (kind == "selection") {
                msg = text;
                if (!url.empty() && Ab478ExtUrlValid(url)) msg += "\n— " + url;
            } else {
                msg = title.empty() ? url : title + "\n" + url;
                if (!text.empty()) msg += "\n" + text;
            }
            if (chatOn || isHost) {
                EnterCriticalSection(&g_abCs);
                AbChatMsg m; m.seq = ++g_abChatSeq; m.from = devId; m.text = msg;
                g_abChat.push_back(m);
                if (g_abChat.size() > 200)
                    g_abChat.erase(g_abChat.begin(), g_abChat.begin() + (g_abChat.size() - 200));
                long long seq = m.seq;
                LeaveCriticalSection(&g_abCs);
                Ab477Broadcast("{\"type\":\"chat\",\"seq\":" + std::to_string(seq) +
                               ",\"from\":\"" + JsonEsc(from) + "\",\"to\":\"\",\"ping\":false,"
                               "\"text\":\"" + JsonEsc(msg) + "\"}");
                didChat = true;
            }
            if (uploadsOn || isHost) {
                std::wstring leaf = SanitizeFileLeaf(StFromUtf8(
                    title.empty() ? (kind + " from " + from) : title));
                if (leaf.size() > 80) leaf.resize(80);
                std::wstring ext = kind == "selection" ? L".txt" : L".url";
                std::wstring dst = AbUniquePath(AbVaultDir() + L"\\" + leaf + ext);
                std::string content = kind == "selection"
                    ? msg + "\n"
                    : "[InternetShortcut]\r\nURL=" + url + "\r\n";
                HANDLE f = CreateFileW(dst.c_str(), GENERIC_WRITE, 0, nullptr,
                                       CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
                if (f != INVALID_HANDLE_VALUE) {
                    DWORD w = 0;
                    WriteFile(f, content.data(), (DWORD)content.size(), &w, nullptr);
                    CloseHandle(f);
                    didFile = true;
                    fileName = StToUtf8(FileNameOf(dst));
                    Ab477OnTransferComplete(FileNameOf(dst), devId, false);
                }
            }
            if (!didChat && !didFile) {
                AbJson(s, 403, "{\"error\":\"chat and uploads are off\"}");
                return true;
            }
        }
        AbJson(s, 200, "{\"ok\":true,\"chat\":" + std::string(didChat ? "true" : "false") +
                       ",\"clipboard\":" + std::string(didClip ? "true" : "false") +
                       ",\"file\":\"" + JsonEsc(fileName) + "\"}");
        return true;
    }
    return false;
}

// ---- Windows service host mode (--airbridge-service) -------------------------
// Explicit opt-in only: :airbridge service install (admin). The service runs
// as LocalSystem, which cannot see the user's HKCU settings or Downloads
// folder, so install snapshots the current room settings + vault path +
// VAPID/push data into HKLM\Software\StarDesktop\AirBridgeService and the
// service overlays that snapshot at start. Re-run install to refresh it.
// Headless safety: service mode skips drag hook, hot-edge, flyout, LocalSend
// discovery, host clipboard sync and all TipShow toasts (AbTip guard);
// delete uses direct file deletion instead of the shell recycle bin.
static void Ab478ServiceLog(const std::wstring& line) {
    wchar_t pd[MAX_PATH] = {};
    if (!GetEnvironmentVariableW(L"ProgramData", pd, MAX_PATH)) return;
    std::wstring dir = std::wstring(pd) + L"\\StarDesktop";
    CreateDirectoryW(dir.c_str(), nullptr);
    std::wstring path = dir + L"\\airbridge-service.log";
    HANDLE f = CreateFileW(path.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ, nullptr,
                           OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return;
    SYSTEMTIME st; GetLocalTime(&st);
    char stamp[64];
    snprintf(stamp, sizeof(stamp), "%04d-%02d-%02d %02d:%02d:%02d ",
             st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
    std::string out = std::string(stamp) + StToUtf8(line) + "\r\n";
    DWORD w = 0;
    WriteFile(f, out.data(), (DWORD)out.size(), &w, nullptr);
    CloseHandle(f);
}
static bool Ab478ServiceSnapshotWrite(std::wstring& err) {
    AbEnsureInit();
    Ab477EnsureSettings();
    Ab478EnsureSettings();
    HKEY k;
    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, AB478_SVC_REGKEY, 0, nullptr, 0,
                        KEY_WRITE, nullptr, &k, nullptr) != ERROR_SUCCESS) {
        err = L"cannot write HKLM service settings (run StarDesktop elevated once)";
        return false;
    }
    auto setStr = [&](const wchar_t* n, const std::wstring& v) {
        RegSetValueExW(k, n, 0, REG_SZ, (const BYTE*)v.c_str(),
                       (DWORD)((v.size() + 1) * sizeof(wchar_t)));
    };
    auto setDword = [&](const wchar_t* n, DWORD v) {
        RegSetValueExW(k, n, 0, REG_DWORD, (const BYTE*)&v, sizeof(v));
    };
    EnterCriticalSection(&g_abCs);
    setStr(L"AbRoom", g_abSet.room);
    setStr(L"AbPin", g_abSet.pin);
    setDword(L"AbCapacity", (DWORD)g_abSet.capacity);
    setDword(L"AbUploads", g_abSet.uploads ? 1 : 0);
    setDword(L"AbClipSync", g_abSet.clipSync ? 1 : 0);
    setDword(L"AbChat", g_abSet.chat ? 1 : 0);
    setDword(L"AbWhitelist", g_abSet.whitelist ? 1 : 0);
    LeaveCriticalSection(&g_abCs);
    setDword(L"AbHttps", g_ab477Set.https ? 1 : 0);
    setDword(L"AbMdns", g_ab478Set.mdns ? 1 : 0);
    setDword(L"AbAccent", g_ab477Set.accent);
    setDword(L"AbTheme", (DWORD)g_ab477Set.theme);
    setDword(L"AbConfetti", g_ab477Set.confetti ? 1 : 0);
    setStr(L"VaultDir", AbVaultDir());
    RegCloseKey(k);
    // VAPID + push subscriptions (so find-my-phone push works headless).
    Ab478EnsureVapid();
    Ab478PushEnsureCs();
    EnterCriticalSection(&g_ab478PushCs);
    Ab478SubsLoadLocked();
    if (!g_ab478VapidPriv.empty())
        Ab478SvcRegSetStr(L"AbVapidPriv", StFromUtf8(Ab478HexEncode(g_ab478VapidPriv)));
    std::vector<std::wstring> lines;
    for (auto& sub : g_ab478Subs)
        lines.push_back(StFromUtf8(sub.devId + "\t" + sub.endpoint + "\t" +
                                   sub.p256dhB64 + "\t" + sub.authB64));
    Ab478SvcRegSetMulti(L"AbPushSubs", lines);
    LeaveCriticalSection(&g_ab478PushCs);
    return true;
}
static DWORD Ab478SvcRegGetDword(const wchar_t* name, DWORD def) {
    HKEY k; DWORD v = def, sz = sizeof(v), t = 0;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, AB478_SVC_REGKEY, 0, KEY_READ, &k) == ERROR_SUCCESS) {
        if (RegQueryValueExW(k, name, nullptr, &t, (LPBYTE)&v, &sz) != ERROR_SUCCESS ||
            t != REG_DWORD) v = def;
        RegCloseKey(k);
    }
    return v;
}
// Overlay the HKLM snapshot onto the in-memory settings (service start).
static void Ab478ServiceLoadSnapshot() {
    AbEnsureInit();
    Ab477EnsureSettings();
    Ab478EnsureSettings();
    std::wstring room = Ab478SvcRegGetStr(L"AbRoom");
    EnterCriticalSection(&g_abCs);
    if (!room.empty()) g_abSet.room = room;
    g_abSet.pin = Ab478SvcRegGetStr(L"AbPin");
    g_abSet.capacity = (int)Ab478SvcRegGetDword(L"AbCapacity", 0);
    g_abSet.uploads = Ab478SvcRegGetDword(L"AbUploads", 1) != 0;
    g_abSet.clipSync = Ab478SvcRegGetDword(L"AbClipSync", 0) != 0;
    g_abSet.chat = Ab478SvcRegGetDword(L"AbChat", 1) != 0;
    g_abSet.whitelist = Ab478SvcRegGetDword(L"AbWhitelist", 0) != 0;
    LeaveCriticalSection(&g_abCs);
    g_ab477Set.https = Ab478SvcRegGetDword(L"AbHttps", 0) != 0;
    g_ab478Set.mdns = Ab478SvcRegGetDword(L"AbMdns", 0) != 0;
    g_ab477Set.accent = Ab478SvcRegGetDword(L"AbAccent", 0xFFFFFFFF);
    g_ab477Set.theme = Ab478SvcRegGetDword(L"AbTheme", 0) ? 1 : 0;
    g_ab477Set.confetti = Ab478SvcRegGetDword(L"AbConfetti", 1) != 0;
    g_ab477Set.dragFlyout = false;       // no interactive desktop in session 0
    std::wstring vault = Ab478SvcRegGetStr(L"VaultDir");
    if (!vault.empty()) g_ab478VaultOverride = vault;
}
static SERVICE_STATUS_HANDLE g_ab478SvcHandle = nullptr;
static HANDLE g_ab478SvcStopEvent = nullptr;
static void Ab478SvcSetStatus(DWORD state, DWORD win32Exit = NO_ERROR) {
    if (!g_ab478SvcHandle) return;
    SERVICE_STATUS st = {};
    st.dwServiceType = SERVICE_WIN32_OWN_PROCESS;
    st.dwCurrentState = state;
    st.dwControlsAccepted = (state == SERVICE_RUNNING)
        ? (SERVICE_ACCEPT_STOP | SERVICE_ACCEPT_SHUTDOWN) : 0;
    st.dwWin32ExitCode = win32Exit;
    st.dwWaitHint = (state == SERVICE_START_PENDING || state == SERVICE_STOP_PENDING) ? 10000 : 0;
    SetServiceStatus(g_ab478SvcHandle, &st);
}
static DWORD WINAPI Ab478SvcCtrlHandler(DWORD ctrl, DWORD, LPVOID, LPVOID) {
    if (ctrl == SERVICE_CONTROL_STOP || ctrl == SERVICE_CONTROL_SHUTDOWN) {
        Ab478SvcSetStatus(SERVICE_STOP_PENDING);
        if (g_ab478SvcStopEvent) SetEvent(g_ab478SvcStopEvent);
        return NO_ERROR;
    }
    if (ctrl == SERVICE_CONTROL_INTERROGATE) return NO_ERROR;
    return ERROR_CALL_NOT_IMPLEMENTED;
}
static void WINAPI Ab478ServiceMainProc(DWORD, LPWSTR*) {
    g_ab478SvcHandle = RegisterServiceCtrlHandlerExW(L"StarDesktopAirBridge",
                                                     Ab478SvcCtrlHandler, nullptr);
    if (!g_ab478SvcHandle) return;
    Ab478SvcSetStatus(SERVICE_START_PENDING);
    g_ab478SvcStopEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    Ab478ServiceLoadSnapshot();
    Ab478ServiceLog(L"starting AirBridge room server (service mode)");
    AirBridgeStart();
    Sleep(400);                          // let the listener thread bind or fail
    if (!AirBridgeRunning()) {
        Ab478ServiceLog(L"server failed to start (port 8974 busy?)");
        Ab478SvcSetStatus(SERVICE_STOPPED, ERROR_SERVICE_SPECIFIC_ERROR);
        return;
    }
    Ab478ServiceLog(L"running at " + AbRoomUrl() +
                    (g_ab477Set.https ? L" + https://:8976" : L"") +
                    (g_ab478Set.mdns ? L" + mDNS airbridge.local" : L""));
    Ab478SvcSetStatus(SERVICE_RUNNING);
    if (g_ab478SvcStopEvent) WaitForSingleObject(g_ab478SvcStopEvent, INFINITE);
    Ab478SvcSetStatus(SERVICE_STOP_PENDING);
    AirBridgeStop();
    Sleep(600);                          // let listener threads notice + goodbye mDNS
    Ab478ServiceLog(L"stopped");
    Ab478SvcSetStatus(SERVICE_STOPPED);
}
// Parent wiring: in wWinMain, before watchdog/shell init:
//   if (wcsstr(cmdLine, L"--airbridge-service")) return AirBridge478ServiceMain();
static int AirBridge478ServiceMain() {
    InterlockedExchange(&g_ab478ServiceMode, 1);
    SERVICE_TABLE_ENTRYW table[] = {
        { (LPWSTR)L"StarDesktopAirBridge", Ab478ServiceMainProc },
        { nullptr, nullptr }
    };
    if (!StartServiceCtrlDispatcherW(table)) {
        DWORD err = GetLastError();
        Ab478ServiceLog(L"StartServiceCtrlDispatcher failed (" + std::to_wstring(err) +
                        L") — --airbridge-service only works when started by the "
                        L"Service Control Manager");
        return (int)err;
    }
    return 0;
}
struct Ab478SvcInfo { bool installed = false; DWORD state = 0, startType = 0; };
static Ab478SvcInfo Ab478ServiceQuery() {
    Ab478SvcInfo info;
    SC_HANDLE scm = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);
    if (!scm) return info;
    SC_HANDLE svc = OpenServiceW(scm, L"StarDesktopAirBridge",
                                 SERVICE_QUERY_STATUS | SERVICE_QUERY_CONFIG);
    if (svc) {
        info.installed = true;
        SERVICE_STATUS_PROCESS ssp = {};
        DWORD needed = 0;
        if (QueryServiceStatusEx(svc, SC_STATUS_PROCESS_INFO, (LPBYTE)&ssp,
                                 sizeof(ssp), &needed))
            info.state = ssp.dwCurrentState;
        std::vector<BYTE> buf(8192);
        if (QueryServiceConfigW(svc, (LPQUERY_SERVICE_CONFIGW)buf.data(),
                                (DWORD)buf.size(), &needed))
            info.startType = ((LPQUERY_SERVICE_CONFIGW)buf.data())->dwStartType;
        CloseServiceHandle(svc);
    }
    CloseServiceHandle(scm);
    return info;
}
static std::wstring Ab478ServiceStateText(const Ab478SvcInfo& info) {
    if (!info.installed) return L"not installed";
    const wchar_t* state = info.state == SERVICE_RUNNING ? L"running" :
        info.state == SERVICE_STOPPED ? L"stopped" :
        info.state == SERVICE_START_PENDING ? L"starting" :
        info.state == SERVICE_STOP_PENDING ? L"stopping" : L"unknown state";
    const wchar_t* start = info.startType == SERVICE_AUTO_START ? L"auto start" :
        info.startType == SERVICE_DEMAND_START ? L"manual start" : L"other start type";
    return std::wstring(state) + L", " + start;
}
// Install/uninstall/start/stop. All require admin (SCM enforces it); nothing
// here ever runs automatically.
static bool Ab478ServiceInstall(bool autoStart, std::wstring& msg) {
    std::wstring err;
    if (!Ab478ServiceSnapshotWrite(err)) { msg = err; return false; }
    SC_HANDLE scm = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CREATE_SERVICE);
    if (!scm) {
        msg = L"cannot open Service Control Manager (error " +
              std::to_wstring(GetLastError()) +
              L") — installing a service needs admin: run StarDesktop elevated once, "
              L"then :airbridge service install again.";
        return false;
    }
    wchar_t exe[MAX_PATH * 2] = {};
    GetModuleFileNameW(nullptr, exe, MAX_PATH * 2);
    std::wstring binPath = std::wstring(L"\"") + exe + L"\" --airbridge-service";
    DWORD startType = autoStart ? SERVICE_AUTO_START : SERVICE_DEMAND_START;
    SC_HANDLE svc = CreateServiceW(scm, L"StarDesktopAirBridge",
        L"StarDesktop AirBridge Room", SERVICE_ALL_ACCESS,
        SERVICE_WIN32_OWN_PROCESS, startType, SERVICE_ERROR_NORMAL,
        binPath.c_str(), nullptr, nullptr, nullptr, nullptr, nullptr);
    if (!svc && GetLastError() == ERROR_SERVICE_EXISTS) {
        svc = OpenServiceW(scm, L"StarDesktopAirBridge",
                           SERVICE_CHANGE_CONFIG | SERVICE_START | SERVICE_QUERY_STATUS);
        if (svc)
            ChangeServiceConfigW(svc, SERVICE_NO_CHANGE, startType, SERVICE_NO_CHANGE,
                                 binPath.c_str(), nullptr, nullptr, nullptr,
                                 nullptr, nullptr, L"StarDesktop AirBridge Room");
    }
    if (!svc) {
        msg = L"CreateService failed (error " + std::to_wstring(GetLastError()) + L")";
        CloseServiceHandle(scm);
        return false;
    }
    SERVICE_DESCRIPTIONW desc = {
        (LPWSTR)L"StarDesktop AirBridge room server (vault/clipboard/chat on the LAN). "
                L"Installed explicitly via :airbridge service install." };
    ChangeServiceConfig2W(svc, SERVICE_CONFIG_DESCRIPTION, &desc);
    CloseServiceHandle(svc);
    CloseServiceHandle(scm);
    msg = std::wstring(L"Service installed (") + (autoStart ? L"auto" : L"manual") +
          L" start, settings snapshot saved). Start it with :airbridge service start, "
          L"or it " + (autoStart ? L"starts at boot." : L"stays stopped until started.") +
          L" Note: while the service holds port 8974, the in-app room cannot start.";
    return true;
}
static bool Ab478ServiceUninstall(std::wstring& msg) {
    SC_HANDLE scm = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);
    if (!scm) { msg = L"cannot open Service Control Manager (admin required)"; return false; }
    SC_HANDLE svc = OpenServiceW(scm, L"StarDesktopAirBridge",
                                 SERVICE_STOP | SERVICE_QUERY_STATUS | DELETE);
    if (!svc) {
        msg = GetLastError() == ERROR_SERVICE_DOES_NOT_EXIST
            ? L"Service is not installed."
            : L"cannot open service (error " + std::to_wstring(GetLastError()) +
              L") — uninstall needs admin.";
        CloseServiceHandle(scm);
        return false;
    }
    SERVICE_STATUS st = {};
    ControlService(svc, SERVICE_CONTROL_STOP, &st);   // best effort
    bool ok = DeleteService(svc) != 0;
    DWORD err = GetLastError();
    CloseServiceHandle(svc);
    CloseServiceHandle(scm);
    msg = ok ? L"Service uninstalled. HKLM settings snapshot kept (reinstall reuses/refreshes it)."
             : L"DeleteService failed (error " + std::to_wstring(err) + L") — admin required.";
    return ok;
}
static bool Ab478ServiceStartStop(bool start, std::wstring& msg) {
    SC_HANDLE scm = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);
    if (!scm) { msg = L"cannot open Service Control Manager (admin required)"; return false; }
    SC_HANDLE svc = OpenServiceW(scm, L"StarDesktopAirBridge",
                                 start ? SERVICE_START : SERVICE_STOP);
    if (!svc) {
        msg = L"Service is not installed (:airbridge service install first).";
        CloseServiceHandle(scm);
        return false;
    }
    bool ok;
    if (start) ok = StartServiceW(svc, 0, nullptr) != 0;
    else { SERVICE_STATUS st = {}; ok = ControlService(svc, SERVICE_CONTROL_STOP, &st) != 0; }
    DWORD err = GetLastError();
    CloseServiceHandle(svc);
    CloseServiceHandle(scm);
    if (ok) msg = start ? L"Service starting — room will be at " + AbRoomUrl() + L"."
                        : L"Service stopping.";
    else if (start && err == ERROR_SERVICE_ALREADY_RUNNING) msg = L"Service is already running.";
    else if (!start && err == ERROR_SERVICE_NOT_ACTIVE) msg = L"Service is not running.";
    else msg = std::wstring(start ? L"Start" : L"Stop") + L" failed (error " +
               std::to_wstring(err) + L") — admin may be required.";
    return ok;
}

// ---- status / state extras + lifecycle hooks ---------------------------------
static std::wstring Ab478StatusExtra() {
    Ab478EnsureSettings();
    std::wstring s = L"\nPWA/push: manifest+SW at /manifest.webmanifest + /sw.js (install/push "
                     L"need HTTPS or localhost) · push subscriptions " +
                     std::to_wstring(Ab478PushSubCount());
    s += L"\nmDNS: " + std::wstring(g_ab478Set.mdns ? L"on (airbridge.local)" : L"off") +
         (g_ab478MdnsErr.empty() ? L"" : L" — " + g_ab478MdnsErr) +
         L" · drag apps allow " + std::to_wstring(g_ab478Set.dragAllow.size()) +
         L" / deny " + std::to_wstring(g_ab478Set.dragDeny.size());
    s += L"\nService: " + Ab478ServiceStateText(Ab478ServiceQuery()) +
         (Ab478ServiceMode() ? L" (this process IS the service)" : L"");
    return s;
}
static std::string Ab478StateJsonExtra() {
    Ab478EnsureSettings();
    return ",\"pwa\":true,\"push\":true,\"mdns\":" +
           std::string(g_ab478Set.mdns ? "true" : "false") +
           ",\"service\":" + std::string(Ab478ServiceMode() ? "true" : "false");
}
static void Ab478OnServerStart() { Ab478MdnsSync(); }
static void Ab478OnServerStop() {
    // mDNS thread notices AirBridgeRunning()==false, sends goodbye, exits.
}

// ---- :airbridge 4.78 subcommands ---------------------------------------------
static bool Ab478Command(const std::wstring& low, const std::wstring& arg) {
    Ab478EnsureSettings();
    auto tip = [](const std::wstring& t) { AbTip(L"AirBridge", t, 0, false, nullptr, 0, nullptr); };
    auto starts = [&](const wchar_t* p) { return low.compare(0, wcslen(p), p) == 0; };
    auto rest = [&](size_t n) { return Trim(arg.substr(n)); };
    auto restLow = [&](size_t n) { return Lower(rest(n)); };
    if (starts(L"mdns")) {
        std::wstring v = restLow(4);
        if (v == L"on" || v == L"1") g_ab478Set.mdns = true;
        else if (v == L"off" || v == L"0") g_ab478Set.mdns = false;
        else if (v.empty()) {
            tip(std::wstring(L"mDNS ") + (g_ab478Set.mdns ? L"ON — http://airbridge.local:8974/" : L"OFF") +
                L". Usage: :airbridge mdns on|off (default off; answers while the server runs).");
            return true;
        } else { tip(L"Usage: :airbridge mdns on|off"); return true; }
        Ab478SaveSettings();
        if (g_ab478Set.mdns) Ab478MdnsSync();
        tip(g_ab478Set.mdns
            ? L"mDNS ON — devices can open http://airbridge.local:8974/ while the server runs "
              L"(some networks/Windows DNS Client setups block UDP 5353; the IP URL always works)."
            : L"mDNS OFF.");
        return true;
    }
    if (starts(L"dragapps")) {
        std::wstring v = rest(8);
        std::wstring vl = Lower(v);
        auto listText = [&]() {
            std::wstring t = L"Drag-start flyout app lists (exe name or window class):";
            t += L"\nAllow:";
            if (g_ab478Set.dragAllow.empty()) t += L" (none — built-in Explorer/desktop/dialog surfaces)";
            for (auto& e : g_ab478Set.dragAllow) t += L"\n• " + e;
            t += L"\nDeny:";
            if (g_ab478Set.dragDeny.empty()) t += L" (none)";
            for (auto& e : g_ab478Set.dragDeny) t += L"\n• " + e;
            t += L"\nUsage: :airbridge dragapps allow|deny|remove <exe-or-class> · dragapps list";
            return t;
        };
        if (vl.empty() || vl == L"list") { tip(listText()); return true; }
        struct Op { const wchar_t* name; int kind; };  // 0 allow, 1 deny, 2 remove
        for (auto op : { Op{ L"allow ", 0 }, Op{ L"deny ", 1 }, Op{ L"remove ", 2 } }) {
            if (vl.compare(0, wcslen(op.name), op.name) != 0) continue;
            std::wstring item = Trim(v.substr(wcslen(op.name)));
            if (item.empty() || item.size() > 128) { tip(L"Give an exe name (e.g. totalcmd64.exe) or window class."); return true; }
            auto eraseFrom = [&](std::vector<std::wstring>& list) {
                list.erase(std::remove_if(list.begin(), list.end(),
                    [&](const std::wstring& e) { return Lower(e) == Lower(item); }), list.end());
            };
            if (op.kind == 0) { eraseFrom(g_ab478Set.dragDeny); eraseFrom(g_ab478Set.dragAllow); g_ab478Set.dragAllow.push_back(item); }
            else if (op.kind == 1) { eraseFrom(g_ab478Set.dragAllow); eraseFrom(g_ab478Set.dragDeny); g_ab478Set.dragDeny.push_back(item); }
            else { eraseFrom(g_ab478Set.dragAllow); eraseFrom(g_ab478Set.dragDeny); }
            Ab478SaveSettings();
            tip(listText());
            return true;
        }
        tip(L"Usage: :airbridge dragapps allow|deny|remove <exe-or-class> · dragapps list");
        return true;
    }
    if (starts(L"service")) {
        std::wstring v = restLow(7);
        std::wstring msg;
        if (v == L"install" || v == L"install manual") {
            Ab478ServiceInstall(false, msg); tip(msg);
        } else if (v == L"install auto") {
            Ab478ServiceInstall(true, msg); tip(msg);
        } else if (v == L"uninstall" || v == L"remove") {
            Ab478ServiceUninstall(msg); tip(msg);
        } else if (v == L"start") {
            Ab478ServiceStartStop(true, msg); tip(msg);
        } else if (v == L"stop") {
            Ab478ServiceStartStop(false, msg); tip(msg);
        } else if (v.empty() || v == L"status") {
            tip(L"AirBridge service: " + Ab478ServiceStateText(Ab478ServiceQuery()) +
                L".\nUsage: :airbridge service install [auto|manual] | uninstall | start | stop | status"
                L"\nInstall is explicit opt-in and needs admin; default start type is manual. "
                L"Install snapshots current room settings/vault for the service (re-run to refresh).");
        } else tip(L"Usage: :airbridge service install [auto|manual] | uninstall | start | stop | status");
        return true;
    }
    if (starts(L"push")) {
        std::wstring v = rest(4);
        std::wstring vl = Lower(v);
        if (vl.empty() || vl == L"status") {
            std::string pub = Ab478EnsureVapid();
            tip(L"Web Push: " + std::to_wstring(Ab478PushSubCount()) + L" subscription(s) · VAPID key " +
                (pub.empty() ? std::wstring(L"unavailable")
                             : StFromUtf8(Ab478B64UrlEncode(pub).substr(0, 16)) + L"…") +
                L".\nDevices subscribe from the room page (Enable notifications) over HTTPS; "
                L"find-my-phone and pings then ring even with the tab closed. "
                L"Usage: :airbridge push test <device name>");
            return true;
        }
        if (vl.compare(0, 5, L"test ") == 0) {
            std::wstring who = Lower(Trim(v.substr(5)));
            std::string id;
            EnterCriticalSection(&g_abCs);
            for (auto& kv : g_abDevices)
                if (!kv.second.kicked && Lower(StFromUtf8(kv.second.name)) == who) id = kv.second.id;
            LeaveCriticalSection(&g_abCs);
            if (id.empty()) { tip(L"No device named that. :airbridge status lists devices."); return true; }
            int queued = Ab478PushToDevice(id, "AirBridge test",
                                           "Push notifications are working for this device.", false);
            tip(queued > 0 ? L"Test push queued for " + who + L" (" + std::to_wstring(queued) + L" subscription(s))."
                           : L"No push subscription for " + who +
                             L" — open the room over HTTPS on that device and tap Enable notifications.");
            return true;
        }
        tip(L"Usage: :airbridge push status | push test <device name>");
        return true;
    }
    if (low == L"cert") {
        Ab477EnsureSettings();
        tip(L"HTTPS certificate: " + Ab478CertFingerprintText() +
            L"\nSANs: " + Ab478CertSansText() +
            L"\nDownload + install instructions: http://" + DropGetLanIp() + L":8974/cert"
            L"\nHTTPS is " + (g_ab477Set.https ? L"on (https://:8976)" : L"off (:airbridge https on)") + L".");
        return true;
    }
    if (low == L"pwa") {
        Ab477EnsureSettings();
        tip(L"Install the room as an app: open " +
            (g_ab477Set.https ? L"https://" + DropGetLanIp() + L":8976/"
                              : L"the room over HTTPS first (:airbridge https on), then https://" +
                                DropGetLanIp() + L":8976/") +
            L" and use Install / Add to Home Screen. Plain-HTTP LAN pages cannot install "
            L"or receive push (browser secure-context rule); iOS needs the Home Screen app "
            L"(16.4+) for push and cannot vibrate.");
        return true;
    }
    return false;
}
#endif  // AB478_PURE_ONLY
