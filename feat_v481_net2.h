#pragma once
// ============================================================================
// 4.81.0 slice D: central-index user accounts + Graph interactive OAuth
// (authorization-code + PKCE S256, loopback redirect). feat_v481_net2.h
//
// INCLUDE SITE (exact): in main.cpp immediately AFTER
//   #include "feat_v477_integrate.h"
// (line ~9619 in the 4.80.0 tree). That is transitively after
// feat_v478_net.h (included at the top of feat_v477_net.h) and is the first
// point where the helpers this slice reuses exist: Https478Request /
// OAuth478Authority (feat_v477_net.h section 6), Graph478SaveTokens /
// Graph478ClientId / Graph478Tenant / Graph478Scope / g_graph478AuthCancel
// (feat_v477_integrate.h), Idx478SendResponse / Idx478AdminHtml. Including
// this file literally right after feat_v478_net.h inside feat_v477_net.h
// will NOT compile, because those helpers are defined later in the TU.
//
// Parent integration snippets (exact sites) are in the block comment at the
// end of this file. Nothing here runs by itself: no listener, thread or
// registry write happens until the parent wires the snippets and the user
// runs a command / opens /admin. Off by default is unchanged (the central
// index server still starts only via :indexserver on with a master token;
// Graph sign-in still starts only via :graphsearch).
//
// Security invariants kept / added:
//   * Private-IP-only + token auth on :8975/:8977 are unchanged; this file
//     only widens WHOSE token is accepted on /index/search + /index/ping.
//   * Per-user tokens are shown once, stored only as SHA-256 hex in the
//     registry (IndexUsers481), compared in constant time over the hash,
//     and every stored user is checked on every request (no early exit on
//     a match, no in-memory cache: the store is re-read from the registry
//     per request, so revoke / reissue takes effect on the next request).
//   * A user token NEVER authorizes /admin, /admin/rotate or
//     /admin/users/* -- those stay master-token-only, exactly as before.
//   * Empty master token authenticates nobody (server start already
//     refuses an empty token; user accounts do not bypass that).
//   * Graph PKCE: S256 only, random verifier + state (OS RNG, refuse on
//     RNG failure -- never a weak fallback), loopback-only one-shot
//     listener on 127.0.0.1 with an ephemeral port (fixed port optional),
//     state verified in constant time, code/verifier/tokens never logged
//     or shown in tips, tokens stored via the existing DPAPI helper
//     (Graph478SaveTokens -> GraphTokens478), refresh via the existing
//     Graph478EnsureAccessToken path. No client secret anywhere.
//   * Plain HTTP still exposes tokens on the LAN (existing trade-off);
//     user accounts do not fix that -- TLS (:indexserver tls only) is the
//     answer, and the /admin users section says so when served plain.
//
// Structure: a pure section (std-only + feat_v478_net.h symbols, compiles
// on the host under SD481_PURE_ONLY for tests) and a live Win32 section.
// ============================================================================
#include <string>
#include <vector>
#include <cstdint>
#include <cstring>
#include <algorithm>
#ifndef SD481_PURE_ONLY
#include <functional>
#endif

// Self-test harness hooks (defined in main.cpp, far below the include site).
static void STAdd(const std::wstring& s);
static void STCheck(bool ok, const std::wstring& what,
                    const std::wstring& detail);

// ============================================================================
// Pure section
// ============================================================================

// ------------------------------------------------------------- SHA-256
// FIPS 180-4, clean-room. One implementation serves user-token hashing and
// the PKCE S256 challenge. (Ab478Sha256 in feat_v478_airbridge.h is not
// visible at every include site this file must tolerate, and duplicating
// 60 lines beats an include-order landmine; outputs are test-vector pinned.)
struct Net481Sha256 {
    uint32_t h[8];
    uint64_t len = 0;
    unsigned char buf[64];
    size_t bufLen = 0;
    void Init() {
        h[0]=0x6a09e667; h[1]=0xbb67ae85; h[2]=0x3c6ef372; h[3]=0xa54ff53a;
        h[4]=0x510e527f; h[5]=0x9b05688c; h[6]=0x1f83d9ab; h[7]=0x5be0cd19;
        len = 0; bufLen = 0;
    }
    static uint32_t RotR(uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }
    void Block(const unsigned char* p) {
        static const uint32_t k[64] = {
            0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,
            0x923f82a4,0xab1c5ed5,0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,
            0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,0xe49b69c1,0xefbe4786,
            0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
            0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,
            0x06ca6351,0x14292967,0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,
            0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,0xa2bfe8a1,0xa81a664b,
            0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
            0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,
            0x5b9cca4f,0x682e6ff3,0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,
            0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2 };
        uint32_t w[64];
        for (int i = 0; i < 16; ++i)
            w[i] = ((uint32_t)p[i*4] << 24) | ((uint32_t)p[i*4+1] << 16) |
                   ((uint32_t)p[i*4+2] << 8) | (uint32_t)p[i*4+3];
        for (int i = 16; i < 64; ++i) {
            uint32_t s0 = RotR(w[i-15],7) ^ RotR(w[i-15],18) ^ (w[i-15] >> 3);
            uint32_t s1 = RotR(w[i-2],17) ^ RotR(w[i-2],19) ^ (w[i-2] >> 10);
            w[i] = w[i-16] + s0 + w[i-7] + s1;
        }
        uint32_t a=h[0],b=h[1],c=h[2],d=h[3],e=h[4],f=h[5],g=h[6],hh=h[7];
        for (int i = 0; i < 64; ++i) {
            uint32_t s1 = RotR(e,6) ^ RotR(e,11) ^ RotR(e,25);
            uint32_t ch = (e & f) ^ (~e & g);
            uint32_t t1 = hh + s1 + ch + k[i] + w[i];
            uint32_t s0 = RotR(a,2) ^ RotR(a,13) ^ RotR(a,22);
            uint32_t mj = (a & b) ^ (a & c) ^ (b & c);
            uint32_t t2 = s0 + mj;
            hh=g; g=f; f=e; e=d+t1; d=c; c=b; b=a; a=t1+t2;
        }
        h[0]+=a; h[1]+=b; h[2]+=c; h[3]+=d;
        h[4]+=e; h[5]+=f; h[6]+=g; h[7]+=hh;
    }
    void Update(const unsigned char* p, size_t n) {
        len += n;
        while (n) {
            size_t take = 64 - bufLen;
            if (take > n) take = n;
            memcpy(buf + bufLen, p, take);
            bufLen += take; p += take; n -= take;
            if (bufLen == 64) { Block(buf); bufLen = 0; }
        }
    }
    std::string Final() {                    // raw 32 bytes
        uint64_t bits = len * 8;
        unsigned char pad = 0x80;
        Update(&pad, 1);
        unsigned char zero = 0;
        while (bufLen != 56) Update(&zero, 1);
        unsigned char lb[8];
        for (int i = 0; i < 8; ++i) lb[i] = (unsigned char)(bits >> (56 - 8*i));
        // Feed length without touching `len` bookkeeping again.
        for (int i = 0; i < 8; ++i) {
            buf[bufLen++] = lb[i];
            if (bufLen == 64) { Block(buf); bufLen = 0; }
        }
        std::string out;
        for (int i = 0; i < 8; ++i)
            for (int j = 3; j >= 0; --j)
                out += (char)((h[i] >> (8 * j)) & 0xFF);
        return out;
    }
};
static std::string Net481Sha256Raw(const std::string& in) {
    Net481Sha256 c; c.Init();
    c.Update((const unsigned char*)in.data(), in.size());
    return c.Final();
}
static std::string Net481Hex(const std::string& raw) {
    static const char* hex = "0123456789abcdef";
    std::string out;
    out.reserve(raw.size() * 2);
    for (unsigned char c : raw) { out += hex[c >> 4]; out += hex[c & 15]; }
    return out;
}
static std::string Net481Sha256Hex(const std::string& in) {
    return Net481Hex(Net481Sha256Raw(in));
}
// Constant-time equality: length difference folded in, loop always runs
// over the longer input (same construction as Net477ConstTimeEq).
static bool Net481ConstTimeEq(const std::string& a, const std::string& b) {
    size_t n = a.size() > b.size() ? a.size() : b.size();
    unsigned diff = (unsigned)(a.size() ^ b.size());
    for (size_t i = 0; i < n; ++i) {
        unsigned ca = i < a.size() ? (unsigned char)a[i] : 0;
        unsigned cb = i < b.size() ? (unsigned char)b[i] : 0;
        diff |= ca ^ cb;
    }
    return diff == 0;
}
// base64url without padding (RFC 4648 section 5), as PKCE requires.
static std::string Net481Base64Url(const std::string& raw) {
    static const char* t =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    std::string out;
    size_t i = 0;
    while (i + 3 <= raw.size()) {
        unsigned v = ((unsigned char)raw[i] << 16) |
                     ((unsigned char)raw[i+1] << 8) | (unsigned char)raw[i+2];
        out += t[(v >> 18) & 63]; out += t[(v >> 12) & 63];
        out += t[(v >> 6) & 63];  out += t[v & 63];
        i += 3;
    }
    size_t rem = raw.size() - i;
    if (rem == 1) {
        unsigned v = (unsigned char)raw[i] << 16;
        out += t[(v >> 18) & 63]; out += t[(v >> 12) & 63];
    } else if (rem == 2) {
        unsigned v = ((unsigned char)raw[i] << 16) |
                     ((unsigned char)raw[i+1] << 8);
        out += t[(v >> 18) & 63]; out += t[(v >> 12) & 63];
        out += t[(v >> 6) & 63];
    }
    return out;
}
// Percent-decode one query/form component ('+' = space, form convention).
static std::string Net481UrlDecode(const std::string& in) {
    auto hexv = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    };
    std::string out;
    for (size_t i = 0; i < in.size(); ++i) {
        if (in[i] == '+') out += ' ';
        else if (in[i] == '%' && i + 2 < in.size() &&
                 hexv(in[i+1]) >= 0 && hexv(in[i+2]) >= 0) {
            out += (char)(hexv(in[i+1]) * 16 + hexv(in[i+2]));
            i += 2;
        } else out += in[i];
    }
    return out;
}
// One key from an application/x-www-form-urlencoded body / query string.
static std::string Net481FormGet(const std::string& body, const char* key) {
    size_t pos = 0;
    size_t keyLen = strlen(key);
    while (pos <= body.size()) {
        size_t amp = body.find('&', pos);
        std::string kv = body.substr(
            pos, amp == std::string::npos ? std::string::npos : amp - pos);
        pos = amp == std::string::npos ? body.size() + 1 : amp + 1;
        if (kv.size() > keyLen && kv.compare(0, keyLen, key) == 0 &&
            kv[keyLen] == '=')
            return Net481UrlDecode(kv.substr(keyLen + 1));
    }
    return "";
}
// "Authorization: Bearer <token>" from a raw HTTP request head (any case).
// Empty when absent/malformed. Lets remotes send the token as a header
// instead of ?token= (which lands in logs/history); both are accepted.
static std::string Net481BearerToken(const std::string& reqHead) {
    size_t pos = 0;
    while (pos < reqHead.size()) {
        size_t eol = reqHead.find("\r\n", pos);
        std::string line = reqHead.substr(
            pos, eol == std::string::npos ? std::string::npos : eol - pos);
        pos = eol == std::string::npos ? reqHead.size() : eol + 2;
        if (line.size() < 14) continue;
        std::string low = line.substr(0, 14);
        for (auto& c : low) if (c >= 'A' && c <= 'Z') c = (char)(c + 32);
        if (low != "authorization:") continue;
        std::string v = line.substr(14);
        size_t a = v.find_first_not_of(" \t");
        if (a == std::string::npos) return "";
        v = v.substr(a);
        if (v.size() < 8) return "";
        std::string scheme = v.substr(0, 7);
        for (auto& c : scheme) if (c >= 'A' && c <= 'Z') c = (char)(c + 32);
        if (scheme != "bearer ") return "";
        std::string tok = v.substr(7);
        size_t b = tok.find_last_not_of(" \t\r");
        if (b == std::string::npos) return "";
        return tok.substr(0, b + 1);
    }
    return "";
}
// UTC "YYYY-MM-DD HH:MM" from unix seconds (admin last-seen display).
static std::wstring Net481FmtUnixUtc(long long unixSec) {
    if (unixSec <= 0) return L"never";
    long long days = unixSec / 86400;
    long long secs = unixSec % 86400;
    // Civil-from-days (Howard Hinnant's algorithm), proleptic Gregorian.
    long long z = days + 719468;
    long long era = (z >= 0 ? z : z - 146096) / 146097;
    unsigned doe = (unsigned)(z - era * 146097);
    unsigned yoe = (doe - doe/1460 + doe/36524 - doe/146096) / 365;
    long long y = (long long)yoe + era * 400;
    unsigned doy = doe - (365*yoe + yoe/4 - yoe/100);
    unsigned mp = (5*doy + 2) / 153;
    unsigned d = doy - (153*mp + 2)/5 + 1;
    unsigned m = mp < 10 ? mp + 3 : mp - 9;
    if (m <= 2) ++y;
    wchar_t buf[40];
    // swprintf is the one formatting call both MSVC/MinGW and glibc agree on
    // for %04lld/%02u with a wide buffer in this codebase's usage.
    swprintf(buf, 40, L"%04lld-%02u-%02u %02lld:%02lld UTC", y, m, d,
             secs / 3600, (secs % 3600) / 60);
    return buf;
}

// ------------------------------------------------- central-index accounts
// One named user. Only the SHA-256 hex of the bearer token is ever stored;
// the plaintext exists once, in the add/reissue response (or command tip).
struct Idx481User {
    std::wstring name;
    std::string tokenHashHex;       // 64 lowercase hex chars
    long long createdUnix = 0;
    long long lastSeenUnix = 0;     // 0 = never authenticated
    long long queries = 0;
    bool revoked = false;           // kept for the audit trail / last-seen
};
static const size_t kIdx481MaxUsers = 64;
// Names are identifiers, not display strings: 1-32 of [A-Za-z0-9._-],
// case-insensitively unique, "admin"/"master" reserved so a user can
// never be confused with the master credential in logs or the admin page.
static bool Idx481UserNameValid(const std::wstring& name) {
    if (name.empty() || name.size() > 32) return false;
    for (wchar_t c : name) {
        bool ok = (c >= L'A' && c <= L'Z') || (c >= L'a' && c <= L'z') ||
                  (c >= L'0' && c <= L'9') || c == L'.' || c == L'_' ||
                  c == L'-';
        if (!ok) return false;
    }
    std::wstring low = Net478LowerW(name);
    return low != L"admin" && low != L"master";
}
// In-memory store; the live wrappers (below) load/save it from the
// registry value IndexUsers481 on every use, so there is no cached copy
// that could keep a revoked token alive.
struct Idx481UserStore {
    std::vector<Idx481User> users;
    int Find(const std::wstring& name) const {
        std::wstring low = Net478LowerW(name);
        for (size_t i = 0; i < users.size(); ++i)
            if (Net478LowerW(users[i].name) == low) return (int)i;
        return -1;
    }
    // Add a new user or reissue an existing (incl. revoked) one: the old
    // token stops working the moment the caller persists the store.
    // `plainToken` is supplied by the caller (OS RNG live, fixed in
    // tests); only its hash is kept. Returns "" or a refusal reason.
    std::wstring AddOrReissue(const std::wstring& name,
                              const std::string& plainToken,
                              long long nowUnix) {
        if (!Idx481UserNameValid(name))
            return L"invalid user name (1-32 of A-Z a-z 0-9 . _ -, "
                   L"not admin/master)";
        if (plainToken.size() < 24)
            return L"refusing a short user token";
        int at = Find(name);
        if (at < 0 && users.size() >= kIdx481MaxUsers)
            return L"user limit reached (64); revoke someone first";
        std::string hash = Net481Sha256Hex(plainToken);
        if (at >= 0) {
            users[at].tokenHashHex = hash;
            users[at].revoked = false;
            // createdUnix / lastSeenUnix / queries keep their history.
        } else {
            Idx481User u;
            u.name = name;
            u.tokenHashHex = hash;
            u.createdUnix = nowUnix;
            users.push_back(u);
        }
        return L"";
    }
    // Revoke keeps the row (last-seen history) but the token dies as soon
    // as the caller persists. False when there is no such active user.
    bool Revoke(const std::wstring& name) {
        int at = Find(name);
        if (at < 0 || users[at].revoked) return false;
        users[at].revoked = true;
        return true;
    }
    // Index of the active user owning `plainToken`, or -1. Hashes the
    // presented token once, then constant-time-compares against EVERY
    // stored hash (revoked rows included) with no early exit, so timing
    // does not reveal which user matched or how many exist.
    int Authenticate(const std::string& plainToken) const {
        if (plainToken.empty()) return -1;
        std::string hash = Net481Sha256Hex(plainToken);
        int match = -1;
        for (size_t i = 0; i < users.size(); ++i) {
            bool eq = Net481ConstTimeEq(hash, users[i].tokenHashHex);
            if (eq && !users[i].revoked) match = (int)i;
        }
        return match;
    }
};
// Registry serialization, one user per line:
//   name|sha256hex|createdUnix|lastSeenUnix|queries|revoked(0/1)
// Names cannot contain '|' (charset above), so no escaping is needed.
// Malformed lines are skipped, never guessed at.
static std::wstring Idx481UsersSerialize(const Idx481UserStore& store) {
    std::wstring out;
    for (const auto& u : store.users) {
        if (!out.empty()) out += L"\n";
        out += u.name + L"|" + Net478FromUtf8(u.tokenHashHex) + L"|" +
               std::to_wstring(u.createdUnix) + L"|" +
               std::to_wstring(u.lastSeenUnix) + L"|" +
               std::to_wstring(u.queries) + L"|" +
               (u.revoked ? L"1" : L"0");
    }
    return out;
}
static Idx481UserStore Idx481UsersParse(const std::wstring& text) {
    Idx481UserStore store;
    size_t at = 0;
    while (at <= text.size()) {
        size_t nl = text.find(L'\n', at);
        std::wstring line = Net478TrimW(text.substr(
            at, nl == std::wstring::npos ? std::wstring::npos : nl - at));
        at = nl == std::wstring::npos ? text.size() + 1 : nl + 1;
        if (line.empty()) continue;
        std::vector<std::wstring> parts;
        size_t p = 0;
        while (true) {
            size_t bar = line.find(L'|', p);
            if (bar == std::wstring::npos) { parts.push_back(line.substr(p)); break; }
            parts.push_back(line.substr(p, bar - p));
            p = bar + 1;
        }
        if (parts.size() != 6) continue;
        Idx481User u;
        u.name = Net478TrimW(parts[0]);
        u.tokenHashHex = Net478ToUtf8(Net478TrimW(parts[1]));
        if (!Idx481UserNameValid(u.name)) continue;
        if (u.tokenHashHex.size() != 64) continue;
        bool hexOk = true;
        for (char c : u.tokenHashHex)
            if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f')))
                hexOk = false;
        if (!hexOk) continue;
        auto num = [](const std::wstring& s) {
            long long v = 0;
            for (wchar_t c : s)
                if (c >= L'0' && c <= L'9') v = v * 10 + (c - L'0');
            return v;
        };
        u.createdUnix = num(parts[2]);
        u.lastSeenUnix = num(parts[3]);
        u.queries = num(parts[4]);
        u.revoked = Net478TrimW(parts[5]) == L"1";
        if (store.Find(u.name) < 0 &&
            store.users.size() < kIdx481MaxUsers)
            store.users.push_back(u);
    }
    return store;
}
// Authorization decision for one request. Master token: every path (as
// before). User token: /index/search and /index/ping only -- never any
// /admin* path. Both credentials are always evaluated (no early exit
// that would leak which one matched); master wins when both match.
// Empty master token denies everyone: accounts never bypass the
// server's refuse-to-start-without-a-token rule.
#ifndef SD481_IDXAUTH_DEFINED
#define SD481_IDXAUTH_DEFINED
enum class Idx481Auth : int { Deny, Master, User };
#endif
static Idx481Auth Idx481AuthorizeInStore(const Idx481UserStore& store,
                                         const std::string& providedToken,
                                         const std::wstring& masterToken,
                                         const std::string& path,
                                         std::wstring* userNameOut,
                                         int* userIndexOut) {
    if (userNameOut) userNameOut->clear();
    if (userIndexOut) *userIndexOut = -1;
    if (masterToken.empty() || providedToken.empty()) return Idx481Auth::Deny;
    bool master = Net481ConstTimeEq(providedToken,
                                    Net478ToUtf8(masterToken));
    int userAt = store.Authenticate(providedToken);
    if (master) return Idx481Auth::Master;
    if (userAt >= 0 &&
        (path == "/index/search" || path == "/index/ping")) {
        if (userNameOut) *userNameOut = store.users[userAt].name;
        if (userIndexOut) *userIndexOut = userAt;
        return Idx481Auth::User;
    }
    return Idx481Auth::Deny;
}
// /admin "User accounts" section (spliced into Idx478AdminHtml output by
// Idx481AdminHtmlWithUsers below). Shows name / last seen / queries /
// state and add+revoke forms; never shows a token or a token hash. The
// hidden master-token field follows the existing rotate form's pattern.
static std::string Idx481AdminUsersHtml(const Idx481UserStore& store,
                                        const std::wstring& masterToken,
                                        bool tls) {
    std::string h = "<h2>User accounts</h2>"
        "<p>Each user gets their own token for "
        "<code>/index/search</code> and <code>/index/ping</code> only; "
        "user tokens cannot open this page or rotate the master token. "
        "Tokens are shown once when created and stored only as SHA-256 "
        "hashes. Revoking takes effect on the next request.</p>";
    if (!tls)
        h += "<p><b>Plain HTTP:</b> tokens cross the LAN in clear text. "
             "Prefer <code>:indexserver tls only</code> before handing "
             "out user tokens.</p>";
    if (store.users.empty()) h += "<p>No user accounts yet.</p>";
    else {
        h += "<table border=\"1\" cellspacing=\"0\" cellpadding=\"4\">"
             "<tr><th>User</th><th>State</th><th>Queries</th>"
             "<th>Last seen</th><th></th></tr>";
        for (const auto& u : store.users) {
            h += "<tr><td>" + Idx478HtmlEscape(u.name) + "</td><td>" +
                 (u.revoked ? "revoked" : "active") + "</td><td>" +
                 std::to_string(u.queries) + "</td><td>" +
                 Idx478HtmlEscape(Net481FmtUnixUtc(u.lastSeenUnix)) +
                 "</td><td>";
            if (!u.revoked)
                h += "<form method=\"POST\" action=\"/admin/users/revoke\">"
                     "<input type=\"hidden\" name=\"token\" value=\"" +
                     Idx478HtmlEscape(masterToken) +
                     "\"><input type=\"hidden\" name=\"name\" value=\"" +
                     Idx478HtmlEscape(u.name) +
                     "\"><button type=\"submit\">Revoke</button></form>";
            h += "</td></tr>";
        }
        h += "</table>";
    }
    h += "<h3>Add / reissue user</h3>"
         "<p>Reissuing an existing name replaces its token immediately; "
         "the old token stops working.</p>"
         "<form method=\"POST\" action=\"/admin/users/add\">"
         "<input type=\"hidden\" name=\"token\" value=\"" +
         Idx478HtmlEscape(masterToken) +
         "\"><label>User name <input name=\"name\" maxlength=\"32\" "
         "pattern=\"[A-Za-z0-9._-]{1,32}\" required></label> "
         "<button type=\"submit\">Create token</button></form>";
    return h;
}

// ------------------------------------------------- Graph OAuth + PKCE
// RFC 7636 S256. Verifier: base64url of 32 random bytes = 43 chars from
// the unreserved set. Challenge: base64url(SHA-256(verifier ASCII)).
static std::string Graph481PkceVerifierFromBytes(const unsigned char* bytes,
                                                 size_t n) {
    return Net481Base64Url(std::string((const char*)bytes, n));
}
static bool Graph481PkceVerifierValid(const std::string& v) {
    if (v.size() < 43 || v.size() > 128) return false;
    for (char c : v) {
        bool ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                  (c >= '0' && c <= '9') || c == '-' || c == '.' ||
                  c == '_' || c == '~';
        if (!ok) return false;
    }
    return true;
}
static std::string Graph481PkceChallenge(const std::string& verifier) {
    return Net481Base64Url(Net481Sha256Raw(verifier));
}
// Tenant goes into the authority URL path, so refuse anything that could
// break out of it. Accepts common/organizations/consumers, a GUID, or a
// verified domain (letters/digits/dot/hyphen).
static bool Graph481TenantValid(const std::wstring& tenant) {
    if (tenant.empty() || tenant.size() > 128) return false;
    for (wchar_t c : tenant) {
        bool ok = (c >= L'A' && c <= L'Z') || (c >= L'a' && c <= L'z') ||
                  (c >= L'0' && c <= L'9') || c == L'.' || c == L'-';
        if (!ok) return false;
    }
    return tenant.front() != L'.' && tenant.back() != L'.' &&
           tenant.find(L"..") == std::wstring::npos;
}
// Authorize URL for the interactive flow. `authority` is
// OAuth478Authority(tenant) live ("https://login.microsoftonline.com/
// <tenant>/oauth2/v2.0"); passed in so this stays pure/host-testable.
// redirectUri must be the exact loopback URI the listener waits on; the
// Azure app registration needs a Mobile-and-desktop redirect URI of
// http://localhost (Microsoft then allows any loopback port).
static std::wstring Graph481AuthorizeUrl(const std::wstring& authority,
                                         const std::wstring& clientId,
                                         const std::wstring& redirectUri,
                                         const std::wstring& scope,
                                         const std::string& state,
                                         const std::string& challenge,
                                         const std::wstring& prompt) {
    std::string url = Net478ToUtf8(authority) + "/authorize?client_id=" +
        Net478FormEncode(clientId) +
        "&response_type=code&redirect_uri=" + Net478FormEncode(redirectUri) +
        "&response_mode=query&scope=" + Net478FormEncode(scope) +
        "&state=" + Net478FormEncode(Net478FromUtf8(state)) +
        "&code_challenge=" + Net478FormEncode(Net478FromUtf8(challenge)) +
        "&code_challenge_method=S256";
    if (!prompt.empty())
        url += "&prompt=" + Net478FormEncode(prompt);
    return Net478FromUtf8(url);
}
// Token-exchange form body (authorization_code grant + PKCE verifier).
// No client_secret: public client, exactly like the device-code flow.
static std::string Graph481TokenExchangeBody(const std::wstring& clientId,
                                             const std::wstring& scope,
                                             const std::string& code,
                                             const std::wstring& redirectUri,
                                             const std::string& verifier) {
    return "client_id=" + Net478FormEncode(clientId) +
           "&scope=" + Net478FormEncode(scope) +
           "&code=" + Net478FormEncode(Net478FromUtf8(code)) +
           "&redirect_uri=" + Net478FormEncode(redirectUri) +
           "&grant_type=authorization_code&code_verifier=" +
           Net478FormEncode(Net478FromUtf8(verifier));
}
struct Graph481Redirect {
    bool isRedirectPath = false;    // target path was "/" (vs favicon etc.)
    std::string code;
    std::wstring error;             // human-readable, never contains code
};
// Parse the browser's redirect request target ("/?code=..&state=..").
// Verifies state in constant time BEFORE trusting code/error. An OAuth
// error response (error=access_denied&error_description=..) is reported,
// not treated as success. `session_state` and other extra params are
// ignored, as Microsoft sends them.
static Graph481Redirect Graph481ParseRedirect(const std::string& target,
                                              const std::string& expectState) {
    Graph481Redirect out;
    size_t q = target.find('?');
    std::string path = q == std::string::npos ? target : target.substr(0, q);
    if (path != "/" && path != "") return out;
    out.isRedirectPath = true;
    std::string qs = q == std::string::npos ? "" : target.substr(q + 1);
    std::string state = Net481FormGet(qs, "state");
    if (expectState.empty() || !Net481ConstTimeEq(state, expectState)) {
        out.error = L"sign-in state mismatch (possible interference); "
                    L"nothing was stored — run :graphsearch auth browser "
                    L"again";
        return out;
    }
    std::string err = Net481FormGet(qs, "error");
    if (!err.empty()) {
        std::string desc = Net481FormGet(qs, "error_description");
        out.error = L"Microsoft sign-in failed: " + Net478FromUtf8(err) +
                    (desc.empty() ? std::wstring()
                                  : L" — " + Net478FromUtf8(desc));
        return out;
    }
    out.code = Net481FormGet(qs, "code");
    if (out.code.empty())
        out.error = L"Microsoft redirect carried no authorization code; "
                    L"nothing was stored";
    return out;
}

// ------------------------------------------------------------- self-test
// Pure-logic checks only: no registry, sockets, browser or network. The
// parent calls this from the --self-test block (snippet at end of file).
static void V481NetSelfTest() {
    STAdd(L"");
    STAdd(L"4.81.0 central-index accounts + Graph PKCE (feat_v481_net2.h)");
    auto check = [](bool ok, const wchar_t* what) {
        STCheck(ok, what, L"");
    };
    // SHA-256 known vectors (FIPS 180-4 examples).
    check(Net481Sha256Hex("") ==
              "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855",
          L"481 sha256 empty");
    check(Net481Sha256Hex("abc") ==
              "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad",
          L"481 sha256 abc");
    check(Net481Sha256Hex(std::string(1000000, 'a')) ==
              "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0",
          L"481 sha256 million-a (multi-block + padding)");
    // Constant-time compare semantics (timing itself is not testable).
    check(Net481ConstTimeEq("abc", "abc") &&
              !Net481ConstTimeEq("abc", "abd") &&
              !Net481ConstTimeEq("abc", "abcd") &&
              !Net481ConstTimeEq("", "a") && Net481ConstTimeEq("", ""),
          L"481 constant-time eq semantics");
    // base64url: RFC 4648 vectors, padding stripped, -/_ alphabet.
    check(Net481Base64Url("") == "" && Net481Base64Url("f") == "Zg" &&
              Net481Base64Url("fo") == "Zm8" &&
              Net481Base64Url("foo") == "Zm9v" &&
              Net481Base64Url(std::string("\xfb\xff", 2)) == "-_8",
          L"481 base64url");
    // PKCE: RFC 7636 appendix B test vector.
    check(Graph481PkceChallenge(
              "dBjftJeZ4CVP-mB92K27uhbUJU1p1r_wW1gFWFOEjXk") ==
              "E9Melhoa2OwvFrEMTJguCHaoeK1t8URWbuGJSstw-cM",
          L"481 PKCE S256 RFC 7636 vector");
    {
        unsigned char bytes[32];
        for (int i = 0; i < 32; ++i) bytes[i] = (unsigned char)(i * 7 + 1);
        std::string v = Graph481PkceVerifierFromBytes(bytes, 32);
        check(v.size() == 43 && Graph481PkceVerifierValid(v),
              L"481 PKCE verifier from 32 bytes is 43 unreserved chars");
        check(!Graph481PkceVerifierValid("short") &&
                  !Graph481PkceVerifierValid(std::string(43, '+')) &&
                  !Graph481PkceVerifierValid(std::string(129, 'a')),
              L"481 PKCE verifier rejects bad length/charset");
    }
    // Authorize URL + token body shape (fake ids only).
    {
        std::wstring url = Graph481AuthorizeUrl(
            L"https://login.microsoftonline.com/common/oauth2/v2.0",
            L"11111111-2222-3333-4444-555555555555",
            L"http://localhost:53111/",
            L"openid offline_access Files.Read.All Sites.Read.All",
            "stateXYZ", "challengeABC", L"");
        std::string u = Net478ToUtf8(url);
        check(u.rfind("https://login.microsoftonline.com/common/oauth2/"
                      "v2.0/authorize?", 0) == 0 &&
                  u.find("response_type=code") != std::string::npos &&
                  u.find("redirect_uri=http%3A%2F%2Flocalhost%3A53111%2F") !=
                      std::string::npos &&
                  u.find("code_challenge=challengeABC") != std::string::npos &&
                  u.find("code_challenge_method=S256") != std::string::npos &&
                  u.find("state=stateXYZ") != std::string::npos &&
                  u.find("scope=openid%20offline_access%20Files.Read.All") !=
                      std::string::npos &&
                  u.find("client_secret") == std::string::npos,
              L"481 Graph authorize URL (PKCE, loopback, no secret)");
        std::string body = Graph481TokenExchangeBody(
            L"cid", L"openid offline_access", "CODE123",
            L"http://localhost:53111/", "verifierXYZ");
        check(body.find("grant_type=authorization_code") != std::string::npos &&
                  body.find("code=CODE123") != std::string::npos &&
                  body.find("code_verifier=verifierXYZ") != std::string::npos &&
                  body.find("redirect_uri=http%3A%2F%2Flocalhost%3A53111%2F") !=
                      std::string::npos &&
                  body.find("client_secret") == std::string::npos,
              L"481 Graph token-exchange body");
        check(Graph481TenantValid(L"common") &&
                  Graph481TenantValid(L"contoso.onmicrosoft.com") &&
                  Graph481TenantValid(
                      L"11111111-2222-3333-4444-555555555555") &&
                  !Graph481TenantValid(L"") &&
                  !Graph481TenantValid(L"common/../../evil") &&
                  !Graph481TenantValid(L"a b") &&
                  !Graph481TenantValid(L".hidden"),
              L"481 Graph tenant validation");
    }
    // Redirect parsing: success, OAuth error, state mismatch, favicon.
    {
        Graph481Redirect ok = Graph481ParseRedirect(
            "/?code=AUTHCODE&state=s1&session_state=zzz", "s1");
        check(ok.isRedirectPath && ok.code == "AUTHCODE" && ok.error.empty(),
              L"481 redirect parse success");
        Graph481Redirect denied = Graph481ParseRedirect(
            "/?error=access_denied&error_description=AADSTS65004%3A+user+"
            "declined&state=s1", "s1");
        check(denied.code.empty() &&
                  denied.error.find(L"access_denied") != std::wstring::npos &&
                  denied.error.find(L"user declined") != std::wstring::npos,
              L"481 redirect parse OAuth error");
        Graph481Redirect forged = Graph481ParseRedirect(
            "/?code=AUTHCODE&state=WRONG", "s1");
        check(forged.code.empty() &&
                  forged.error.find(L"state mismatch") != std::wstring::npos,
              L"481 redirect parse state mismatch refuses code");
        Graph481Redirect fav = Graph481ParseRedirect("/favicon.ico", "s1");
        check(!fav.isRedirectPath && fav.code.empty(),
              L"481 redirect parse ignores non-root path");
        Graph481Redirect nocode = Graph481ParseRedirect("/?state=s1", "s1");
        check(nocode.code.empty() && !nocode.error.empty(),
              L"481 redirect parse missing code");
    }
    // Bearer header extraction.
    check(Net481BearerToken("GET /index/search HTTP/1.1\r\n"
                            "Authorization: Bearer tok123\r\n\r\n") ==
              "tok123" &&
              Net481BearerToken("GET / HTTP/1.1\r\nauthorization:  bearer "
                                "tok123 \r\n\r\n") == "tok123" &&
              Net481BearerToken("GET / HTTP/1.1\r\nAuthorization: Basic "
                                "eA==\r\n\r\n").empty() &&
              Net481BearerToken("GET / HTTP/1.1\r\n\r\n").empty(),
          L"481 Authorization Bearer parse");
    check(Net481FmtUnixUtc(0) == L"never" &&
              Net481FmtUnixUtc(1767225600) == L"2026-01-01 00:00 UTC",
          L"481 unix UTC format");
    // User accounts on an in-memory store.
    {
        Idx481UserStore store;
        const std::string aliceTok = "sdu_0123456789abcdef0123456789abcdef";
        const std::string bobTok = "sdu_fedcba9876543210fedcba9876543210";
        check(store.AddOrReissue(L"alice", aliceTok, 1000).empty() &&
                  store.AddOrReissue(L"bob", bobTok, 1000).empty(),
              L"481 users add");
        check(store.Authenticate(aliceTok) == 0 &&
                  store.Authenticate(bobTok) == 1 &&
                  store.Authenticate("sdu_wrongwrongwrongwrongwrong") == -1 &&
                  store.Authenticate("") == -1,
              L"481 users authenticate by token");
        // Serialized form carries hashes only, never plaintext tokens.
        std::wstring ser = Idx481UsersSerialize(store);
        check(ser.find(L"sdu_") == std::wstring::npos &&
                  ser.find(Net478FromUtf8(Net481Sha256Hex(aliceTok))) !=
                      std::wstring::npos,
              L"481 users serialize hashes only");
        Idx481UserStore back = Idx481UsersParse(ser);
        check(back.users.size() == 2 && back.Authenticate(aliceTok) == 0,
              L"481 users serialize/parse round trip");
        check(!Idx481UsersParse(L"garbage\nadmin|" +
                                Net478FromUtf8(std::string(64, 'a')) +
                                L"|1|2|3|0\nx|short|1|2|3|0")
                   .users.size(),
              L"481 users parse skips malformed/reserved rows");
        // Revoke is immediate; reissue replaces the token.
        check(store.Revoke(L"ALICE") && store.Authenticate(aliceTok) == -1 &&
                  !store.Revoke(L"alice") && !store.Revoke(L"nobody"),
              L"481 users revoke immediate (case-insensitive)");
        const std::string aliceTok2 = "sdu_aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";
        check(store.AddOrReissue(L"Alice", aliceTok2, 2000).empty() &&
                  store.Authenticate(aliceTok) == -1 &&
                  store.Authenticate(aliceTok2) == 0 &&
                  !store.users[0].revoked &&
                  store.users[0].createdUnix == 1000,
              L"481 users reissue replaces token, keeps history");
        check(!store.AddOrReissue(L"admin", aliceTok, 1).empty() &&
                  !store.AddOrReissue(L"bad name!", aliceTok, 1).empty() &&
                  !store.AddOrReissue(L"carol", "short", 1).empty(),
              L"481 users add rejects reserved/bad/short");
        // Authorization matrix: master everywhere, user search/ping only.
        std::wstring who;
        int whoAt = -2;
        check(Idx481AuthorizeInStore(store, "master-secret", L"master-secret",
                                     "/admin", &who, &whoAt) ==
                  Idx481Auth::Master &&
                  Idx481AuthorizeInStore(store, bobTok, L"master-secret",
                                         "/index/search", &who, &whoAt) ==
                      Idx481Auth::User &&
                  who == L"bob" && whoAt == 1 &&
                  Idx481AuthorizeInStore(store, bobTok, L"master-secret",
                                         "/index/ping", nullptr, nullptr) ==
                      Idx481Auth::User &&
                  Idx481AuthorizeInStore(store, bobTok, L"master-secret",
                                         "/admin", nullptr, nullptr) ==
                      Idx481Auth::Deny &&
                  Idx481AuthorizeInStore(store, bobTok, L"master-secret",
                                         "/admin/rotate", nullptr, nullptr) ==
                      Idx481Auth::Deny &&
                  Idx481AuthorizeInStore(store, bobTok, L"master-secret",
                                         "/admin/users/add", nullptr,
                                         nullptr) == Idx481Auth::Deny &&
                  Idx481AuthorizeInStore(store, "nope-nope-nope-nope-nope",
                                         L"master-secret", "/index/search",
                                         nullptr, nullptr) ==
                      Idx481Auth::Deny &&
                  Idx481AuthorizeInStore(store, bobTok, L"",
                                         "/index/search", nullptr, nullptr) ==
                      Idx481Auth::Deny &&
                  Idx481AuthorizeInStore(store, "", L"master-secret",
                                         "/index/search", nullptr, nullptr) ==
                      Idx481Auth::Deny,
              L"481 authorize matrix (master vs user vs deny)");
        // Admin section: lists users + last-seen, leaks no token/hash.
        store.users[1].lastSeenUnix = 1767225600;
        store.users[1].queries = 7;
        std::string html =
            Idx481AdminUsersHtml(store, L"master-secret", false);
        check(html.find("bob") != std::string::npos &&
                  html.find("2026-01-01") != std::string::npos &&
                  html.find("/admin/users/add") != std::string::npos &&
                  html.find("/admin/users/revoke") != std::string::npos &&
                  html.find("Plain HTTP") != std::string::npos &&
                  html.find(Net481Sha256Hex(bobTok)) == std::string::npos &&
                  html.find(bobTok) == std::string::npos,
              L"481 admin users html (no token/hash leak)");
    }
}

#ifndef SD481_PURE_ONLY
// ============================================================================
// Live section (Win32). Reuses: RegGetStr/RegSetStr + TipShow + Lower/Trim
// (main.cpp), Net477WsaEnsure / Idx478SendResponse / Https478Request /
// OAuth478Authority (feat_v477_net.h), Graph478SaveTokens /
// Graph478ClientId / Graph478Tenant / Graph478Scope / Idx478UnixNow /
// g_graph478AuthCancel (feat_v477_integrate.h).
// ============================================================================

// OS RNG, same source as Idx478RotateToken. False = refuse, never weaken.
static bool Net481RandomBytes(unsigned char* out, size_t n) {
    typedef BOOLEAN(WINAPI * RtlGenRandomFn)(void*, ULONG);
    HMODULE advapi = LoadLibraryW(L"advapi32.dll");
    RtlGenRandomFn gen = advapi ? (RtlGenRandomFn)GetProcAddress(
                                      advapi, "SystemFunction036")
                                : nullptr;
    return gen && gen(out, (ULONG)n);
}
// Fresh user token: "sdu_" + 192 bits hex. Prefix makes the credential
// kind obvious in a remote's config; it is part of the hashed token.
static std::string Idx481NewUserToken() {
    unsigned char bytes[24] = {};
    if (!Net481RandomBytes(bytes, sizeof(bytes))) return "";
    return "sdu_" + Net481Hex(std::string((const char*)bytes, sizeof(bytes)));
}

// Registry-backed store. Load/save are whole-value; a lock serializes the
// load-modify-save cycles (auth last-seen update vs admin add/revoke) so
// concurrent client threads cannot lose each other's writes. Auth still
// re-reads the registry on every request: revoke is next-request final,
// including revokes made by a second StarDesktop instance / regedit.
static CRITICAL_SECTION g_idx481Cs;
static volatile LONG g_idx481CsInit = 0;
static void Idx481EnsureCs() {
    if (InterlockedCompareExchange(&g_idx481CsInit, 1, 0) == 0)
        InitializeCriticalSection(&g_idx481Cs);
}
static Idx481UserStore Idx481LoadUsers() {   // caller holds g_idx481Cs
    return Idx481UsersParse(RegGetStr(L"IndexUsers481"));
}
static void Idx481SaveUsers(const Idx481UserStore& store) {
    RegSetStr(L"IndexUsers481", Idx481UsersSerialize(store));
}
static size_t Idx481ActiveUserCount() {
    Idx481EnsureCs();
    EnterCriticalSection(&g_idx481Cs);
    Idx481UserStore store = Idx481LoadUsers();
    LeaveCriticalSection(&g_idx481Cs);
    size_t n = 0;
    for (const auto& u : store.users) if (!u.revoked) ++n;
    return n;
}
// Live authorization for Idx478HandleConnection (snippet S2 below).
// On a user match, stamps last-seen + query count and persists.
static Idx481Auth Idx481Authorize(const std::string& providedToken,
                                  const std::wstring& masterToken,
                                  const std::string& path,
                                  std::wstring* userNameOut) {
    Idx481EnsureCs();
    EnterCriticalSection(&g_idx481Cs);
    Idx481UserStore store = Idx481LoadUsers();
    int userAt = -1;
    Idx481Auth auth = Idx481AuthorizeInStore(store, providedToken,
                                             masterToken, path,
                                             userNameOut, &userAt);
    if (auth == Idx481Auth::User && userAt >= 0) {
        store.users[userAt].lastSeenUnix = Idx478UnixNow();
        store.users[userAt].queries++;
        Idx481SaveUsers(store);
    }
    LeaveCriticalSection(&g_idx481Cs);
    return auth;
}
static std::string Repl482AdminSectionHtml(bool);   // 4.82.0 feat_v482_repl.h
// /admin page with the users section spliced in before </body> (S3).
static std::string Idx481AdminHtmlWithUsers(
    const std::wstring& hostLabel, int port, bool tls, bool contentEnabled,
    const std::wstring& fingerprint,
    const std::vector<Idx478ClientSeen>& clients,
    const std::wstring& masterToken) {
    std::string h = Idx478AdminHtml(hostLabel, port, tls, contentEnabled,
                                    fingerprint, clients, masterToken);
    Idx481EnsureCs();
    EnterCriticalSection(&g_idx481Cs);
    Idx481UserStore store = Idx481LoadUsers();
    LeaveCriticalSection(&g_idx481Cs);
    std::string section = Idx481AdminUsersHtml(store, masterToken, tls) +
                          Repl482AdminSectionHtml(tls);
    size_t at = h.rfind("</body>");
    if (at == std::string::npos) return h + section;
    return h.substr(0, at) + section + h.substr(at);
}
// POST /admin/users/add and /admin/users/revoke (S4). The caller has
// already authorized the request as Master; the form token is re-checked
// here as the CSRF token, same pattern as /admin/rotate. Returns true
// when the path was one of ours (response already sent).
static bool Idx481HandleAdminUsersPost(
    const std::string& path, const std::string& body,
    const std::wstring& masterToken,
    const std::function<bool(const char*, size_t)>& sendFn) {
    if (path != "/admin/users/add" && path != "/admin/users/revoke")
        return false;
    auto page = [&](int code, const std::string& inner) {
        Idx478SendResponse(sendFn, code, "text/html; charset=utf-8",
                           "<!doctype html><html><head><meta "
                           "charset=\"utf-8\"></head><body>" + inner +
                               "<p><a href=\"/admin?token=" +
                               Idx478HtmlEscape(masterToken) +
                               "\">Back to admin</a></p></body></html>");
    };
    if (!Net481ConstTimeEq(Net481FormGet(body, "token"),
                           Net478ToUtf8(masterToken))) {
        page(401, "<h1>Bad token</h1>");
        return true;
    }
    std::wstring name = Net478FromUtf8(Net481FormGet(body, "name"));
    name = Net478TrimW(name);
    Idx481EnsureCs();
    EnterCriticalSection(&g_idx481Cs);
    Idx481UserStore store = Idx481LoadUsers();
    if (path == "/admin/users/revoke") {
        bool done = store.Revoke(name);
        if (done) Idx481SaveUsers(store);
        LeaveCriticalSection(&g_idx481Cs);
        page(done ? 200 : 404,
             done ? "<h1>User revoked</h1><p>" + Idx478HtmlEscape(name) +
                        "'s token no longer works (effective "
                        "immediately).</p>"
                  : "<h1>No such active user</h1>");
        return true;
    }
    std::string token = Idx481NewUserToken();
    if (token.empty()) {
        LeaveCriticalSection(&g_idx481Cs);
        page(500, "<h1>Refused</h1><p>OS RNG unavailable; no token was "
                  "created.</p>");
        return true;
    }
    std::wstring err =
        store.AddOrReissue(name, token, Idx478UnixNow());
    if (err.empty()) Idx481SaveUsers(store);
    LeaveCriticalSection(&g_idx481Cs);
    if (!err.empty()) {
        page(400, "<h1>Refused</h1><p>" + Idx478HtmlEscape(err) + "</p>");
        return true;
    }
    // Shown once, here only; the store kept just the hash.
    page(200, "<h1>Token for " + Idx478HtmlEscape(name) +
                  "</h1><p>Shown once — give it to that user for "
                  "<code>:indexserver remotes add &lt;this-host&gt; "
                  "&lt;token&gt;</code> on their StarDesktop:</p><pre>" +
                  Idx478HtmlEscape(Net478FromUtf8(token)) +
                  "</pre><p>It works for search/ping only, never for "
                  "/admin. Reissuing or revoking kills it immediately.</p>");
    return true;
}
// :indexserver users [list | add <name> | revoke <name>] (S5).
// Returns the tip text; add shows the new token once in that tip.
static std::wstring Idx481UsersCommand(const std::vector<std::wstring>& w) {
    std::wstring sub = w.size() >= 2 ? Lower(w[1]) : L"list";
    Idx481EnsureCs();
    EnterCriticalSection(&g_idx481Cs);
    Idx481UserStore store = Idx481LoadUsers();
    if (sub == L"add" && w.size() >= 3) {
        std::string token = Idx481NewUserToken();
        if (token.empty()) {
            LeaveCriticalSection(&g_idx481Cs);
            return L"Refused: OS RNG unavailable; no token created.";
        }
        std::wstring err =
            store.AddOrReissue(w[2], token, Idx478UnixNow());
        if (err.empty()) Idx481SaveUsers(store);
        LeaveCriticalSection(&g_idx481Cs);
        if (!err.empty()) return L"Refused: " + err;
        return L"User " + w[2] + L" token (shown once): " +
               Net478FromUtf8(token) +
               L" — search/ping only, never /admin; revoke/reissue "
               L"kills it immediately.";
    }
    if (sub == L"revoke" && w.size() >= 3) {
        bool done = store.Revoke(w[2]);
        if (done) Idx481SaveUsers(store);
        LeaveCriticalSection(&g_idx481Cs);
        return done ? L"User " + w[2] +
                          L" revoked; their token stopped working "
                          L"immediately."
                    : L"No active user named " + w[2] + L".";
    }
    LeaveCriticalSection(&g_idx481Cs);
    if (store.users.empty())
        return L"No user accounts. Add one: :indexserver users add <name> "
               L"(or the /admin page). Users get search/ping-only tokens; "
               L"the master token stays admin-only.";
    std::wstring list;
    for (const auto& u : store.users) {
        if (!list.empty()) list += L" · ";
        list += u.name + (u.revoked ? L" (revoked)" : L"") + L", " +
                std::to_wstring(u.queries) + L" queries, last seen " +
                Net481FmtUnixUtc(u.lastSeenUnix);
    }
    return L"Users: " + list +
           L" · :indexserver users add|revoke <name>";
}

// -------------------------------------- Graph interactive sign-in (live)
// Bind a one-shot loopback listener. portInOut: 0 = ephemeral (chosen
// port written back), or a fixed port from GraphLoopbackPort for app
// registrations that pin one. 127.0.0.1 only, never INADDR_ANY: the
// authorization code must not be reachable from the LAN.
static bool Graph481BindLoopback(int& portInOut, SOCKET& listenOut,
                                 std::wstring& status) {
    listenOut = INVALID_SOCKET;
    if (!Net477WsaEnsure()) { status = L"Winsock unavailable"; return false; }
    SOCKET ls = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (ls == INVALID_SOCKET) { status = L"loopback socket failed"; return false; }
    sockaddr_in addr = {};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = htons((u_short)(portInOut > 0 ? portInOut : 0));
    if (bind(ls, (sockaddr*)&addr, sizeof(addr)) == SOCKET_ERROR ||
        listen(ls, 4) == SOCKET_ERROR) {
        status = L"could not listen on 127.0.0.1:" +
                 std::to_wstring(portInOut) +
                 L" for the sign-in redirect (port in use?)";
        closesocket(ls);
        return false;
    }
    sockaddr_in bound = {};
    int blen = sizeof(bound);
    if (getsockname(ls, (sockaddr*)&bound, &blen) == SOCKET_ERROR) {
        closesocket(ls);
        status = L"loopback listener has no port";
        return false;
    }
    portInOut = ntohs(bound.sin_port);
    listenOut = ls;
    return true;
}
static void Graph481SendBrowserPage(SOCKET s, int code,
                                    const std::string& inner) {
    std::string body =
        "<!doctype html><html><head><meta charset=\"utf-8\">"
        "<title>StarDesktop Microsoft sign-in</title></head><body>" +
        inner + "</body></html>";
    std::string head = "HTTP/1.1 " + std::to_string(code) +
                       (code == 200 ? " OK" : " Error") +
                       "\r\nContent-Type: text/html; charset=utf-8"
                       "\r\nCache-Control: no-store"
                       "\r\nContent-Length: " +
                       std::to_string(body.size()) +
                       "\r\nConnection: close\r\n\r\n";
    std::string all = head + body;
    size_t sent = 0;
    while (sent < all.size()) {
        int n = send(s, all.data() + sent, (int)(all.size() - sent), 0);
        if (n <= 0) break;
        sent += (size_t)n;
    }
}
// Wait (blocking, worker thread) for the browser redirect on `ls`.
// Non-root requests (favicon) get a 404 and the wait continues; a root
// request ends the wait one way or the other -- success, OAuth error,
// or state mismatch (abort rather than keep listening: a forged local
// hit must not leave the listener open for a second attempt).
// The response page never echoes the code, state or any token.
static bool Graph481WaitForRedirect(SOCKET ls, const std::string& state,
                                    std::string& codeOut,
                                    std::wstring& status,
                                    int timeoutSec,
                                    volatile LONG* cancelFlag) {
    codeOut.clear();
    ULONGLONG deadline = GetTickCount64() +
                         (ULONGLONG)(timeoutSec > 0 ? timeoutSec : 180) * 1000;
    while (GetTickCount64() < deadline) {
        if (cancelFlag &&
            InterlockedCompareExchange(cancelFlag, 0, 0) != 0) {
            status = L"Sign-in cancelled.";
            return false;
        }
        fd_set rf;
        FD_ZERO(&rf);
        FD_SET(ls, &rf);
        timeval tv = { 0, 250000 };
        int ready = select(0, &rf, nullptr, nullptr, &tv);
        if (ready <= 0) continue;
        sockaddr_in from = {};
        int flen = sizeof(from);
        SOCKET cs = accept(ls, (sockaddr*)&from, &flen);
        if (cs == INVALID_SOCKET) continue;
        DWORD to = 5000;
        setsockopt(cs, SOL_SOCKET, SO_RCVTIMEO, (const char*)&to, sizeof(to));
        setsockopt(cs, SOL_SOCKET, SO_SNDTIMEO, (const char*)&to, sizeof(to));
        std::string req;
        char tmp[4096];
        while (req.find("\r\n\r\n") == std::string::npos &&
               req.size() < 16384) {
            int n = recv(cs, tmp, sizeof(tmp), 0);
            if (n <= 0) break;
            req.append(tmp, (size_t)n);
        }
        std::string target;
        size_t sp1 = req.find(' ');
        size_t sp2 = sp1 == std::string::npos ? sp1 : req.find(' ', sp1 + 1);
        if (sp1 != std::string::npos && sp2 != std::string::npos)
            target = req.substr(sp1 + 1, sp2 - sp1 - 1);
        Graph481Redirect redir = Graph481ParseRedirect(target, state);
        if (!redir.isRedirectPath) {
            Graph481SendBrowserPage(cs, 404, "<p>Not found.</p>");
            closesocket(cs);
            continue;
        }
        if (!redir.error.empty()) {
            Graph481SendBrowserPage(
                cs, 400,
                "<h1>Sign-in did not complete</h1><p>You can close this "
                "tab and try again from StarDesktop "
                "(<code>:graphsearch auth browser</code>), or use the "
                "device-code flow (<code>:graphsearch auth</code>).</p>");
            closesocket(cs);
            status = redir.error;
            return false;
        }
        Graph481SendBrowserPage(
            cs, 200,
            "<h1>Signed in</h1><p>StarDesktop has the sign-in result; "
            "you can close this tab.</p>");
        closesocket(cs);
        codeOut = redir.code;
        return true;
    }
    status = L"Sign-in timed out waiting for the browser redirect — "
             L"run :graphsearch auth browser again, or :graphsearch auth "
             L"for the device-code flow.";
    return false;
}
// Exchange the authorization code (+ PKCE verifier) for tokens over the
// existing WinInet HTTPS stack. Same endpoint/scopes as device-code.
static bool Graph481ExchangeCode(const std::wstring& clientId,
                                 const std::wstring& tenant,
                                 const std::wstring& scope,
                                 const std::string& code,
                                 const std::wstring& redirectUri,
                                 const std::string& verifier,
                                 OAuth478Tokens& tokens,
                                 std::wstring& status) {
    Https478Result r;
    if (!Https478Request(L"POST", OAuth478Authority(tenant) + L"/token",
                         L"Content-Type: application/x-www-form-urlencoded"
                         L"\r\n",
                         Graph481TokenExchangeBody(clientId, scope, code,
                                                   redirectUri, verifier),
                         1024 * 1024, r, status))
        return false;
    std::wstring error;
    if (OAuth478ParseTokenResponse(r.body, tokens, error)) return true;
    status = L"Token exchange failed (HTTP " + std::to_wstring(r.code) +
             L")" + (error.empty() ? L"" : L": " + error) +
             L" — check the app registration has a Mobile-and-desktop "
             L"redirect URI of http://localhost and public-client flows "
             L"enabled, or fall back to :graphsearch auth (device code).";
    return false;
}
static DWORD WINAPI Graph481AuthBrowserThread(LPVOID) {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    auto tip = [](const std::wstring& t) {
        TipShow(L"Microsoft sign-in", t, 0, false, nullptr, 0, nullptr);
    };
    std::wstring clientId = Graph478ClientId();
    std::wstring tenant = Graph478Tenant();
    std::wstring scope = Graph478Scope();
    if (!Graph481TenantValid(tenant)) {
        tip(L"Graph tenant setting is not a valid tenant/domain/GUID; "
            L"fix it with :graphsearch tenant <tenant|common>.");
        return 0;
    }
    unsigned char verifierBytes[32] = {}, stateBytes[16] = {};
    if (!Net481RandomBytes(verifierBytes, sizeof(verifierBytes)) ||
        !Net481RandomBytes(stateBytes, sizeof(stateBytes))) {
        tip(L"Sign-in refused: OS RNG unavailable (no weak PKCE/state).");
        return 0;
    }
    std::string verifier =
        Graph481PkceVerifierFromBytes(verifierBytes, sizeof(verifierBytes));
    std::string state = Net481Base64Url(
        std::string((const char*)stateBytes, sizeof(stateBytes)));
    int port = (int)RegGetDword(L"GraphLoopbackPort", 0);
    SOCKET ls = INVALID_SOCKET;
    std::wstring status;
    if (!Graph481BindLoopback(port, ls, status)) {
        tip(status);
        return 0;
    }
    std::wstring redirectUri =
        L"http://localhost:" + std::to_wstring(port) + L"/";
    std::wstring url = Graph481AuthorizeUrl(
        OAuth478Authority(tenant), clientId, redirectUri, scope, state,
        Graph481PkceChallenge(verifier), L"");
    tip(L"Opening your browser for Microsoft sign-in (PKCE, loopback "
        L"redirect). If no browser opens, paste this URL manually: " +
        url);
    HINSTANCE opened = ShellExecuteW(nullptr, L"open", url.c_str(), nullptr,
                                     nullptr, SW_SHOWNORMAL);
    if ((INT_PTR)opened <= 32)
        tip(L"Could not open a browser automatically — paste the "
            L"sign-in URL from the previous tip, or use "
            L":graphsearch auth (device code).");
    std::string code;
    bool got = Graph481WaitForRedirect(ls, state, code, status, 180,
                                       &g_graph478AuthCancel);
    closesocket(ls);
    if (!got) {
        tip(status);
        return 0;
    }
    OAuth478Tokens tokens;
    if (!Graph481ExchangeCode(clientId, tenant, scope, code, redirectUri,
                              verifier, tokens, status)) {
        tip(status);
        return 0;
    }
    bool dpapi = Graph478SaveTokens(tokens, L"");
    tip(L"Signed in (browser + PKCE). Tokens stored " +
        std::wstring(dpapi ? L"DPAPI-protected."
                           : L"PLAIN (DPAPI unavailable — labelled in "
                             L"the registry).") +
        L" Try :graphsearch <query> [content:text].");
    return 0;
}
// :graphsearch auth browser / login browser entry (S6). Mirrors
// Graph478StartAuth: cancels any in-flight sign-in first (shared cancel
// flag, so :graphsearch signout also stops this flow).
static void Graph481StartAuthBrowser() {
    if (Graph478ClientId().empty()) {
        TipShow(L"Microsoft sign-in",
                L"Set your Azure app (public client) id first: "
                L":graphsearch clientid <id>. No secret is needed or "
                L"stored; the app needs delegated Files.Read.All/"
                L"Sites.Read.All, public-client flows enabled, and a "
                L"Mobile-and-desktop redirect URI of http://localhost "
                L"for browser sign-in. Admin consent may be required "
                L"by your tenant. Device-code fallback: "
                L":graphsearch auth.",
                0, false, nullptr, 0, nullptr);
        return;
    }
    InterlockedExchange(&g_graph478AuthCancel, 1);
    Sleep(50);
    InterlockedExchange(&g_graph478AuthCancel, 0);
    HANDLE th = CreateThread(nullptr, 0, Graph481AuthBrowserThread,
                             nullptr, 0, nullptr);
    if (th) CloseHandle(th);
    else
        TipShow(L"Microsoft sign-in", L"Could not start worker thread.",
                0, false, nullptr, 0, nullptr);
}
#endif  // SD481_PURE_ONLY

// ============================================================================
// PARENT INTEGRATION SNIPPETS (exact sites, 4.80.0 line numbers)
// ============================================================================
// S1. main.cpp, after line 9619 (#include "feat_v477_integrate.h"):
//       #include "feat_v481_net2.h"  // 4.81.0 central-index user accounts
//                                    // + Graph PKCE browser sign-in
//
// S2. feat_v477_net.h -- forward declarations, immediately before
//     "static void Idx478HandleConnection" (line ~3130), because the
//     handler sits before this header in the TU:
//       enum class Idx481Auth : int;
//       static Idx481Auth Idx481Authorize(const std::string&,
//           const std::wstring&, const std::string&, std::wstring*);
//       static std::string Net481BearerToken(const std::string&);
//       static std::string Idx481AdminHtmlWithUsers(const std::wstring&,
//           int, bool, bool, const std::wstring&,
//           const std::vector<Idx478ClientSeen>&, const std::wstring&);
//       static bool Idx481HandleAdminUsersPost(const std::string&,
//           const std::string&, const std::wstring&,
//           const std::function<bool(const char*, size_t)>&);
//
// S3. feat_v477_net.h Idx478ParseTarget (~line 2982), whitelist the two
//     new admin paths:
//       if (path != "/index/search" && path != "/index/ping" &&
//           path != "/admin" && path != "/admin/rotate" &&
//           path != "/admin/users/add" && path != "/admin/users/revoke")
//           return false;
//
// S4. feat_v477_net.h Idx478HandleConnection, replace the auth check
//     (~line 3203):
//       if (!Idx477TokenOk(token, StToUtf8(expectToken))) {
//           Idx478SendJson(sendFn, 401, "{\"ok\":false,\"error\":\"bad token\"}");
//           return;
//       }
//     with:
//       if (token.empty()) token = Net481BearerToken(req);
//       std::wstring authUser;
//       if (Idx481Authorize(token, expectToken, path, &authUser) ==
//           Idx481Auth::Deny) {
//           Idx478SendJson(sendFn, 401, "{\"ok\":false,\"error\":\"bad token\"}");
//           return;
//       }
//     (Master token: all paths, as before. User token: /index/search +
//     /index/ping only. Private-IP check above is untouched. Optional:
//     pass authUser into Idx478NoteClient kind for the clients table.)
//
// S5. feat_v477_net.h, /admin branch (~line 3226): rename the call
//     Idx478AdminHtml(...) -> Idx481AdminHtmlWithUsers(...) (same args).
//     And insert before the /admin/rotate branch (~line 3231):
//       if (path == "/admin/users/add" || path == "/admin/users/revoke") {
//           if (method != "POST") {
//               Idx478SendJson(sendFn, 405,
//                   "{\"ok\":false,\"error\":\"POST only\"}");
//               return;
//           }
//           Idx478NoteClient(ip, "admin");
//           Idx481HandleAdminUsersPost(path, body, expectToken, sendFn);
//           return;
//       }
//
// S6. feat_v477_integrate.h IndexServer477Command, insert before
//     `if (w0 == L"remotes" || w0 == L"remote")` (~line 1620):
//       if (w0 == L"users") { tip(Idx481UsersCommand(w)); return; }
//     Plus text: status line append `|users add|revoke|list`; the
//     `admin` tip mention "clients seen + token rotation + user
//     accounts". Optional status count: Idx481ActiveUserCount().
//
// S7. feat_v477_integrate.h GraphSearch478Command, insert before
//     `if (low == L"auth") { Graph478StartAuth(); return; }` (~2039):
//       if (low == L"auth browser" || low == L"login browser" ||
//           low == L"login") { Graph481StartAuthBrowser(); return; }
//       if (low == L"login device") { Graph478StartAuth(); return; }
//     Help tip: add "auth browser (interactive PKCE sign-in; needs a
//     Mobile-and-desktop redirect URI http://localhost in the app
//     registration) · auth (device-code fallback)".
//     main.cpp command table (~10452/10454): graphsearch usage add
//     "| auth browser", description "...via OAuth device code or
//     browser PKCE"; indexserver usage add "|users".
//
// S8. Self-test: main.cpp in the 4.78.0 block after the SelfTest477Net
//     STCheck (~line 42889), or a new 4.81.0 block:
//       V481NetSelfTest();
//
// Settings (registry, HKCU\Software\StarDesktop, all new/optional):
//   IndexUsers481     user store lines (name|sha256hex|created|lastSeen|
//                     queries|revoked); hashes only, safe to back up.
//   GraphLoopbackPort 0/absent = ephemeral loopback port (default);
//                     set only if the app registration pins a port.
//   Reused unchanged: IndexServerToken (master), GraphClientId,
//   GraphTenant, GraphScope, GraphTokens478 (DPAPI).
// Settings UI suggestion: central-index section gains a read-only
// "User accounts: N active (manage in /admin or :indexserver users)"
// line -- do NOT put token creation in settings (shown-once flow belongs
// in /admin/command); Graph section gains sign-in method radio
// (Browser PKCE / Device code) mapping to the two commands, plus the
// redirect-URI hint text. No new toggles defaulting on.
//
// Docs suggestion (docs/search-parity.md): central-index row -> add
// "per-user search/ping-only bearer tokens (SHA-256-hashed at rest,
// shown once, revoke/reissue immediate, /admin lists users + last-seen);
// master token remains the only admin credential; still no index
// replication (see design note in feat_v481_net2.h)"; SharePoint row ->
// "interactive browser OAuth (authorization-code + PKCE S256, loopback
// redirect) plus device-code fallback; app registration needs a
// Mobile-and-desktop redirect URI http://localhost".
//
// ----------------------------------------------------------------------------
// REPLICATION: deliberately NOT implemented in this slice (stays Partial).
// Why: nothing reachable from this header can serialize the thing that
// would replicate -- the MFT/name index lives in main.cpp's UltraSearch
// snapshot and the content index in Ci477Index's own on-disk format, and
// neither exposes a versioned snapshot+delta export. Shipping a
// "replication" endpoint over /index/search results would fake parity:
// it could not answer a query the source never ran, and the existing
// stale-result cache + multi-host merge already cover that honestly.
// Design for a later slice, in order:
//   1. Snapshot export in the index owners: name index as (volume id,
//      USN/walk generation, rows) and content index as its existing
//      file format + generation counter; both checksummed, size-capped.
//   2. Endpoints on the same listeners/auth: GET /index/snapshot
//      (master or a dedicated replica-scope user token -- extend
//      Idx481User with a scope field rather than widening search users),
//      GET /index/delta?since=<generation> for USN/content deltas.
//   3. Replica side: pull on a schedule (off by default), verify
//      checksum + generation monotonicity, swap atomically, serve
//      marked [replica:host gen N] so provenance is never hidden;
//      TLS + pin required for replication (bulk data, not just queries).
//   4. Conflict rule: single-writer per host, replicas read-only;
//      no multi-master merge is attempted or claimed.
// Until 1 exists, "central index" = live query federation + stale
// cache, and the parity doc should keep saying so.
// ============================================================================
